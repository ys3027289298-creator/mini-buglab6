#include "snapshot.h"
void snap_init(snap_t *s) { s->n = 0; }
int snap_put(snap_t *s, int key, int val, unsigned seq) {
    for (int i = 0; i < s->n; i++)
        if (s->e[i].key == key) { s->e[i].val = val; s->e[i].seq = seq; return 1; }
    if (s->n >= 32) return 0;
    s->e[s->n].key = key; s->e[s->n].val = val; s->e[s->n].seq = seq; s->n++;
    return 1;
}
int snap_at(const snap_t *s, int key, unsigned seq, int *out) {
    for (int i = 0; i < s->n; i++)
        if (s->e[i].key == key && s->e[i].seq <= seq) { *out = s->e[i].val; return 1; }
    return 0;
}
