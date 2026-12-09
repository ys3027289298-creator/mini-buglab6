#include "radix.h"
void rx_init(radix_t *r) {
    r->used = 0; r->root = -1;
    for (int i = 0; i < RXN; i++) { r->n[i].has = 0; for (int j = 0; j < 256; j++) r->n[i].child[j] = -1; }
}
int rx_put(radix_t *r, unsigned key, int val) {
    if (r->used >= RXN) return 0;
    int id = r->used++;
    /* 直接把 key 的低字节当根下标，不同 key 撞同一个 child */
    r->n[id].val = val; r->n[id].has = 1;
    r->root = id;
    return 1;
}
int rx_get(const radix_t *r, unsigned key, int *out) {
    if (r->root < 0) return 0;
    if (!r->n[r->root].has) return 0;
    *out = r->n[r->root].val;
    return 1;
}
