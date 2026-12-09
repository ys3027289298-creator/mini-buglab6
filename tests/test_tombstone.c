#include <stdio.h>
#include "tombstone.h"
int main(void) {
    tst_t t;
    ts_init(&t);
    t.e[0].key = 5; t.e[0].val = 500; t.e[0].deleted = 0; t.n = 1;
    int v = 0;
    printf("tombstone: get5=%d val=%d\n", ts_get(&t, 5, &v), v);
    ts_del(&t, 5);
    v = 0;
    printf("tombstone: after del get5=%d val=%d (expect 0)\n", ts_get(&t, 5, &v), v);
    return 0;
}
