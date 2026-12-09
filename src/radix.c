#include "radix.h"

#include <stdlib.h>
#include <string.h>

/*
 * 基数树实现：低两个字节做两级 256 路直接路由，高 16 位后缀在叶桶里
 * 开放寻址（结构说明见 radix.h）。所有池都用下标引用，realloc 移动后
 * 不会留下悬空指针；热查询路径只做两次字节表下标读取加一次桶探测。
 */

/* 16/32 位混合终混：把结构化后缀（如顺序键的高位）打散到探测序列。
 * 奇数乘法与异或移位都是双射，重复键不会因哈希而误判。 */
static inline uint32_t rx_mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x85ebca6bu;
    x ^= x >> 13;
    x *= 0xc2b2ae35u;
    x ^= x >> 16;
    return x;
}

static inline unsigned int rx_b0(unsigned key) { return key & 0xffu; }
static inline unsigned int rx_b1(unsigned key) { return (key >> 8) & 0xffu; }
static inline uint32_t rx_suffix(unsigned key) { return (uint32_t)(key >> 16); }

void rx_free(radix_t *r) {
    if (!r) return;
    if (r->bk) {
        for (size_t i = 0; i < r->bk_n; i++) free(r->bk[i].s);
        free(r->bk);
    }
    free(r->t1);
    r->t1 = NULL;
    r->bk = NULL;
    r->t1_n = r->t1_cap = 0;
    r->bk_n = r->bk_cap = 0;
    r->key_n = 0;
    r->magic = 0;
}

void rx_init(radix_t *r) {
    if (!r) return;
    if (r->magic == RX_MAGIC) rx_free(r);
    for (int i = 0; i < 256; i++) r->t0[i] = -1;
    r->t1 = NULL;
    r->bk = NULL;
    r->t1_n = r->t1_cap = 0;
    r->bk_n = r->bk_cap = 0;
    r->key_n = 0;
    r->magic = RX_MAGIC;
}

/* 取（必要时新建）b0 对应的第二层字节表，返回池下标；失败返回 -1。 */
static int rx_get_t1(radix_t *r, unsigned int b0) {
    int id = r->t0[b0];
    if (id >= 0) return id;
    if (r->t1_n == r->t1_cap) {
        size_t nc = r->t1_cap ? r->t1_cap * 2 : 64;
        rxt1_t *p = (rxt1_t *)realloc(r->t1, nc * sizeof(*p));
        if (!p) return -1;
        r->t1 = p;
        r->t1_cap = nc;
    }
    id = (int)r->t1_n++;
    for (int i = 0; i < 256; i++) r->t1[id].bk[i] = -1;
    r->t0[b0] = id;
    return id;
}

/* 取（必要时新建）某第二层表中 b1 对应的叶桶，返回桶池下标；失败 -1。 */
static int rx_get_bucket(radix_t *r, int t1_id, unsigned int b1) {
    int id = r->t1[t1_id].bk[b1];
    if (id >= 0) return id;
    if (r->bk_n == r->bk_cap) {
        size_t nc = r->bk_cap ? r->bk_cap * 2 : 256;
        rxbucket_t *p = (rxbucket_t *)realloc(r->bk, nc * sizeof(*p));
        if (!p) return -1;
        r->bk = p;
        r->bk_cap = nc;
    }
    id = (int)r->bk_n++;
    r->bk[id].s = NULL;
    r->bk[id].cap = 0;
    r->bk[id].n = 0;
    r->t1[t1_id].bk[b1] = id;
    return id;
}

/* 向叶桶写入后缀/值。*is_new 置 1 表示新条目，0 表示后缀已存在
 * （重复键：保留原值，不覆盖）。失败返回 0。 */
