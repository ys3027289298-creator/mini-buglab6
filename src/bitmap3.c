#include "bitmap3.h"
void bm3_init(bm3_t *b) { for (int i = 0; i < BMB / 64; i++) b->w[i] = 0; }
int bm3_set(bm3_t *b, int from, int to) {
    /* 只判了 from 与 to 上界，没有判 from <= to，反区间会写成死循环 */
    if (from < 0 || to >= BMB) return 0;
    for (int i = from; i <= to; i++) b->w[i / 64] |= 1ull << (i % 64);
    return 1;
}
int bm3_test(const bm3_t *b, int i) {
    if (i < 0 || i >= BMB) return 0;
    return (b->w[i / 64] >> (i % 64)) & 1ull;
}
