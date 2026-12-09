#include <stdio.h>
#include "compaction.h"
int main(void) {
    kv_t a[2] = {{1, 100, 0}, {2, 200, 0}};
    kv_t b[2] = {{1, 999, 1}, {3, 300, 1}};
    kv_t out[8];
    int n = compact_merge(a, 2, b, 2, out, 8);
    printf("compaction: n=%d\n", n);
    for (int i = 0; i < n; i++) printf("  key=%d val=%d lvl=%d\n", out[i].key, out[i].val, out[i].lvl);
    printf("compaction: key1 val=%d (expect 999 from new layer)\n", out[0].val);
    return 0;
}
