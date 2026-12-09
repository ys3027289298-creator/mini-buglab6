#include "raftlog.h"
void rlog2_init(rlog2_t *r) { r->n = 0; }
int rlog2_append(rlog2_t *r, unsigned term, unsigned idx, int val) {
    /* 没有判 idx 是否等于上一条加一，跳号的也接受 */
    if (r->n >= 32) return 0;
    r->e[r->n].term = term; r->e[r->n].idx = idx; r->e[r->n].val = val;
    r->n++;
    return 1;
}
int rlog2_last_idx(const rlog2_t *r) { return r->n ? (int)r->e[r->n-1].idx : 0; }
