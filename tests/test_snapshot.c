#include <stdio.h>
#include "snapshot.h"
int main(void) {
    snap_t s;
    snap_init(&s);
    snap_put(&s, 1, 100, 1);
    snap_put(&s, 1, 200, 2);
    snap_put(&s, 1, 300, 3);
    int a = 0, b = 0, c = 0;
    snap_at(&s, 1, 1, &a); snap_at(&s, 1, 2, &b); snap_at(&s, 1, 3, &c);
    printf("snapshot: at seq1=%d seq2=%d seq3=%d (expect 100 200 300)\n", a, b, c);
    return 0;
}
