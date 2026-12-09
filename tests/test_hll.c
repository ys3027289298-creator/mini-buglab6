#include <stdio.h>
#include "hll.h"
int main(void) {
    hll_t h;
    hll_init(&h);
    for (unsigned i = 0; i < 10000; i++) hll_add(&h, i);
    printf("hll: added 10000, estimate=%u (error %.0f%%)\n",
           hll_est(&h), 100.0 * ((double)hll_est(&h) - 10000.0) / 10000.0);
    return 0;
}
