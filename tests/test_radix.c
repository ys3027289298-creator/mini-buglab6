#include <stdio.h>
#include "radix.h"
int main(void) {
    static radix_t r;
    rx_init(&r);
    rx_put(&r, 0x01020304u, 111);
    rx_put(&r, 0x05060708u, 222);
    int a = 0, b = 0;
    rx_get(&r, 0x01020304u, &a);
    rx_get(&r, 0x05060708u, &b);
    printf("radix: first=%d second=%d (expect 111 222)\n", a, b);
    return 0;
}
