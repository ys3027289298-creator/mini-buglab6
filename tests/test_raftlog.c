#include <stdio.h>
#include "raftlog.h"
int main(void) {
    rlog2_t r;
    rlog2_init(&r);
    rlog2_append(&r, 1, 1, 10);
    rlog2_append(&r, 1, 5, 50);   /* 跳号 */
    printf("raftlog: n=%d last_idx=%d (idx 5 skipped 2,3,4)\n", r.n, rlog2_last_idx(&r));
    return 0;
}
