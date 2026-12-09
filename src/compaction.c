#include "compaction.h"
int compact_merge(const kv_t *a, int na, const kv_t *b, int nb, kv_t *out, int cap) {
    int i = 0, j = 0, m = 0;
    while (i < na && j < nb && m < cap) {
        if (a[i].key < b[j].key) out[m++] = a[i++];
        else if (a[i].key > b[j].key) out[m++] = b[j++];
        else {
            /* 同 key 时保留了 a（旧层），应该保留 b（新层） */
            out[m++] = a[i]; i++; j++;
        }
    }
    while (i < na && m < cap) out[m++] = a[i++];
    while (j < nb && m < cap) out[m++] = b[j++];
    return m;
}
