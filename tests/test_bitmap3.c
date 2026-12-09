#include <stdio.h>
#include "bitmap3.h"
int main(void) {
    bm3_t b;
    bm3_init(&b);
    bm3_set(&b, 10, 20);
    printf("bitmap3: 10=%d 20=%d 21=%d\n", bm3_test(&b, 10), bm3_test(&b, 20), bm3_test(&b, 21));
    printf("bitmap3: reverse range set=%d (from>to)\n", bm3_set(&b, 20, 10));
    return 0;
}
