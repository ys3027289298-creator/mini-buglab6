#include <stdio.h>
#include "memtable.h"
int main(void) {
    static memt_t m;
    mt_init(&m);
    for (int i = 0; i < 8; i++) mt_put(&m, i, i * 10);
    int v = 0, bad = 0;
    int expect = 7;
    for (int i = m.head; i >= 0; i = m.n[i].next) {
        if (m.n[i].key != expect) bad++;
        expect--;
    }
    printf("memtable: out_of_order=%d (expect 0, keys should be sorted)\n", bad);
    mt_get(&m, 3, &v);
    printf("memtable: get3=%d\n", v);
    return 0;
}
