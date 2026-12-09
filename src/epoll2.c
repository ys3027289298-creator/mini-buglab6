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
            /* 命中真实存在的槽位才清 used 并递减计数；
               重复删除同一 fd 时槽位 used 已为 0，命中不了，计数只减一次 */
            t->e[i].used = 0;
            t->n--;
            return 1;
        }
    return 0;
}
int ep_count(const ept_t *t) { return t->n; }
