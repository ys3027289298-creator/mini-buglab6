#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "shm.h"

static shmt_t s;
static unsigned char buf[1 << 20];

static double now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
}

/* 生成互不相同的名字：用 seq 的 36 进制表示填满 len 字节，
 * 不同长度或不同 seq 必得不同字节串；seq 需小于 36^len。 */
static void gen_name(char *out, size_t len, unsigned seq) {
    size_t i = len;
    while (i > 0) {
        out[--i] = "0123456789abcdefghijklmnopqrstuvwxyz"[seq % 36u];
        seq /= 36u;
    }
}

static int failures;

#define CHECK(cond, ...) do { \
    if (!(cond)) { failures++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

int main(void) {
    char nm[65];
    size_t len = 0;

    /* 1..64 每一档：建、找得到、长度正确、同名再建失败 */
    shm_init(&s);
    for (size_t n = 1; n <= SH_NLEN; n++) {
        gen_name(nm, n, (unsigned)n);
        nm[n] = 0;
        CHECK(shm_create(&s, nm, buf, n * 7), "create len=%zu", n);
        unsigned char *p = shm_find(&s, nm, &len);
        CHECK(p == buf && len == n * 7, "find len=%zu got=%p/%zu", n, (void *)p, len);
        CHECK(!shm_create(&s, nm, buf, n * 7), "duplicate len=%zu accepted", n);
    }

    /* 前缀相同、长度不同不能互认 */
    shm_init(&s);
    memset(nm, 'a', 64);
    for (size_t n = 1; n <= SH_NLEN; n++) {
        nm[n] = 0;
        CHECK(shm_create(&s, nm, buf, n), "prefix create len=%zu", n);
        nm[n] = 'a';
    }
    for (size_t n = 1; n <= SH_NLEN; n++) {
        nm[n] = 0;
        unsigned char *p = shm_find(&s, nm, &len);
        CHECK(p == buf && len == n, "prefix find len=%zu got len=%zu", n, len);
        nm[n] = 'a';
    }

    /* 同名建两次返回失败；不同名字互不认作同一个 */
    shm_init(&s);
    CHECK(shm_create(&s, "unique", buf, 5), "create unique");
    CHECK(!shm_create(&s, "unique", buf, 5), "duplicate unique accepted");
    CHECK(!shm_find(&s, "uniq", &len), "prefix uni matched");
    CHECK(!shm_find(&s, "uniquex", &len), "extension matched");

    /* 一万个段：全部能按名字找到，且没有互相认成同一个 */
    shm_init(&s);
    char (*names)[65] = malloc(sizeof(char[65]) * 10000);
    if (!names) return 1;
    for (unsigned i = 0; i < 10000; i++) {
        gen_name(names[i], SH_NLEN, i);
        names[i][SH_NLEN] = 0;
        CHECK(shm_create(&s, names[i], buf + (i % 4096), 4096 - (i % 4096)),
              "create #%u", i);
    }
    for (unsigned i = 0; i < 10000; i++) {
        size_t n = strlen(names[i]);
        unsigned char *p = shm_find(&s, names[i], &len);
        CHECK(p == buf + (i % 4096) && len == 4096 - (i % 4096),
              "find #%u len=%zu got=%p/%zu", i, n, (void *)p, len);
    }
    /* 构造即唯一；若两个不同名字被认成同一个，上面的指针/长度断言会失败 */
    for (unsigned i = 0; i < 100; i++)
        for (unsigned j = i + 1; j < 100; j++)
            CHECK(strcmp(names[i], names[j]) != 0, "generated duplicate #%u/#%u", i, j);

    /* 建与找各不超过 50 微秒 */
    {
        double c = 0, f = 0;
        static char probe[2000][65];   /* 建完再统一查，避免两段计时互相干扰 */
        unsigned iters = 2000;
        shm_init(&s);
        for (unsigned i = 0; i < iters; i++) {
            gen_name(nm, 64, 500000u + i);
            nm[64] = 0;
            double t0 = now_us();
            shm_create(&s, nm, buf, 16);
            c += now_us() - t0;
            memcpy(probe[i], nm, 65);
        }
        for (unsigned i = 0; i < iters; i++) {
            size_t l = 0;
            double t0 = now_us();
            (void)shm_find(&s, probe[i], &l);
            f += now_us() - t0;
            CHECK(l == 16, "probe #%u len=%zu", i, l);
        }
        CHECK(c / iters < 50.0, "create avg %.2f us", c / iters);
        CHECK(f / iters < 50.0, "find avg %.2f us", f / iters);
        printf("shm: avg create %.2f us, find %.2f us\n", c / iters, f / iters);
    }

    free(names);
    printf("shm: %s (%d failure(s))\n", failures ? "FAILED" : "ok", failures);
    return failures ? 1 : 0;
}
