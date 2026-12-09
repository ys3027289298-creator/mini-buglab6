#include "tombstone.h"
void ts_init(tst_t *t) { t->n = 0; }
int ts_del(tst_t *t, int key) {
    for (int i = 0; i < t->n; i++)
        if (t->e[i].key == key) {
            /* 只置标记，没有清掉值，读的时候还是能读到 */
            t->e[i].deleted = 1;
            return 1;
        }
    return 0;
}
int ts_get(const tst_t *t, int key, int *out) {
    for (int i = 0; i < t->n; i++)
        if (t->e[i].key == key) { *out = t->e[i].val; return 1; }
    return 0;
}
