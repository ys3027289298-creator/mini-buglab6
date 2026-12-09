#include "hll.h"
void hll_init(hll_t *h) { for (int i = 0; i < HL; i++) h->reg[i] = 0; }
void hll_add(hll_t *h, unsigned key) {
    unsigned hash = key * 2654435761u;
    /* 桶号与尾零个数用了同一个掩码，桶与值相关，估计严重偏低 */
    int bucket = hash & (HL - 1);
    int zeros = __builtin_ctz(hash | (1u << 31));
    if (zeros > h->reg[bucket]) h->reg[bucket] = (unsigned char)zeros;
}
unsigned hll_est(const hll_t *h) {
    double s = 0;
    for (int i = 0; i < HL; i++) s += 1.0 / (double)(1u << h->reg[i]);
    double e = 0.7213 / (1.0 + 1.079 / HL) * HL * HL / s;
    return (unsigned)(e + 0.5);
}
