#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "trie2.h"

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } \
} while (0)

/* 把 0..26^k-1 编成定长小写字母串，定长编码保证互不相同、互不前缀 */
static void encode(int value, char *out, int len) {
    for (int i = len - 1; i >= 0; i--) {
        out[i] = (char)('a' + (value % 26));
        value /= 26;
    }
    out[len] = '\0';
}

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e9 + ts.tv_nsec;
}

static void test_basic(void) {
    trie_t t;
    trie_init(&t);
    trie_add(&t, "cat");
    trie_add(&t, "car");
    /* 需求 1：插进去的查得到 */
    CHECK(trie_has(&t, "cat") == 1, "inserted cat found");
    CHECK(trie_has(&t, "car") == 1, "inserted car found");
    /* 需求 2：没插过的查不到，包括路径上根本不存在的 dog */
    CHECK(trie_has(&t, "dog") == 0, "unrelated dog not found");
    /* 需求 3/4：只有前缀相同、后缀不同的词互不影响；前缀本身不是词 */
    CHECK(trie_has(&t, "ca") == 0, "prefix-only ca is not a word");
    CHECK(trie_has(&t, "cab") == 0, "sibling cab not found");
    CHECK(trie_has(&t, "cats") == 0, "extension cats not found");
    CHECK(trie_has(&t, "c") == 0, "single char c is not a word");
    trie_free(&t);
}

static void test_single_then_two(void) {
    trie_t t;
    trie_init(&t);
    /* 只插一个词时，只有它自己命中 */
    trie_add(&t, "apple");
    CHECK(trie_has(&t, "apple") == 1, "only apple present");
    CHECK(trie_has(&t, "app") == 0, "app not yet inserted");
    CHECK(trie_has(&t, "apply") == 0, "apply not inserted");
    CHECK(trie_has(&t, "banana") == 0, "banana not inserted");
    /* 再插前缀词和后缀分叉词，三者各自独立 */
    trie_add(&t, "app");
    trie_add(&t, "apply");
    CHECK(trie_has(&t, "apple") == 1, "apple still found");
    CHECK(trie_has(&t, "app") == 1, "app now found");
    CHECK(trie_has(&t, "apply") == 1, "apply now found");
    CHECK(trie_has(&t, "appl") == 0, "appl remains prefix-only");
    CHECK(trie_has(&t, "apples") == 0, "apples never inserted");
    trie_free(&t);
}

static void test_all_lengths(void) {
    trie_t t;
    trie_init(&t);
    char w[TRIE_MAX_LEN + 1];
    /* 词长 1..64 每一档各插一个：a^(L-1)b，彼此不互为前缀 */
    for (int L = 1; L <= TRIE_MAX_LEN; L++) {
        memset(w, 'a', (size_t)L);
        w[L - 1] = 'b';
        w[L] = '\0';
        CHECK(trie_add(&t, w) == 1, "insert each length 1..64");
    }
    for (int L = 1; L <= TRIE_MAX_LEN; L++) {
        memset(w, 'a', (size_t)L);
        w[L - 1] = 'b';
        w[L] = '\0';
        CHECK(trie_has(&t, w) == 1, "each length word found");
        /* 同长度但末字符不同：共享 L-1 个前缀字符，必须区分开 */
        w[L - 1] = 'c';
        CHECK(trie_has(&t, w) == 0, "same-length sibling not found");
        /* 纯 a 串是这些词的前缀但本身没插过 */
        w[L - 1] = 'a';
        CHECK(trie_has(&t, w) == 0, "pure-a prefix not a word");
    }
    trie_free(&t);
}

static void test_invalid_inputs(void) {
    trie_t t;
    trie_init(&t);
    CHECK(trie_add(&t, "") == 0, "empty string rejected");
    CHECK(trie_add(&t, "Cat") == 0, "uppercase rejected");
    CHECK(trie_add(&t, "cat1") == 0, "digit rejected");
    char longw[TRIE_MAX_LEN + 2];
    memset(longw, 'a', TRIE_MAX_LEN + 1);
    longw[TRIE_MAX_LEN + 1] = '\0';
    CHECK(trie_add(&t, longw) == 0, "65-char word rejected");
    CHECK(trie_has(&t, "") == 0, "empty string never hits");
    CHECK(trie_has(&t, "cat") == 0, "nothing valid inserted");
    /* 重复插入幂等，且不会制造第二个词终 */
    CHECK(trie_add(&t, "dup") == 1, "first dup insert ok");
    CHECK(trie_add(&t, "dup") == 1, "duplicate insert idempotent");
    CHECK(trie_has(&t, "dup") == 1, "dup found");
    char out[8][TRIE_MAX_LEN + 1];
    CHECK(trie_prefix(&t, "du", out, 8) == 1, "dup counted once under prefix");
    trie_free(&t);
}

