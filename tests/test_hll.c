/* 基数估计验收：逐条对应任务给出的九项指标。
 *
 * 1) 一万条不同键误差 <= 20%
 * 2) 一百万条误差 <= 10%
 * 3) 同一批键算两次估计相同（含序列化落表后读回）
 * 4) 单条加入 <= 20ns（严格门只在 -O2 非 sanitizer 构建生效；
 *    make 默认 asan/-O0 下只打印实测值，严格门由 scripts/verify_cardinality.sh 跑）
 * 5) 估计值随插入量单调不减（逐键检查 + 档位检查）
 * 6) 100..10_000_000 每一档都满足精度门
 * 7) 16 个寄存器时估计值不超过寄存器数平方（256）
 * 8) 1 万 -> 10 万的估计涨幅不低于实际涨幅的一半（>= 45000）
 * 9) 寄存器可序列化落估算表、可合并分片（服务端统计路径的持久化边界）
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hll.h"

static int failures = 0;
static int checks = 0;

#define CHECK(cond, ...) do {                                              \
    checks++;                                                                \
    if (!(cond)) { printf("  FAIL: "); printf(__VA_ARGS__); printf("\n");    \
                   failures++; }                                            \
} while (0)

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

/* 测试专用确定性混合：splitmix64 是 u64 上的置换，
 * 所以 mix(i ^ salt) 对不同 i 给出互不相同的伪随机键。 */
static uint64_t test_mix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

#define P_PROD 14
#define M_PROD (1u << P_PROD)

static const long TIERS[] = {100, 1000, 10000, 100000, 1000000, 10000000};

/* 指标 7 + 遗留接口回归：基线 hll_t 就是 16 寄存器，
 * 修复后百条量级估计落在 m^2=256 以内且明显不再冻结成 16。 */
static void test_legacy_16_registers(void) {
    printf("[1/8] 遗留 hll_t / HL=16 接口与 16 寄存器上界\n");
    hll_t h;
    hll_init(&h);
    CHECK(hll_est(&h) == 0, "空草图估计应为 0，实际 %u", hll_est(&h));

    for (unsigned i = 0; i < 100; i++)
        hll_add(&h, i);
    unsigned e100 = hll_est(&h);
    double err100 = fabs((double)e100 - 100.0) / 100.0;
    printf("  legacy HL=16, N=100: est=%u err=%.1f%% (m^2=%d)\n", e100, 100.0 * err100, HL * HL);
    CHECK(err100 <= 0.50, "16 寄存器百条误差 %.1f%% 过大", 100.0 * err100);
    CHECK(e100 <= (unsigned)(HL * HL), "16 寄存器估计 %u 超过 m^2=%d", e100, HL * HL);

    hll_t big;
    hll_init(&big);
    for (unsigned i = 0; i < 10000; i++)
        hll_add(&big, i);
    unsigned e10k = hll_est(&big);
    printf("  legacy HL=16, N=10000: est=%u (旧缺陷版本冻结在 16/报三千)\n", e10k);
    CHECK(e10k > 1000, "修复后万条估计不应再饱和/冻结，实际 %u", e10k);
}

/* 指标 1/2/6：p=14 生产精度，顺序键扫描全部档位，逐档卡精度门。 */
static void test_accuracy_sweep(void) {
    printf("[2/8] 精度档位扫描（p=%d, m=%u, 顺序键 0..N-1）\n", P_PROD, M_PROD);
    hllx_t h;
    hllx_init(&h, P_PROD);
    long prev = 0;
    unsigned long long prev_e = 0;
    for (size_t t = 0; t < sizeof(TIERS) / sizeof(TIERS[0]); t++) {
        long n = TIERS[t];
        for (long i = prev; i < n; i++)
            hllx_add_u64(&h, (uint64_t)i);
        prev = n;
        unsigned long long e = hllx_estimate(&h);
        double err = fabs((double)e - (double)n) / (double)n;
        double tol = (n >= 100000) ? 0.10 : 0.20; /* 万条两成、百万条一成 */
        printf("  N=%9ld est=%9llu err=%+6.2f%% gate<=%.0f%% %s\n",
               n, e, 100.0 * ((double)e - n) / n, 100.0 * tol,
               err <= tol ? "OK" : "FAIL");
        CHECK(err <= tol, "档位 N=%ld 误差 %.2f%% 超过门限 %.0f%%", n, 100.0 * err, 100.0 * tol);
        CHECK(e >= prev_e, "档位估计回退：%llu -> %llu (N=%ld)", prev_e, e, n);
        prev_e = e;
    }
    hllx_free(&h);

    /* 固定种子的伪随机不同键：换一种键分布再验万条/百万条两门。 */
    printf("[2b] 固定种子伪随机键（置换混合，保证互不相同）\n");
    hllx_t r;
    hllx_init(&r, P_PROD);
    for (long i = 0; i < 10000; i++)
        hllx_add_u64(&r, test_mix64((uint64_t)i ^ 0x123456789abcdef0ULL));
    unsigned long long e10k = hllx_estimate(&r);
    double err10k = fabs((double)e10k - 10000.0) / 10000.0;
    printf("  random N=10000: est=%llu err=%+6.2f%% gate<=20%%\n", e10k,
           100.0 * ((double)e10k - 10000.0) / 10000.0);
    CHECK(err10k <= 0.20, "随机键万条误差 %.2f%% > 20%%", 100.0 * err10k);
    hllx_free(&r);

    hllx_t m;
    hllx_init(&m, P_PROD);
    for (long i = 0; i < 1000000; i++)
        hllx_add_u64(&m, test_mix64((uint64_t)i ^ 0x0fedcba987654321ULL));
    unsigned long long e1m = hllx_estimate(&m);
    double err1m = fabs((double)e1m - 1000000.0) / 1000000.0;
    printf("  random N=1000000: est=%llu err=%+6.2f%% gate<=10%%\n", e1m,
           100.0 * ((double)e1m - 1000000.0) / 1000000.0);
    CHECK(err1m <= 0.10, "随机键百万条误差 %.2f%% > 10%%", 100.0 * err1m);
    hllx_free(&m);
}

