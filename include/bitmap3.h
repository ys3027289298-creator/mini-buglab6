#include <stddef.h>
/* 位图范围置位：把 [from, to] 置一。 */
#define BMB 128
typedef struct { unsigned long long w[BMB / 64]; } bm3_t;
void bm3_init(bm3_t *b);
int  bm3_set(bm3_t *b, int from, int to);
int  bm3_test(const bm3_t *b, int i);