static void test_prefix_export(void) {
    trie_t t;
    trie_init(&t);
    trie_add(&t, "cat");
    trie_add(&t, "car");
    trie_add(&t, "card");
    trie_add(&t, "dog");
    char out[16][TRIE_MAX_LEN + 1];

    int n = trie_prefix(&t, "car", out, 16);
    CHECK(n == 2, "prefix car yields car and card");
    int seen_car = 0, seen_card = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(out[i], "car") == 0) seen_car = 1;
        if (strcmp(out[i], "card") == 0) seen_card = 1;
    }
    CHECK(seen_car && seen_card, "prefix results contain exact words");

    CHECK(trie_prefix(&t, "cat", out, 16) == 1, "prefix cat yields one");
    CHECK(trie_prefix(&t, "ca", out, 16) == 3, "prefix ca yields three");
    CHECK(trie_prefix(&t, "x", out, 16) == 0, "missing prefix yields zero");
    CHECK(trie_prefix(&t, "", out, 16) == 4, "empty prefix enumerates all");

    /* 回填缓冲区容量不足：返回总数，只写 cap 项，不越界 */
    char small[1][TRIE_MAX_LEN + 1];
    int total = trie_prefix(&t, "ca", small, 1);
    CHECK(total == 3, "truncated export still reports true total");
    trie_free(&t);
}

static void test_ten_thousand(void) {
    trie_t t;
    trie_init(&t);
    enum { N = 10000 };
    char w[4];
    /* 定长 3 字符 base-26 编码：26^3=17576 > 10000，全部唯一 */
    for (int i = 0; i < N; i++) {
        encode(i, w, 3);
        CHECK(trie_add(&t, w) == 1, "insert 10k words");
    }
    for (int i = 0; i < N; i++) {
        encode(i, w, 3);
        CHECK(trie_has(&t, w) == 1, "every inserted word found");
    }
    /* 没插过的词：编码区间之外的 zzz、4 字符扩展、2 字符短前缀 */
    CHECK(trie_has(&t, "zzz") == 0, "zzz outside inserted range");
    CHECK(trie_has(&t, "aaaa") == 0, "4-char extension not found");
    CHECK(trie_has(&t, "aa") == 0, "short prefix not a word");
    CHECK(trie_has(&t, "zz") == 0, "short zz not a word");

    char (*out)[TRIE_MAX_LEN + 1] = malloc(sizeof(*out) * (N + 1));
    CHECK(out != NULL, "export buffer allocated");
    if (out) {
        int n = trie_prefix(&t, "", out, N + 1);
        CHECK(n == N, "full enumeration returns all 10k");
        /* DFS 按 a-z 固定序输出，相邻严格递增即无重复、无遗漏 */
        int ordered = 1;
        for (int i = 1; i < n; i++)
            if (strcmp(out[i - 1], out[i]) >= 0) { ordered = 0; break; }
        CHECK(ordered, "export is sorted and duplicate-free");
        free(out);
    }
    trie_free(&t);
}

static void test_bench(void) {
    enum { N = 10000 };
    char words[N][4];
    for (int i = 0; i < N; i++) encode(i, words[i], 3);

    /* 均摊插入：从零建池，计时包含 realloc 扩容与节点初始化 */
    trie_t t;
    trie_init(&t);
    double t0 = now_ns();
    for (int i = 0; i < N; i++) trie_add(&t, words[i]);
    double insert_amort = (now_ns() - t0) / N;

    long hits = 0;
    double t1 = now_ns();
    for (int rep = 0; rep < 100; rep++)
        for (int i = 0; i < N; i++)
            hits += trie_has(&t, words[i]);
    double query_ns = (now_ns() - t1) / (100.0 * N);
    CHECK(hits == 100L * N, "bench hit count exact");
    trie_free(&t);

    /* 稳态插入：先把节点池撑到足够大，再计时纯插入（无 realloc 干扰） */
    trie_t s;
    trie_init(&s);
    for (int i = 0; i < N / 2; i++) trie_add(&s, words[i]);
    double t2 = now_ns();
    for (int i = N / 2; i < N; i++) trie_add(&s, words[i]);
    double insert_steady = (now_ns() - t2) / (N / 2);
    trie_free(&s);

    printf("bench: insert amort=%.1f ns  insert steady=%.1f ns  query=%.1f ns (3-char words)\n",
           insert_amort, insert_steady, query_ns);
}

int main(void) {
    test_basic();
    test_single_then_two();
    test_all_lengths();
    test_invalid_inputs();
    test_prefix_export();
    test_ten_thousand();
    test_bench();
    if (failures) {
        printf("trie2: %d FAILURE(S)\n", failures);
        return 1;
    }
    printf("trie2: all checks passed\n");
    return 0;
}
