#include "vclock.h"
void vc_init(vc_t *v) { for (int i = 0; i < VN; i++) v->c[i] = 0; }
void vc_inc(vc_t *v, int node) { if (node >= 0 && node < VN) v->c[node]++; }
int vc_cmp(const vc_t *a, const vc_t *b) {
    int le = 1, ge = 1;
    /* 比较用了 > 和 < 两遍但没累计到 le/ge，并发判定失效 */
    for (int i = 0; i < VN; i++) { if (a->c[i] > b->c[i]) le = 0; }
    for (int i = 0; i < VN; i++) { if (a->c[i] < b->c[i]) ge = 0; }
    if (le && !ge) return 1;
    if (ge && !le) return -1;
    return 0;
}
