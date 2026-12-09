#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "trie2.h"

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e9 + ts.tv_nsec;
}

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/* 定长 base-26 编码，保证唯一 */
static void encode(int value, char *out, int len) {
    for (int i = len - 1; i >= 0; i--) {
        out[i] = (char)('a' + (value % 26));
        value /= 26;
    }
    out[len] = '\0';
}

#define N 10000
#define ROUNDS 7

static void bench_length(int wlen) {
    char words[N][TRIE_MAX_LEN + 1];
    for (int i = 0; i < N; i++) encode(i, words[i], wlen);

    double ins[ROUNDS], qry[ROUNDS];
    for (int r = 0; r < ROUNDS; r++) {
        trie_t t;
        trie_init(&t);
        double t0 = now_ns();
        for (int i = 0; i < N; i++) trie_add(&t, words[i]);
        ins[r] = (now_ns() - t0) / N;

        long hits = 0;
        double t1 = now_ns();
        for (int rep = 0; rep < 50; rep++)
            for (int i = 0; i < N; i++)
                hits += trie_has(&t, words[i]);
        qry[r] = (now_ns() - t1) / (50.0 * N);
        if (hits != 50L * N) printf("WRONG HITS %ld\n", hits);
        trie_free(&t);
    }
    qsort(ins, ROUNDS, sizeof(double), cmp_double);
    qsort(qry, ROUNDS, sizeof(double), cmp_double);
    printf("wlen=%2d  insert median=%5.1f ns (min %5.1f)   query median=%5.1f ns\n",
           wlen, ins[ROUNDS / 2], ins[0], qry[ROUNDS / 2]);
}

/* 稳态插入：先预热到目标容量，再在同一棵树上计时新增，剔除 realloc 干扰 */
static void bench_steady(void) {
    trie_t t;
    trie_init(&t);
    char words[N][TRIE_MAX_LEN + 1];
    for (int i = 0; i < N; i++) encode(i, words[i], 6);
    /* 先插一半把池子撑大，再计时插另一半（仍可能偶发扩容，取 min 轮） */
    for (int i = 0; i < N / 2; i++) trie_add(&t, words[i]);
    double best = 1e18;
    for (int r = 0; r < ROUNDS; r++) {
        double t0 = now_ns();
        for (int i = N / 2; i < N; i++) trie_add(&t, words[i]);
        double dt = (now_ns() - t0) / (N / 2);
        if (dt < best) best = dt;
        /* 回滚：直接重建，保证下一轮同样的键是新插入 */
        trie_free(&t);
        trie_init(&t);
        for (int i = 0; i < N / 2; i++) trie_add(&t, words[i]);
    }
    trie_free(&t);
    printf("steady-state insert best=%5.1f ns/op (6-char words, no realloc)\n", best);
}

int main(void) {
    int lens[] = {1, 3, 8, 16, 32, 64};
    for (unsigned i = 0; i < sizeof(lens) / sizeof(lens[0]); i++)
        bench_length(lens[i]);
    bench_steady();
    return 0;
}