/* 指标 3 + 指标 9 的持久化部分：同批两次一致，序列化/反序列化后一致。 */
static void test_determinism_and_persistence(void) {
    printf("[3/8] 确定性与估算表序列化往返\n");
    hllx_t a, b;
    hllx_init(&a, P_PROD);
    hllx_init(&b, P_PROD);
    for (long i = 0; i < 200000; i++) {
        hllx_add_u64(&a, (uint64_t)i);
        hllx_add_u64(&b, (uint64_t)i);
    }
    unsigned long long ea = hllx_estimate(&a);
    unsigned long long eb = hllx_estimate(&b);
    unsigned long long ea2 = hllx_estimate(&a);
    printf("  two instances same batch: %llu vs %llu; repeated read %llu\n", ea, eb, ea2);
    CHECK(ea == eb, "同批两个实例估计不一致：%llu vs %llu", ea, eb);
    CHECK(ea == ea2, "同一实例重复估计不一致：%llu vs %llu", ea, ea2);

    unsigned char blob[HLLX_HDR_LEN + M_PROD];
    size_t n = hllx_serialize(&a, blob, sizeof(blob));
    CHECK(n == sizeof(blob), "序列化长度 %zu != %zu", n, sizeof(blob));
    CHECK(memcmp(blob, "HLL1", 4) == 0, "估算表 blob 魔数错误");

    hllx_t loaded;
    memset(&loaded, 0, sizeof(loaded));
    size_t rn = hllx_deserialize(&loaded, blob, n);
    CHECK(rn == n, "反序列化返回 %zu，期望 %zu", rn, n);
    CHECK(loaded.p == P_PROD && loaded.m == M_PROD, "读回精度 p=%u m=%u", loaded.p, loaded.m);
    CHECK(hllx_estimate(&loaded) == ea, "落表读回后估计 %llu != %llu", hllx_estimate(&loaded), ea);
    CHECK(memcmp(loaded.reg, a.reg, a.m) == 0, "读回寄存器内容不一致");

    blob[0] = 'X'; /* 损坏的行必须被拒绝 */
    hllx_t bad;
    memset(&bad, 0, sizeof(bad));
    CHECK(hllx_deserialize(&bad, blob, n) == 0, "损坏魔数的 blob 应被拒绝");
    hllx_free(&loaded);
    hllx_free(&a);
    hllx_free(&b);
    hllx_free(&bad);
}

