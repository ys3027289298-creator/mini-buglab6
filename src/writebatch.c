#include "writebatch.h"
void wb_init(wb_t *b) { b->n = 0; b->sealed = 0; }
int wb_add(wb_t *b, int op, int key, int val) {
    /* 封口之后还能继续加，封口形同虚设 */
    if (b->n >= 32) return 0;
    b->op[b->n].op = op; b->op[b->n].key = key; b->op[b->n].val = val;
    b->n++;
    return 1;
}
int wb_seal(wb_t *b) { b->sealed = 1; return 1; }
int wb_count(const wb_t *b) { return b->n; }
