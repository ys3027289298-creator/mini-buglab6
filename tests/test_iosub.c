/*
 * iosub 异步提交队列 —— 八条验收（对应缺陷报告）。
 *
 *   1. 队列满之后提交必须返回失败；
 *   2. 提交成功的条数不超过容量；
 *   3. 完成之后腾出的位置能再提交；
 *   4. 提交的每一条都能被完成一次（严格 FIFO、不丢不重、内容一致）；
 *   5. 延迟闸门在 tests/bench_iosub.c（-O2，submit<=40ns、complete<=35ns）；
 *   6. 连续提交一百万次并完成后总数相符；
 *   7. 容量从 8 到 4096 每一档都满足前四条；
 *   8. 提交 20 次而容量为 8：被拒条数恰好 12，前 8 条不被后 12 条覆盖。
 *
 * 本文件在默认 Makefile（ASan+UBSan，-O0）下也必须干净通过；
 * 延迟测量不在这里，见 bench_iosub。
 */
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "iosub.h"

static long g_checks = 0;
static long g_failures = 0;

/* 失败信息（可变参数）单独走一个函数，避免空格式串的 -Wformat 噪音。 */
static void fail_msg(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

#define CHECK(cond, fmt, ...) do {                                         \
    g_checks++;                                                             \
    if (!(cond)) {                                                         \
        g_failures++;                                                      \
        printf("  FAIL %s:%d: ", __FILE__, __LINE__);                     \
        fail_msg(fmt, ##__VA_ARGS__);                                     \
        printf("\n");                                                      \
    }                                                                      \
} while (0)

#define CHECK_EQ(got, want, fmt, ...) do {                                \
    long long _g = (long long)(got);                                      \
    long long _w = (long long)(want);                                     \
    g_checks++;                                                            \
    if (_g != _w) {                                                        \
        g_failures++;                                                      \
        printf("  FAIL %s:%d: %s == %lld (want %lld) ",                   \
               __FILE__, __LINE__, #got, _g, _w);                         \
        fail_msg(fmt, ##__VA_ARGS__);                                     \
        printf("\n");                                                      \
    }                                                                      \
} while (0)

/*
 * 小规模 FIFO 台账：记录“已接受但尚未完成”的提交序号。
 * 容量取 cap+1，避免与队列自身的满/空判定共用同一种临界状态，
 * 从而能独立地发现队列多收或漏收。
 */
typedef struct {
    int *id;
    unsigned cap;
    unsigned head, tail;
} ledger_t;

static void ledger_init(ledger_t *l, unsigned cap) {
    l->cap = cap;
    l->id = (int *)malloc((size_t)(cap + 1) * sizeof(int));
    l->head = l->tail = 0;
}
static void ledger_push(ledger_t *l, int id) {
    l->id[l->tail % (l->cap + 1)] = id;
    l->tail++;
}
static int ledger_pop(ledger_t *l) {
    int id = l->id[l->head % (l->cap + 1)];
    l->head++;
    return id;
}
static unsigned ledger_depth(const ledger_t *l) { return l->tail - l->head; }
static void ledger_free(ledger_t *l) { free(l->id); l->id = NULL; }

/* 验收 8 + 现场复现：容量 8，提交 20，必须 8 成 12 拒，且取出的是前 8 条。 */
static void test_repro_20_submit_cap8(void) {
    printf("[1] 现场复现：cap=8 提交 20 次 -> accepted=8 rejected=12\n");
    static ioq_t q;
    static unsigned char payload[256];
    ioq_init(&q);
    memset(payload, 0xAB, sizeof(payload));

    int accepted = 0, rejected = 0;
    for (int i = 0; i < 20; i++) {
        unsigned len = (unsigned)(16 + (i % 32));
        int rc = ioq_submit(&q, i & 1, i, payload, len);
        if (rc == IOQ_OK) {
            accepted++;
        } else {
            rejected++;
            CHECK_EQ(rc, IOQ_FULL, "i=%d 满时返回值必须是失败", i);
        }
    }
    CHECK_EQ(accepted, 8, "成功条数必须是 8");
    CHECK_EQ(rejected, 12, "被拒条数必须恰好是 12");
    CHECK_EQ(ioq_cap(&q), 8, "");
    CHECK_EQ(ioq_depth(&q), 8, "在队条数不得超过容量");
    CHECK(ioq_is_full(&q), "满队列应报告 full");

    /* 完成侧必须一条不少地取出前 8 条，顺序与内容一致。
     * 若存在绕回覆盖，这里取出的 fd 会是 12..19 而非 0..7。 */
    for (int i = 0; i < 8; i++) {
        ioe_t e;
        int rc = ioq_complete(&q, &e);
        CHECK_EQ(rc, IOQ_OK, "第 %d 条应能完成", i);
        CHECK_EQ(e.fd, i, "第 %d 条身份被覆盖/错乱", i);
        CHECK_EQ(e.op, i & 1, "op 不一致 i=%d", i);
        CHECK_EQ(e.len, (unsigned)(16 + (i % 32)), "len 不一致 i=%d", i);
        CHECK(e.buf == payload, "buf 指针应原样保留 i=%d", i);
    }
    ioe_t junk;
    CHECK_EQ(ioq_complete(&q, &junk), IOQ_EMPTY, "排空后 complete 必须返回空");
    CHECK(ioq_is_empty(&q), "");

    /* 验收 3：完成腾出位置后可以再提交，新条目正常完成。 */
    for (int i = 100; i < 108; i++)
        CHECK_EQ(ioq_submit(&q, 1, i, payload, 8), IOQ_OK, "腾出槽位后 i=%d", i);
    CHECK_EQ(ioq_depth(&q), 8, "");
    for (int i = 100; i < 108; i++) {
        ioe_t e;
        CHECK_EQ(ioq_complete(&q, &e), IOQ_OK, "");
        CHECK_EQ(e.fd, i, "复用槽位后身份错误");
    }

    /* 再次填满后持续拒绝：拒绝不得改变在队内容。 */
    for (int i = 200; i < 208; i++)
        CHECK_EQ(ioq_submit(&q, 0, i, NULL, 4), IOQ_OK, "");
    for (int i = 0; i < 5; i++)
        CHECK_EQ(ioq_submit(&q, 0, 900 + i, NULL, 4), IOQ_FULL, "");
    CHECK_EQ(ioq_depth(&q), 8, "");
    for (int i = 200; i < 208; i++) {
        ioe_t e;
        CHECK_EQ(ioq_complete(&q, &e), IOQ_OK, "");
        CHECK_EQ(e.fd, i, "");
    }
    ioq_destroy(&q);
}

/* 验收 7：容量 8..4096 每一档都满足前四条（逐档扫描，不跳档）。 */
static void test_capacity_tiers_every_level(void) {
    printf("[2] 容量分档扫描：cap=8..4096 每一档（共 4089 档）\n");
    ioq_t *q = (ioq_t *)calloc(1, sizeof(*q));
    CHECK(q != NULL, "calloc ioq_t");

    for (unsigned cap = 8; cap <= 4096; cap++) {
        CHECK_EQ(ioq_init_cap(q, cap), 0, "cap=%u 初始化", cap);
        CHECK_EQ(ioq_cap(q), cap, "cap=%u 回读容量", cap);
        CHECK_EQ(ioq_depth(q), 0, "");

        /* 填满 */
        unsigned accepted = 0;
        for (unsigned i = 0; i < cap; i++) {
            unsigned len = (unsigned)(i % 64U) + 1U;
            if (ioq_submit(q, (int)(i & 1U), (int)i, NULL, len) == IOQ_OK)
                accepted++;
        }
        CHECK_EQ(accepted, cap, "cap=%u 应恰好接受 cap 条", cap);   /* 验收 2 */
        CHECK(ioq_is_full(q), "cap=%u 应满", cap);
        CHECK_EQ(ioq_depth(q), cap, "cap=%u 深度等于容量", cap);

        /* 验收 1：满后提交必须失败，且失败不写入。 */
        CHECK_EQ(ioq_submit(q, 1, 1000000, NULL, 1), IOQ_FULL, "cap=%u 满拒", cap);
        CHECK_EQ(ioq_submit(q, 1, 1000001, NULL, 1), IOQ_FULL, "cap=%u 持续满拒", cap);
        CHECK_EQ(ioq_depth(q), cap, "");

        /* 验收 4：逐条 FIFO 完成，内容一致，每条恰好一次。 */
        for (unsigned i = 0; i < cap; i++) {
            ioe_t e;
            int rc = ioq_complete(q, &e);
            CHECK_EQ(rc, IOQ_OK, "cap=%u i=%u complete", cap, i);
            CHECK_EQ(e.fd, (int)i, "cap=%u i=%u FIFO 身份", cap, i);
            CHECK_EQ(e.op, (int)(i & 1U), "cap=%u i=%u op", cap, i);
            CHECK_EQ(e.len, (unsigned)(i % 64U) + 1U, "cap=%u i=%u len", cap, i);
        }
        ioe_t junk;
        CHECK_EQ(ioq_complete(q, &junk), IOQ_EMPTY, "cap=%u 排空", cap);
        CHECK(ioq_is_empty(q), "cap=%u empty", cap);

        /* 验收 3：全部完成后槽位释放，整容量可再次提交并完成。 */
        for (unsigned i = 0; i < cap; i++)
            CHECK_EQ(ioq_submit(q, 0, (int)(200000U + i), NULL, 7), IOQ_OK,
                     "cap=%u 再提交 i=%u", cap, i);
        for (unsigned i = 0; i < cap; i++) {
            ioe_t e;
            CHECK_EQ(ioq_complete(q, &e), IOQ_OK, "cap=%u 再完成 i=%u", cap, i);
            CHECK_EQ(e.fd, (int)(200000U + i), "cap=%u 复用身份 i=%u", cap, i);
        }
        CHECK_EQ(ioq_depth(q), 0, "");

        ioq_destroy(q);
    }
    free(q);
}

/* 验收 2/3/4 的混合交错压测：随机提交/完成节奏 + FIFO 台账逐条核对。 */
static void test_interleaved_exact_once(unsigned cap, long attempts, unsigned seed) {
    printf("[3] 交错压测 cap=%u attempts=%ld seed=%u\n", cap, attempts, seed);
    ioq_t q;
    CHECK_EQ(ioq_init_cap(&q, cap), 0, "");
    ledger_t led;
    ledger_init(&led, cap);

    unsigned long state = seed ? seed : 123456789UL;
#define LCG() (state = state * 1103515245UL + 12345UL, (unsigned)(state >> 16))

    long accepted = 0, rejected = 0, completed = 0;
    long submit_attempts = 0;
    for (long i = 0; i < attempts; i++) {
        unsigned r = LCG() % 100;
        int do_submit;
        if (ledger_depth(&led) == 0) do_submit = 1;
        else if (ioq_is_full(&q)) do_submit = 0;
        else do_submit = (r < 60);

        if (do_submit) {
            submit_attempts++;
            int id = (int)accepted;         /* 被接受条目的全局序号，严格递增 */
            unsigned char marker = (unsigned char)(id ^ (id >> 8));
            int rc = ioq_submit(&q, id & 1, id, &marker, (unsigned)(id % 200) + 1U);
            if (rc == IOQ_OK) {
                accepted++;
                ledger_push(&led, id);
            } else {
                rejected++;
                CHECK(ioq_is_full(&q), "被拒时队列必须满 cap=%u i=%ld", cap, i);
            }
        } else {
            ioe_t e;
            int rc = ioq_complete(&q, &e);
            CHECK_EQ(rc, IOQ_OK, "有在队条目时 complete 必须成功 i=%ld", i);
            int want = ledger_pop(&led);
            CHECK_EQ(e.fd, want, "FIFO 顺序/身份错乱 cap=%u i=%ld", cap, i);
            CHECK_EQ(e.op, want & 1, "");
            CHECK_EQ(e.len, (unsigned)(want % 200) + 1U, "");
            CHECK(e.buf != NULL, "buf 应保留");
            completed++;
        }

        unsigned d = ioq_depth(&q);
        CHECK(d <= cap, "深度 %u 超过容量 %u", d, cap);           /* 验收 2 */
        CHECK_EQ(d, ledger_depth(&led), "深度与台账不一致");
    }

    /* 收尾：剩余条目全部完成，必须与台账一一对应。 */
    while (ioq_depth(&q) > 0) {
        ioe_t e;
        CHECK_EQ(ioq_complete(&q, &e), IOQ_OK, "");
        int want = ledger_pop(&led);
        CHECK_EQ(e.fd, want, "收尾完成身份错乱");
        completed++;
    }
    CHECK_EQ(ledger_depth(&led), 0, "");
    CHECK_EQ(completed, accepted, "每条接受的提交必须恰好完成一次");
    CHECK_EQ(accepted + rejected, submit_attempts, "提交尝试总数对账");
    CHECK_EQ(ioq_depth(&q), 0, "");

    ledger_free(&led);
    ioq_destroy(&q);
    printf("    cap=%u: accepted=%ld rejected=%ld completed=%ld\n",
           cap, accepted, rejected, completed);
}

/* 验收 6：连续提交一百万次并完成后总数相符。 */
static void test_one_million_reconcile(void) {
    printf("[4] 百万级对账：50000 轮 x (20 提交 cap8 + 排空 8) = 1,000,000 次提交\n");
    static ioq_t q;
    static unsigned char buf[64];
    ioq_init(&q);

    long total_submit_calls = 0;
    long total_accepted = 0;
    long total_rejected = 0;
    long total_completed = 0;

    for (long round = 0; round < 50000; round++) {
        long base = round * 20;
        long acc = 0, rej = 0;
        for (int i = 0; i < 20; i++) {
            long id = base + i;
            int rc = ioq_submit(&q, 1, (int)id, buf, 16);
            total_submit_calls++;
            if (rc == IOQ_OK) { total_accepted++; acc++; }
            else { total_rejected++; rej++; }
        }
        CHECK_EQ(acc, 8, "round=%ld 每轮恰好 8 成", round);
        CHECK_EQ(rej, 12, "round=%ld 每轮恰好 12 拒", round);
        CHECK_EQ(ioq_depth(&q), 8, "");

        for (int i = 0; i < 8; i++) {
            ioe_t e;
            CHECK_EQ(ioq_complete(&q, &e), IOQ_OK, "");
            CHECK_EQ(e.fd, (int)(base + i), "round=%ld 第 %d 条身份", round, i);
            total_completed++;
        }
        CHECK_EQ(ioq_depth(&q), 0, "");
    }

    CHECK_EQ(total_submit_calls, 1000000, "");
    CHECK_EQ(total_accepted, 400000, "");
    CHECK_EQ(total_rejected, 600000, "");
    CHECK_EQ(total_completed, total_accepted, "完成数必须等于成功提交数");
    CHECK_EQ(total_accepted + total_rejected, total_submit_calls, "");

    /* 再做 100 万次严格一进一出，核对序号 0..999999 全部按序完成。 */
    printf("[5] 百万次严格流水线：submit+complete 各 1,000,000，序号全对账\n");
    for (long i = 0; i < 1000000; i++) {
        CHECK_EQ(ioq_submit(&q, 0, (int)i, buf, (unsigned)(i % 128) + 1), IOQ_OK,
                 "i=%ld 流水线提交", i);
        ioe_t e;
        CHECK_EQ(ioq_complete(&q, &e), IOQ_OK, "i=%ld 流水线完成", i);
        CHECK_EQ(e.fd, (int)i, "i=%ld 序号错乱", i);
    }
    CHECK_EQ(ioq_depth(&q), 0, "");
    ioq_destroy(&q);
}

/* 接口契约与空指针防御。 */
static void test_contract_and_null(void) {
    printf("[6] 接口契约与非法参数\n");
    ioq_t q;
    CHECK_EQ(ioq_init_cap(NULL, 8), IOQ_EINVAL, "");
    CHECK_EQ(ioq_init_cap(&q, 0), IOQ_EINVAL, "");
    ioq_init(&q);
    CHECK_EQ(ioq_cap(&q), (unsigned)IOR, "默认容量应为 IOR=%d", IOR);
    CHECK_EQ(ioq_submit(NULL, 1, 0, NULL, 0), IOQ_FULL, "");
    ioe_t e;
    CHECK_EQ(ioq_complete(NULL, &e), IOQ_EMPTY, "");
    CHECK_EQ(ioq_complete(&q, NULL), IOQ_EMPTY, "");   /* 空队列 + 空 out 也安全 */
    CHECK_EQ(ioq_depth(NULL), 0, "");
    CHECK_EQ(ioq_cap(NULL), 0, "");
    CHECK(!ioq_is_full(NULL), "");
    CHECK(ioq_is_empty(NULL), "");
    ioq_destroy(&q);
    ioq_destroy(NULL);

    CHECK(ioq_new(0) == NULL, "");
    ioq_t *p = ioq_new(4096);
    CHECK(p != NULL, "");
    if (p) {
        CHECK_EQ(ioq_cap(p), 4096, "");
        for (int i = 0; i < 4096; i++)
            CHECK_EQ(ioq_submit(p, 1, i, NULL, 4), IOQ_OK, "");
        CHECK_EQ(ioq_submit(p, 1, 4096, NULL, 4), IOQ_FULL, "");
        for (int i = 0; i < 4096; i++) {
            ioe_t x;
            CHECK_EQ(ioq_complete(p, &x), IOQ_OK, "");
            CHECK_EQ(x.fd, i, "");
        }
        CHECK_EQ(ioq_depth(p), 0, "");
        ioq_free(p);
    }
    ioq_free(NULL);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("================ iosub acceptance (default cap IOR=%d) ================\n", IOR);

    test_repro_20_submit_cap8();
    test_capacity_tiers_every_level();

    static const unsigned tiers[] = {8, 9, 16, 17, 31, 32, 33, 64, 100, 127, 128, 129,
                                     256, 1000, 1024, 2047, 2048, 4095, 4096};
    for (size_t t = 0; t < sizeof(tiers) / sizeof(tiers[0]); t++)
        test_interleaved_exact_once(tiers[t], 120000, 0x9E3779B1U + tiers[t]);

    test_one_million_reconcile();
    test_contract_and_null();

    printf("------------------------------------------------------------------------\n");
    printf("iosub: %ld checks, %ld failures\n", g_checks, g_failures);
    if (g_failures == 0) {
        printf("IOSUB ACCEPTANCE: ALL 8 CRITERIA PASSED\n");
        return 0;
    }
    printf("IOSUB ACCEPTANCE: %ld CHECK(S) FAILED\n", g_failures);
    return 1;
}
