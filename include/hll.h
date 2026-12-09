#include <stddef.h>
/* 基数估计：按哈希的尾零个数记寄存器最大值。 */
#define HL 16
typedef struct { unsigned char reg[HL]; } hll_t;
void hll_init(hll_t *h);
void hll_add(hll_t *h, unsigned key);
unsigned hll_est(const hll_t *h);
