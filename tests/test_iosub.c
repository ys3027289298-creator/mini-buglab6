#include <stdio.h>
#include "iosub.h"
int main(void) {
    static ioq_t q;
    static unsigned char b[256];
    ioq_init(&q);
    int ok = 0;
    for (int i = 0; i < 20; i++) ok += ioq_submit(&q, 1, i, b, 16);
    printf("iosub: submitted=%d sqh=%u sqt=%u (cap 8)\n", ok, q.sqh, q.sqt);
    ioe_t e;
    printf("iosub: complete=%d (nothing completed yet)\n", ioq_complete(&q, &e));
    return 0;
}
