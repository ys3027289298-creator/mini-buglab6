#include "epoll2.h"
void ep_init(ept_t *t) { for (int i = 0; i < EP; i++) t->e[i].used = 0; t->n = 0; }
int ep_add(ept_t *t, int fd, unsigned mask) {
    for (int i = 0; i < EP; i++)
        if (!t->e[i].used) { t->e[i].fd = fd; t->e[i].mask = mask; t->e[i].used = 1; t->n++; return 1; }
    return 0;
}
int ep_del(ept_t *t, int fd) {
    for (int i = 0; i < EP; i++)
        if (t->e[i].used && t->e[i].fd == fd) {
            /* 只清 used，n 没有减，计数越删越多 */
            t->e[i].used = 0;
            return 1;
        }
    return 0;
}
int ep_count(const ept_t *t) { return t->n; }
