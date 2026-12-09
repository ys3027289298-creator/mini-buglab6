#include <stdio.h>
#include "sstable.h"
static unsigned char buf[64];
int main(void) {
    sst_t s;
    s.data = buf; s.dlen = 64; s.n = 3;
    s.idx[0].off = 0;  s.idx[0].len = 8; s.idx[0].key = 10;
    s.idx[1].off = 8;  s.idx[1].len = 8; s.idx[1].key = 20;
    s.idx[2].off = 16; s.idx[2].len = 8; s.idx[2].key = 30;
    printf("sstable: find10=%ld find25=%ld (25 must be -1)\n", sst_find(&s, 10), sst_find(&s, 25));
    return 0;
}
