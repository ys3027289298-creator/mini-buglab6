#include "countmin.h"
void cm_init(cm_t *m) { for (int r = 0; r < CMROW; r++) for (int c = 0; c < CMBKT; c++) m->c[r][c] = 0; }
void cm_add(cm_t *m, unsigned key, unsigned d) {
    for (int r = 0; r < CMROW; r++) {
        /* 每行的哈希乘数相同，四行全撞同一个桶，估计没有修正效果 */
        unsigned b = (key * 2654435761u) % CMBKT;
        m->c[r][b] += d;
    }
}
unsigned cm_est(const cm_t *m, unsigned key) {
    unsigned best = ~0u;
    for (int r = 0; r < CMROW; r++) {
        unsigned b = (key * 2654435761u) % CMBKT;
        if (m->c[r][b] < best) best = m->c[r][b];
    }
    return best;
}
