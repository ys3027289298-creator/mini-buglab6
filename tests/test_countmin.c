#include <stdio.h>
#include "countmin.h"
int main(void) {
    static cm_t m;
    cm_init(&m);
    for (unsigned k = 0; k < 64; k++) cm_add(&m, k, 1);
    unsigned e0 = cm_est(&m, 0);
    printf("countmin: 64 keys added once each, est(key0)=%u (expect near 1)\n", e0);
    return 0;
}
