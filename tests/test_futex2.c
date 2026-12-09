#include <stdio.h>
#include "futex2.h"
int main(void) {
    fw_t f;
    fw_init(&f);
    printf("futex2: wait1=%d waiters=%d\n", fw_wait(&f), fw_waiters(&f));
    fw_wake(&f, 3);
    printf("futex2: wake3 waiters=%d (expect >= 0)\n", fw_waiters(&f));
    return 0;
}
