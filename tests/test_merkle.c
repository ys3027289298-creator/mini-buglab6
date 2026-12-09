#include <stdio.h>
#include "merkle.h"
int main(void) {
    mk_t m;
    mk_init(&m);
    for (int i = 0; i < MK; i++) mk_leaf(&m, i, (uint32_t)(i + 1));
    printf("merkle: root=0x%08x\n", mk_root(&m));
    return 0;
}