static int rx_bucket_put(rxbucket_t *b, uint32_t suf, int val, int *is_new) {
    if (!b->s) {
        b->cap = 16;
        b->s = (rxslot_t *)calloc(b->cap, sizeof(*b->s));
        if (!b->s) return 0;
    }
    /* 负载达到 0.7 先扩容重放，保证探测链短且必能遇到空槽或命中。 */
    if ((uint64_t)(b->n + 1) * 10 >= (uint64_t)b->cap * 7) {
        uint32_t nc = b->cap * 2;
        rxslot_t *ns = (rxslot_t *)calloc(nc, sizeof(*ns));
        if (!ns) return 0;
        uint32_t mask = nc - 1;
        for (uint32_t i = 0; i < b->cap; i++) {
            if (!b->s[i].used) continue;
            uint32_t j = rx_mix(b->s[i].suffix) & mask;
            while (ns[j].used) j = (j + 1) & mask;
            ns[j] = b->s[i];
        }
        free(b->s);
        b->s = ns;
        b->cap = nc;
    }

    uint32_t mask = b->cap - 1;
    uint32_t j = rx_mix(suf) & mask;
    while (b->s[j].used) {
        if (b->s[j].suffix == suf) {
            *is_new = 0; /* 同 (b0,b1,suffix) 即同一个完整键：第一次的值为准 */
            return 1;
        }
        j = (j + 1) & mask;
    }
    b->s[j].used = 1;
    b->s[j].suffix = suf;
    b->s[j].val = val;
    b->n++;
    *is_new = 1;
    return 1;
}

int rx_put(radix_t *r, unsigned key, int val) {
    if (!r || r->magic != RX_MAGIC) return 0;

    int t1_id = rx_get_t1(r, rx_b0(key));
    if (t1_id < 0) return 0;
    int bk_id = rx_get_bucket(r, t1_id, rx_b1(key));
    if (bk_id < 0) return 0;

    int is_new = 0;
    if (!rx_bucket_put(&r->bk[bk_id], rx_suffix(key), val, &is_new)) return 0;
    if (is_new) r->key_n++;
    return 1;
}

int rx_get(const radix_t *r, unsigned key, int *out) {
    if (!r || r->magic != RX_MAGIC || !out) return 0;

    int t1_id = r->t0[rx_b0(key)];
    if (t1_id < 0) return 0;
    int bk_id = r->t1[t1_id].bk[rx_b1(key)];
    if (bk_id < 0) return 0;

    const rxbucket_t *b = &r->bk[bk_id];
    if (!b->s || b->cap == 0) return 0;
    uint32_t suf = rx_suffix(key);
    uint32_t mask = b->cap - 1;
    uint32_t j = rx_mix(suf) & mask;
    for (;;) {
        const rxslot_t *s = &b->s[j];
        if (!s->used) return 0; /* 空槽：键一定不在树里 */
        if (s->suffix == suf) {
            *out = s->val;
            return 1;
        }
        j = (j + 1) & mask;
    }
}

size_t rx_key_count(const radix_t *r)    { return r ? r->key_n : 0; }
size_t rx_route_count(const radix_t *r)  { return r ? r->t1_n : 0; }
size_t rx_bucket_count(const radix_t *r) { return r ? r->bk_n : 0; }
size_t rx_node_count(const radix_t *r) {
    return r ? 1 + r->t1_n + r->bk_n : 0;
}

int rx_audit(const radix_t *r, size_t *reach_keys) {
    if (reach_keys) *reach_keys = 0;
    if (!r || r->magic != RX_MAGIC) return 0;

    int ok = 1;
    size_t keys = 0;
    size_t seen_t1 = 0, seen_bk = 0;

    for (int b0 = 0; b0 < 256; b0++) {
        int t1_id = r->t0[b0];
        if (t1_id < 0) continue;
        if ((size_t)t1_id >= r->t1_n) { ok = 0; continue; }
        seen_t1++;
        const rxt1_t *t1 = &r->t1[t1_id];
        for (int b1 = 0; b1 < 256; b1++) {
            int bk_id = t1->bk[b1];
            if (bk_id < 0) continue;
            if ((size_t)bk_id >= r->bk_n) { ok = 0; continue; }
            seen_bk++;
            const rxbucket_t *b = &r->bk[bk_id];
            if (!b->s || b->cap == 0) {
                if (b->n != 0) ok = 0;
                continue;
            }
            if ((b->cap & (b->cap - 1)) != 0) ok = 0; /* 容量必须是 2 的幂 */
            uint32_t used = 0;
            for (uint32_t i = 0; i < b->cap; i++)
                if (b->s[i].used) used++;
            if (used != b->n) ok = 0; /* 槽位计数与桶计数一致 */
            keys += b->n;
        }
    }

    /* 池里分配出的每张表/每个桶都必须被根路由引用，没有泄漏孤儿。 */
    if (seen_t1 != r->t1_n) ok = 0;
    if (seen_bk != r->bk_n) ok = 0;
    if (keys != r->key_n) ok = 0;

    if (reach_keys) *reach_keys = keys;
    return ok ? 1 : 0;
}
