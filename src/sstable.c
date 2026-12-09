#include "sstable.h"
long sst_find(const sst_t *s, int key) {
    /* 索引块按 key 升序，但这里用了线性查找且没判 key 落在区间内 */
    for (int i = 0; i < s->n; i++)
        if (s->idx[i].key == key) return (long)s->idx[i].off;
    return -1;
}