/* 指标 5：逐键检查单调性（p=14 覆盖线性计数段，遗留 16 寄存器同样查）。 */
static void test_monotonic(void) {
    printf("[4/8] 逐键单调性\n");
    hllx_t h;
    hllx_init(&h, P_PROD);
    unsigned long long prev = 0;
    int decreases = 0;
    long first_at = -1;
    for (long i = 0; i <= 2000; i++) {
        if (i > 0)
            hllx_add_u64(&h, (uint64_t)(i - 1));
        unsigned long long e = hllx_estimate(&h);
        if (e < prev) {
            decreases++;
            if (first_at < 0) first_at = i;
        }
        prev = e;
    }
    printf("  hllx p=%d N=2000: decreases=%d first_at=%ld final=%llu\n",
           P_PROD, decreases, first_at, prev);
    CHECK(decreases == 0, "p=%d 逐键估计出现 %d 次回退（首次 at %ld）", P_PROD, decreases, first_at);
    hllx_free(&h);

    /* 分批扫描到 20 万，跨过线性计数/调和均值的切换点（约 2.5m），
     * 验证档位（批）粒度上估计同样只增不减。 */
    hllx_t batch;
    hllx_init(&batch, P_PROD);
    unsigned long long bprev = 0;
    int bdec = 0;
    for (long step = 0; step < 200; step++) {
        for (int k = 0; k < 1000; k++)
            hllx_add_u64(&batch, (uint64_t)(step * 1000 + k));
        unsigned long long e = hllx_estimate(&batch);
        if (e < bprev) bdec++;
        bprev = e;
    }
    printf("  hllx p=%d batch 1000/step x200 (N=200000): decreases=%d final=%llu\n",
           P_PROD, bdec, bprev);
    CHECK(bdec == 0, "分批扫描出现 %d 次估计回退", bdec);
    hllx_free(&batch);

    hll_t lh;
    hll_init(&lh);
    unsigned lprev = 0;
    int ldec = 0;
    for (unsigned i = 0; i <= 500; i++) {
        if (i > 0)
            hll_add(&lh, i - 1);
        unsigned e = hll_est(&lh);
        if (e < lprev) ldec++;
        lprev = e;
    }
    printf("  legacy HL=16 N=500: decreases=%d final=%u\n", ldec, lprev);
    CHECK(ldec == 0, "遗留 16 寄存器逐键估计出现 %d 次回退", ldec);
}

/* 指标 8：1 万 -> 10 万的涨幅不低于实际涨幅 90000 的一半。 */
static void test_growth_tracking(void) {
    printf("[5/8] 万条到十万条的涨幅跟踪\n");
    hllx_t k10, k100;
    hllx_init(&k10, P_PROD);
    hllx_init(&k100, P_PROD);
    for (long i = 0; i < 10000; i++)
        hllx_add_u64(&k10, (uint64_t)i);
    for (long i = 0; i < 100000; i++)
        hllx_add_u64(&k100, (uint64_t)i);
    unsigned long long e10 = hllx_estimate(&k10);
    unsigned long long e100 = hllx_estimate(&k100);
    unsigned long long delta = (e100 >= e10) ? (e100 - e10) : 0;
    const unsigned long long need = (100000ULL - 10000ULL) / 2; /* 45000 */
    printf("  est(10k)=%llu est(100k)=%llu delta=%llu need>=%llu "
           "(实际涨幅 90000，跟踪比例 %.0f%%)\n",
           e10, e100, delta, need, 100.0 * (double)delta / 90000.0);
    CHECK(e100 >= e10, "十万估计 %llu 小于万条估计 %llu", e100, e10);
    CHECK(delta >= need, "涨幅 %llu 低于半数要求 %llu（旧实现一万只报三千正是此症状）", delta, need);
    hllx_free(&k10);
    hllx_free(&k100);
}

/* 指标 7 的通用精度接口版本：p=4 正好 16 个寄存器。 */
static void test_sixteen_register_bound(void) {
    printf("[6/8] 16 寄存器（hllx p=4）上界 m^2=256\n");
    hllx_t h;
    hllx_init(&h, 4);
    CHECK(h.p == 4 && h.m == 16, "p=4 应得到 16 寄存器，实际 p=%u m=%u", h.p, h.m);
    for (unsigned i = 0; i < 100; i++)
        hllx_add_u64(&h, (uint64_t)i);
    unsigned long long e = hllx_estimate(&h);
    printf("  hllx p=4, N=100: est=%llu bound=16^2=%u\n", e, 16u * 16u);
    CHECK(e <= 16u * 16u, "16 寄存器估计 %llu 超过寄存器数平方 256", e);
    hllx_free(&h);
}

/* 指标 9：分片合并（服务端多统计节点/多批次汇聚）。 */
static void test_merge(void) {
    printf("[7/8] 同精度草图合并\n");
    hllx_t a, b;
    hllx_init(&a, P_PROD);
    hllx_init(&b, P_PROD);
    for (long i = 0; i < 100000; i++)
        hllx_add_u64(&a, (uint64_t)i);
    for (long i = 100000; i < 200000; i++)
        hllx_add_u64(&b, (uint64_t)i);
    hllx_merge(&a, &b);
    unsigned long long e = hllx_estimate(&a);
    double err = fabs((double)e - 200000.0) / 200000.0;
    printf("  merge two disjoint 100k shards: est=%llu err=%+.2f%%\n", e, 100.0 * ((double)e - 200000.0) / 200000.0);
    CHECK(err <= 0.10, "合并后 20 万基数误差 %.2f%% > 10%%", 100.0 * err);
    hllx_free(&a);
    hllx_free(&b);
}

