/*
 * iosub 延迟基准（验收标准 5）：提交 <= 40ns/次，完成 <= 35ns/次。
 *
 * 必须用优化构建运行（Makefile 的 bench-iosub 以 -O2 编译本文件与
 * src/iosub.c）；ASan/-O0 插桩下的计时不代表生产读写路径。
 *
 * 测量方法：
 *   - 队列固定容量 8（验收基准容量），ioq_t 内嵌环只有几百字节，
 *     全程常驻 L1；
 *   - 单次采样：每个样本只计时一次“真实成功”的调用——提交样本在
 *     计时外立刻 complete 腾出槽位，完成样本在计时外先提交一条；
 *     因此没有任何样本走“满/空”快速分支，测的是完整读写路径；
 *   - 50 万样本统计 min/median/p99/max/mean，闸门判 median；
 *   - 另跑 7 轮、每轮 200 万次 submit+complete 锁步流水线，报告
 *     每轮 ns/对 与 best-of-7（批量平均，模拟压测稳态）。
 *
 * 任一闸门超标时以非零退出码失败。
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include "iosub.h"

#define SAMPLES 500000U
#define PIPE_N  2000000L
#define ROUNDS  7

static int g_bench_fail = 0;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void report_stats(const char *name, uint64_t *s, size_t n, double gate_ns) {
    qsort(s, n, sizeof(uint64_t), cmp_u64);
    uint64_t sum = 0;
    for (size_t i = 0; i < n; i++) sum += s[i];
    uint64_t mn = s[0];
    uint64_t med = s[n / 2];
    uint64_t p99 = s[(size_t)((double)n * 0.99)];
    uint64_t mx = s[n - 1];
    double mean = (double)sum / (double)n;
    printf("    %-9s min=%5llu  median=%6llu  p99=%7llu  max=%9llu  mean=%7.1f ns\n",
           name, (unsigned long long)mn, (unsigned long long)med,
           (unsigned long long)p99, (unsigned long long)mx, mean);
    printf("    gate %.0f ns/call -> median %.1f ns : %s\n",
           gate_ns, (double)med, med <= (uint64_t)gate_ns ? "PASS" : "FAIL");
    if ((double)med > gate_ns) g_bench_fail = 1;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("================ iosub latency bench (-O2, cap=%d) ================\n", IOR);
    printf("gates: submit <= 40 ns, complete <= 35 ns (per-call median)\n");

    static ioq_t q;
    static unsigned char marker = 0x5A;
    ioq_init(&q);

    static uint64_t sub_s[SAMPLES];
    static uint64_t cmp_s[SAMPLES];
    ioe_t e;

    /* 预热：让分支预测、cache、vDSO 路径进入稳态。 */
    for (unsigned i = 0; i < 20000U; i++) {
        if (ioq_submit(&q, 1, (int)i, &marker, 16) != IOQ_OK) {
            printf("warmup submit failed\n"); return 2;
        }
        if (ioq_complete(&q, &e) != IOQ_OK) { printf("warmup complete failed\n"); return 2; }
    }

    /* 提交延迟采样：计时区间内只有一次真实 submit；计时外 drain。 */
    for (unsigned i = 0; i < SAMPLES; i++) {
        uint64_t t0 = now_ns();
        int rc = ioq_submit(&q, 1, (int)i, &marker, 16);
        uint64_t t1 = now_ns();
        if (rc != IOQ_OK) { printf("sample submit failed at %u\n", i); return 2; }
        sub_s[i] = t1 - t0;
        if (ioq_complete(&q, &e) != IOQ_OK) { printf("drain failed\n"); return 2; }
    }
    printf("[submit path, real enqueue every sample]\n");
    report_stats("submit", sub_s, SAMPLES, 40.0);

    /* 完成延迟采样：计时外先放一条，计时区间内只有一次真实 complete。 */
    for (unsigned i = 0; i < SAMPLES; i++) {
        if (ioq_submit(&q, 0, (int)i, &marker, 16) != IOQ_OK) {
            printf("prefill failed at %u\n", i); return 2;
        }
        uint64_t t0 = now_ns();
        int rc = ioq_complete(&q, &e);
        uint64_t t1 = now_ns();
        if (rc != IOQ_OK || e.fd != (int)i) {
            printf("sample complete mismatch at %u rc=%d fd=%d\n", i, rc, e.fd); return 2;
        }
        cmp_s[i] = t1 - t0;
    }
    printf("[complete path, real dequeue every sample]\n");
    report_stats("complete", cmp_s, SAMPLES, 35.0);

    /* 批量稳态流水线：每轮 N 次 submit+complete 锁步，报 ns/对。 */
    printf("[batch pipeline] %ld submit+complete pairs per round, %d rounds\n", PIPE_N, ROUNDS);
    double best = 1e100;
    double vals[ROUNDS];
    volatile unsigned long sink = 0;
    for (int r = 0; r < ROUNDS; r++) {
        ioq_init(&q);
        uint64_t t0 = now_ns();
        for (long i = 0; i < PIPE_N; i++) {
            sink += (unsigned long)ioq_submit(&q, 1, (int)i, &marker, 16);
            sink += (unsigned long)ioq_complete(&q, &e);
        }
        uint64_t t1 = now_ns();
        /* now_ns() 直接返回纳秒，故每对耗时 = 区间纳秒数 / 对数。 */
        double ns_pair = (double)(t1 - t0) / (double)PIPE_N;
        vals[r] = ns_pair;
        if (ns_pair < best) best = ns_pair;
        printf("    round %d: %.2f ns/pair (submit+complete)\n", r + 1, ns_pair);
    }
    /* 简单排序取中位（ROUNDS 很小，插入即可）。 */
    for (int i = 0; i < ROUNDS - 1; i++)
        for (int j = i + 1; j < ROUNDS; j++)
            if (vals[j] < vals[i]) { double t = vals[i]; vals[i] = vals[j]; vals[j] = t; }
    printf("    pipeline median=%.2f ns/pair best=%.2f ns/pair (sink=%lu)\n",
           vals[ROUNDS / 2], best, (unsigned long)sink);

    printf("------------------------------------------------------------------------\n");
    if (g_bench_fail == 0) {
        printf("IOSUB BENCH PASSED: submit<=40ns and complete<=35ns (median)\n");
        return 0;
    }
    printf("IOSUB BENCH FAILED: latency gate exceeded\n");
    return 1;
}
