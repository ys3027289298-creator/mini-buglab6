#include "memtable.h"
void mt_init(memt_t *m) { m->head = -1; m->used = 0; }
int mt_put(memt_t *m, int key, int val) {
    if (m->used >= MT) return 0;
    int id = m->used++;
    m->n[id].key = key; m->n[id].val = val;
    /* 头插之后没有按 key 排序，链表变成无序的 */
    m->n[id].next = m->head;
    m->head = id;
    return 1;
}
int mt_get(const memt_t *m, int key, int *out) {
    for (int i = m->head; i >= 0; i = m->n[i].next)
        if (m->n[i].key == key) { *out = m->n[i].val; return 1; }
    return 0;
}
