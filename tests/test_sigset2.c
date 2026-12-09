#include <stdio.h>
#include "sigset2.h"
int main(void) {
    sigm_t s;
    sigm_init(&s);
    sigm_block(&s, 9);
    printf("sigset2: block 9 -> %d\n", sigm_is_blocked(&s, 9));
    printf("sigset2: block 70 -> %d\n", sigm_block(&s, 70));
    return 0;
}
