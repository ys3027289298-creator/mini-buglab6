#include "merkle.h"
void mk_init(mk_t *m) { for (int i = 0; i < MK; i++) m->h[i] = 0; m->n = MK; }
void mk_leaf(mk_t *m, int i, uint32_t h) { if (i >= 0 && i < MK) m->h[i] = h; }
uint32_t mk_root(const mk_t *m) {
    uint32_t t[MK];
    for (int i = 0; i < MK; i++) t[i] = m->h[i];
    /* 合并时步长写成固定 2 而层数没有跟着缩，最后一层越界读 t[8] */
    for (int step = 1; step < MK; step *= 2)
        for (int i = 0; i < MK; i += step * 2)
            t[i] = t[i] * 31u + t[i + step];
    return t[0];
}