/* 指标 4：单条加入延迟。严格 20ns 门只在优化、无 sanitizer 的构建里强制；
 * asan/-O0 的 make run 只报告数字，避免插桩开销误判热路径。
 * 多轮计时取最小值：共享机器上的调度抢占会抬高单轮墙钟均值，
 * best/median 才反映操作自身成本（门槛卡 best，同时打印全部轮次与中位数）。 */
#define LAT_ROUNDS 5
#define LAT_PER 1000000

static double bench_hllx_best(void) {
    hllx_t h;
    hllx_init(&h, P_PROD);
    volatile unsigned long long sink = 0;
    double rounds[LAT_ROUNDS];
    for (int r = 0; r < LAT_ROUNDS; r++) {
        hllx_clear(&h);
        for (int i = 0; i < 20000; i++)
            hllx_add_u64(&h, (uint64_t)(r * LAT_PER + i)); /* 预热，不计入 */
        double t0 = now_ns();
        for (long i = 0; i < LAT_PER; i++) {
            uint64_t k = (uint64_t)r * LAT_PER + (uint64_t)i;
            hllx_add_u64(&h, k);
            sink ^= (unsigned long long)h.reg[(unsigned)k & (h.m - 1u)];
        }
        double t1 = now_ns();
        rounds[r] = (t1 - t0) / (double)LAT_PER;
    }
    double best = rounds[0];
    for (int r = 1; r < LAT_ROUNDS; r++)
        if (rounds[r] < best) best = rounds[r];
    double sorted[LAT_ROUNDS];
    memcpy(sorted, rounds, sizeof(rounds));
    for (int i = 0; i < LAT_ROUNDS - 1; i++)
        for (int j = i + 1; j < LAT_ROUNDS; j++)
            if (sorted[j] < sorted[i]) {
                double tmp = sorted[i]; sorted[i] = sorted[j]; sorted[j] = tmp;
            }
    printf("  hllx_add_u64 p=%d ns/round:", P_PROD);
    for (int r = 0; r < LAT_ROUNDS; r++) printf(" %.2f", rounds[r]);
    printf("  best=%.2f median=%.2f sink=%llu\n", best, sorted[LAT_ROUNDS / 2],
           (unsigned long long)sink);
    hllx_free(&h);
    return best;
}

static double bench_legacy_best(void) {
    hll_t lh;
    double rounds[LAT_ROUNDS];
    volatile unsigned sink = 0;
    for (int r = 0; r < LAT_ROUNDS; r++) {
        hll_init(&lh);
        for (int i = 0; i < 20000; i++)
            hll_add(&lh, (unsigned)(r * LAT_PER + i));
        double t0 = now_ns();
        for (long i = 0; i < LAT_PER; i++) {
            unsigned k = (unsigned)(r * LAT_PER + i);
            hll_add(&lh, k);
            sink ^= lh.reg[k & (HL - 1)];
        }
        double t1 = now_ns();
        rounds[r] = (t1 - t0) / (double)LAT_PER;
    }
    double best = rounds[0];
    for (int r = 1; r < LAT_ROUNDS; r++)
        if (rounds[r] < best) best = rounds[r];
    printf("  legacy hll_add HL=16 ns/round:");
    for (int r = 0; r < LAT_ROUNDS; r++) printf(" %.2f", rounds[r]);
    printf("  best=%.2f sink=%u\n", best, (unsigned)sink);
    return best;
}

static void test_latency(void) {
    printf("[8/8] 单条加入延迟（目标 <= 20ns，%d 轮 x %d 次取 best）\n",
           LAT_ROUNDS, LAT_PER);
    double best_x = bench_hllx_best();
    double best_legacy = bench_legacy_best();
#if defined(__OPTIMIZE__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
    CHECK(best_x <= 20.0, "hllx 单条加入 best %.2f ns 超过 20ns", best_x);
    CHECK(best_legacy <= 20.0, "遗留 hll_add 单条 best %.2f ns 超过 20ns", best_legacy);
#else
    printf("  非优化/sanitizer 构建，20ns 严格门由 scripts/verify_cardinality.sh 的 -O2 构建执行\n");
#endif
}

int main(void) {
    test_legacy_16_registers();
    test_accuracy_sweep();
    test_determinism_and_persistence();
    test_monotonic();
    test_growth_tracking();
    test_sixteen_register_bound();
    test_merge();
    test_latency();
    printf("hll: %d checks, %d failure(s)\n", checks, failures);
    if (failures) {
        printf("hll: CARDINALITY SPEC CHECKS FAILED\n");
        return 1;
    }
    printf("hll: all cardinality checks passed\n");
    return 0;
}
