#include "trie2.h"
#include <stdlib.h>
#include <string.h>

/* 容量不足时倍增扩容，硬上限 TRIE_MAX_NODES（含根节点）；声明前置供 trie_init 使用 */
static int trie_grow(trie_t *t);

void trie_init(trie_t *t) {
    t->n = NULL;
    t->used = 0;
    t->cap = 0;
    /* 预建节点池，节点 0 由 trie_grow 初始化为全 -1/word=0，根固定占 0 */
    if (!trie_grow(t)) return;
    t->used = 1;
}

void trie_free(trie_t *t) {
    free(t->n);
    t->n = NULL;
    t->used = 0;
    t->cap = 0;
}

/* 容量不足时倍增扩容，硬上限 TRIE_MAX_NODES（含根节点） */
static int trie_grow(trie_t *t) {
    if (t->used >= TRIE_MAX_NODES) return 0;
    int ncap = t->cap ? t->cap * 2 : 64;
    if (ncap > TRIE_MAX_NODES) ncap = TRIE_MAX_NODES;
    trnode_t *nn = (trnode_t *)realloc(t->n, (size_t)ncap * sizeof(*nn));
    if (!nn) return 0;
    for (int i = t->cap; i < ncap; i++) {
        for (int c = 0; c < TRIE_ALPHA; c++) nn[i].child[c] = -1;
        nn[i].word = 0;
    }
    t->n = nn;
    t->cap = ncap;
    return 1;
}

int trie_add(trie_t *t, const char *w) {
    if (!t || !w) return 0;
    size_t len = strlen(w);
    if (len == 0 || len > TRIE_MAX_LEN) return 0;
    for (size_t i = 0; i < len; i++) {
        int c = w[i] - 'a';
        if (c < 0 || c >= TRIE_ALPHA) return 0;
    }
    /* 节点 0 是根，trie_init 已建好初始池 */
    int cur = 0;
    for (size_t i = 0; i < len; i++) {
        int c = w[i] - 'a';
        if (t->n[cur].child[c] < 0) {
            if (t->used >= t->cap && !trie_grow(t)) return 0;
            int id = t->used++;      /* 根占 0，新节点从 1 开始，不覆盖根 */
            t->n[cur].child[c] = id;
        }
        cur = t->n[cur].child[c];    /* 沿字符路径下移，不再跳回根 */
    }
    t->n[cur].word = 1;              /* 词尾标记只打在终态节点 */
    return 1;
}

int trie_has(const trie_t *t, const char *w) {
    if (!t || !w || t->cap == 0) return 0;
    int cur = 0;
    for (const char *p = w; *p; p++) {
        int c = *p - 'a';
        if (c < 0 || c >= TRIE_ALPHA) return 0;
        cur = t->n[cur].child[c];
        if (cur < 0) return 0;       /* 路径中途断开，必未插入过 */
    }
    return t->n[cur].word;           /* 走到节点还不够，须是词终节点 */
}

/* 深度优先枚举以 node 为根的全部词终，结果追加进 out；
 * buf 复用同一条回溯路径，深度不超过 TRIE_MAX_LEN */
static void trie_collect(const trie_t *t, int node, char *buf, int depth,
                         char out[][TRIE_MAX_LEN + 1], int cap, int *count) {
    if (t->n[node].word) {
        buf[depth] = '\0';
        if (*count < cap) strcpy(out[*count], buf);
        (*count)++;
    }
    if (depth >= TRIE_MAX_LEN) return;   /* 词长封顶，buf 下标至多到 TRIE_MAX_LEN */
    for (int c = 0; c < TRIE_ALPHA; c++) {
        int next = t->n[node].child[c];
        if (next < 0) continue;
        buf[depth] = (char)('a' + c);
        trie_collect(t, next, buf, depth + 1, out, cap, count);
    }
}

int trie_prefix(const trie_t *t, const char *prefix,
                char out[][TRIE_MAX_LEN + 1], int cap) {
    if (!t || !prefix || cap < 0 || t->cap == 0) return 0;
    int cur = 0;
    for (const char *p = prefix; *p; p++) {
        int c = *p - 'a';
        if (c < 0 || c >= TRIE_ALPHA) return 0;
        cur = t->n[cur].child[c];
        if (cur < 0) return 0;       /* 前缀本身不存在，无任何命中 */
    }
    int count = 0;
    /* 最长 64 字符 + 词尾 NUL，多留一字节供回溯时的下探字符暂存 */
    char buf[TRIE_MAX_LEN + 2];
    size_t plen = strlen(prefix);
    memcpy(buf, prefix, plen);
    trie_collect(t, cur, buf, (int)plen, out, cap, &count);
    return count;
}
