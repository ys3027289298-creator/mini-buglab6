#include <stdio.h>
#include <time.h>
#include "epoll2.h"

static int failures = 0;
#define CHECK(cond, ...) do { \
    if (!(cond)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); failures++; } \
} while (0)

/* 直接数表里 used 的槽位，作为与 ep_count 独立的实际条数来源 */
static int used_scan(const ept_t *t) {
    int k = 0;
    for (int i = 0; i < EP; i++) if (t->e[i].used) k++;
    return k;
}

/* 指标 1/2/3：加一个加一、删一个减一、删完计数与实际条数相等 */
static void test_count_tracks_entries(void) {
    ept_t t;
    ep_init(&t);
    for (int i = 0; i < 4; i++) CHECK(ep_add(&t, i, 1u) == 1, "add fd %d", i);
    CHECK(ep_count(&t) == 4, "after 4 adds count=%d", ep_count(&t));
    CHECK(used_scan(&t) == 4, "actual entries=%d", used_scan(&t));

    CHECK(ep_del(&t, 0) == 1, "del fd 0");
    CHECK(ep_del(&t, 2) == 1, "del fd 2");
    CHECK(ep_count(&t) == 2, "after 2 dels count=%d", ep_count(&t));
    CHECK(used_scan(&t) == 2, "actual entries=%d", used_scan(&t));

    CHECK(ep_del(&t, 1) == 1, "del fd 1");
    CHECK(ep_del(&t, 3) == 1, "del fd 3");
    CHECK(ep_count(&t) == 0, "after all dels count=%d", ep_count(&t));
    CHECK(used_scan(&t) == 0, "actual entries=%d", used_scan(&t));
}

/* 指标 4：重复删同一个描述符只减一次 */
static void test_double_delete(void) {
    ept_t t;
    ep_init(&t);
    CHECK(ep_add(&t, 9, 1u) == 1, "add fd 9");
    CHECK(ep_del(&t, 9) == 1, "first del fd 9");
    CHECK(ep_count(&t) == 0, "count after first del=%d", ep_count(&t));
    CHECK(ep_del(&t, 9) == 0, "repeat del should fail");
    CHECK(ep_count(&t) == 0, "repeat del moved count to %d", ep_count(&t));
    CHECK(ep_del(&t, 100) == 0, "del never-added fd should fail");
    CHECK(ep_count(&t) == 0, "phantom del moved count to %d", ep_count(&t));
    /* 描述符可重新注册 */
    CHECK(ep_add(&t, 9, 1u) == 1, "re-add fd 9");
    CHECK(ep_count(&t) == 1, "count after re-add=%d", ep_count(&t));
    CHECK(ep_del(&t, 9) == 1, "del re-added fd 9");
    CHECK(ep_count(&t) == 0, "final count=%d", ep_count(&t));
}

/* 指标 7：加满之后再 add 返回失败，且计数不被破坏 */
static void test_capacity_full(void) {
    ept_t t;
    ep_init(&t);
    for (int i = 0; i < EP; i++) {
        CHECK(ep_add(&t, i, 1u) == 1, "add fd %d at capacity %d", i, EP);
        CHECK(ep_count(&t) == i + 1, "count=%d expect %d", ep_count(&t), i + 1);
    }
    CHECK(used_scan(&t) == EP, "actual entries=%d expect %d", used_scan(&t), EP);
    CHECK(ep_add(&t, EP + 1, 1u) == 0, "add into full table must fail");
    CHECK(ep_count(&t) == EP, "failed add changed count to %d", ep_count(&t));

    /* 删一个腾出槽位后应能重新注册 */
    CHECK(ep_del(&t, 0) == 1, "del to free slot");
    CHECK(ep_count(&t) == EP - 1, "count=%d", ep_count(&t));
    CHECK(ep_add(&t, 999, 1u) == 1, "add into freed slot");
    CHECK(ep_count(&t) == EP, "count=%d expect %d", ep_count(&t), EP);
    CHECK(ep_add(&t, 1000, 1u) == 0, "table full again, add must fail");

    for (int i = 0; i < EP; i++) (void)ep_del(&t, i);
    (void)ep_del(&t, 999);
    CHECK(ep_count(&t) == 0, "draining full table count=%d", ep_count(&t));
    CHECK(used_scan(&t) == 0, "actual entries=%d", used_scan(&t));
}

/* 指标 6：连续加删一万次之后计数为零 */
static void test_10k_cycles(void) {
    ept_t t;
    ep_init(&t);
    for (int k = 0; k < 10000; k++) {
        CHECK(ep_add(&t, 42, 1u) == 1, "cycle %d add", k);
        CHECK(ep_del(&t, 42) == 1, "cycle %d del", k);
        if (k % 1000 == 0) CHECK(ep_count(&t) == 0, "cycle %d count=%d", k, ep_count(&t));
    }
    CHECK(ep_count(&t) == 0, "after 10k cycles count=%d", ep_count(&t));
    CHECK(used_scan(&t) == 0, "actual entries=%d", used_scan(&t));
}

/* 指标 5：加与删各不超过二十纳秒（热路径上每次只命中同一个空/占槽位） */
static void test_latency(void) {
    enum { N = 200000 };
    ept_t t;
    ep_init(&t);
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (int k = 0; k < N; k++) {
        ep_add(&t, 7, 1u);
        ep_del(&t, 7);
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    long long total_ns = (b.tv_sec - a.tv_sec) * 1000000000ll + (b.tv_nsec - a.tv_nsec);
    double per_op = (double)total_ns / (2.0 * N);
    printf("epoll2: %d add/del pairs, %.2f ns per op (target 20ns, EP=%d)\n", N, per_op, EP);
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    printf("epoll2: sanitizer build, 20ns gate enforced only in optimized build\n");
#else
    CHECK(per_op <= 20.0, "per-op latency %.2f ns exceeds 20ns", per_op);
#endif
}

int main(void) {
    test_count_tracks_entries();
    test_double_delete();
    test_capacity_full();
    test_10k_cycles();
    test_latency();
    if (failures) { printf("epoll2: %d CHECK(s) FAILED\n", failures); return 1; }
    printf("epoll2: all checks passed (EP=%d)\n", EP);
    return 0;
}
