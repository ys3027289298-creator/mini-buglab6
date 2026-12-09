#include "hll.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* 固定种子的 64 位混合（splitmix64）。同键永远得到同一哈希，
 * 且高低位都经过雪崩，桶位与排名位来自同一个哈希的不相交比特段，
 * 不会再出现“桶号和尾零用同一批位”的相关性。 */
#define HLL_SALT 0x5eed12349a77b1e5ULL

static uint64_t hll_mix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

/* HLL 修正系数 alpha_m：m>=16 时用 Flajolet 近似式。 */
static double hll_alpha(unsigned m) {
    return 0.7213 / (1.0 + 1.079 / (double)m);
}

/* 寄存器只增不减：排名更大才覆盖，因此调和和只减不增、估计只增不减。 */
static unsigned long long hll_estimate_regs(const unsigned char *reg, unsigned m) {
    double sum = 0.0;
    unsigned zeros = 0;
    for (unsigned i = 0; i < m; i++) {
        unsigned r = reg[i];
        sum += ldexp(1.0, -(int)r); /* 2^-r */
        if (r == 0)
            zeros++;
    }
    double alpha = hll_alpha(m);
    double raw = alpha * (double)m * (double)m / sum;
    /* 小基数区间用线性计数 m*ln(m/V)，避免 N 远小于 m 时原始调和式
     * 被大量零寄存器顶出基线；V 随插入单调下降，这条分支同样单调。 */
    if (raw < 2.5 * (double)m && zeros > 0)
        return (unsigned long long)((double)m * log((double)m / (double)zeros) + 0.5);
    return (unsigned long long)(raw + 0.5);
}

/* 把哈希 hsh 按 p 位桶、其余位算排名，更新 m 个寄存器。
 * 桶取低 p 位；排名 = 桶位以上比特中第一个 1 的位置（1 起），
 * 即 1 + ctz(hsh >> p)，与 2^-r 的 HLL 约定一致（旧实现少了 +1，
 * 相当于每个寄存器项翻倍、估计整体砍半）。 */
static void hll_reg_update(unsigned char *reg, unsigned p, unsigned m, uint64_t hsh) {
    unsigned idx = (unsigned)(hsh & (uint64_t)(m - 1u));
    uint64_t tail = hsh >> p;
    int rank = tail ? 1 + __builtin_ctzll(tail) : (int)(64u - p + 1u);
    if (rank > reg[idx])
        reg[idx] = (unsigned char)rank;
}

/* ---------------- 遗留 16 寄存器接口 ---------------- */

void hll_init(hll_t *h) {
    memset(h->reg, 0, sizeof(h->reg));
}

void hll_add(hll_t *h, unsigned key) {
    uint64_t hsh = hll_mix64((uint64_t)key ^ HLL_SALT);
    hll_reg_update(h->reg, 4u, HL, hsh); /* HL == 16 == 1<<4 */
}

unsigned hll_est(const hll_t *h) {
    return (unsigned)hll_estimate_regs(h->reg, HL);
}

/* ---------------- 通用精度接口 ---------------- */

void hllx_init_buf(hllx_t *h, unsigned p, unsigned char *buf) {
    if (p < HLLX_P_MIN) p = HLLX_P_MIN;
    if (p > HLLX_P_MAX) p = HLLX_P_MAX;
    h->p = p;
    h->m = 1u << p;
    h->reg = buf;
    h->owned = 0;
    memset(buf, 0, h->m);
}

void hllx_init(hllx_t *h, unsigned p) {
    if (p < HLLX_P_MIN) p = HLLX_P_MIN;
    if (p > HLLX_P_MAX) p = HLLX_P_MAX;
    h->p = p;
    h->m = 1u << p;
    h->reg = (unsigned char *)calloc(h->m, 1);
    h->owned = (h->reg != NULL);
}

void hllx_free(hllx_t *h) {
    if (h->owned && h->reg)
        free(h->reg);
    h->reg = NULL;
    h->owned = 0;
    h->p = h->m = 0;
}

void hllx_clear(hllx_t *h) {
    if (h->reg)
        memset(h->reg, 0, h->m);
}

void hllx_add_u64(hllx_t *h, uint64_t key) {
    uint64_t hsh = hll_mix64(key ^ HLL_SALT);
    hll_reg_update(h->reg, h->p, h->m, hsh);
}

unsigned long long hllx_estimate(const hllx_t *h) {
    return hll_estimate_regs(h->reg, h->m);
}

void hllx_merge(hllx_t *dst, const hllx_t *src) {
    if (!dst->reg || !src->reg || dst->m != src->m)
        return; /* 只合并同精度草图 */
    for (unsigned i = 0; i < dst->m; i++)
        if (src->reg[i] > dst->reg[i])
            dst->reg[i] = src->reg[i];
}

/* ---------------- 估算表序列化 ---------------- */

static void put_le32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static uint32_t get_le32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

size_t hllx_serialize(const hllx_t *h, void *out, size_t cap) {
    if (!h || !h->reg || h->p < HLLX_P_MIN || h->p > HLLX_P_MAX)
        return 0;
    size_t total = HLLX_HDR_LEN + (size_t)h->m;
    if (!out || cap < total)
        return 0;
    unsigned char *b = (unsigned char *)out;
    b[0] = 'H'; b[1] = 'L'; b[2] = 'L'; b[3] = '1';
    b[4] = (unsigned char)HLLX_VERSION;
    b[5] = (unsigned char)h->p;
    put_le32(b + 6, h->m);
    b[10] = 0; b[11] = 0; /* reserved */
    memcpy(b + HLLX_HDR_LEN, h->reg, h->m);
    return total;
}

size_t hllx_deserialize(hllx_t *h, const void *in, size_t len) {
    if (!h || !in || h->reg != NULL)
        return 0; /* h 需零初始化或已 hllx_free */
    const unsigned char *b = (const unsigned char *)in;
    if (len < HLLX_HDR_LEN)
        return 0;
    if (b[0] != 'H' || b[1] != 'L' || b[2] != 'L' || b[3] != '1')
        return 0;
    if (b[4] != HLLX_VERSION)
        return 0;
    unsigned p = b[5];
    uint32_t m = get_le32(b + 6);
    if (p < HLLX_P_MIN || p > HLLX_P_MAX || m != (1u << p))
        return 0;
    if (len != HLLX_HDR_LEN + (size_t)m)
        return 0;

    unsigned char *reg = (unsigned char *)malloc(m);
    if (!reg)
        return 0;
    memcpy(reg, b + HLLX_HDR_LEN, m);
    h->p = p;
    h->m = m;
    h->reg = reg;
    h->owned = 1;
    return len;
}
