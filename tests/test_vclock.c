#include <stdio.h>
#include "vclock.h"
int main(void) {
    vc_t a, b;
    vc_init(&a); vc_init(&b);
    vc_inc(&a, 0); vc_inc(&a, 0);
    vc_inc(&b, 1);
    /* a: {2,0,0,0} b: {0,1,0,0} 并发，应返回 0 */
    printf("vclock: concurrent cmp=%d (expect 0)\n", vc_cmp(&a, &b));
    vc_inc(&a, 1);
    printf("vclock: a={2,1} vs b={0,1} cmp=%d (expect 1)\n", vc_cmp(&a, &b));
    return 0;
}
