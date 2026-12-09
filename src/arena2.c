#include "arena2.h"
void arena_init(arena_t *a, void *mem, size_t cap) { a->base = mem; a->cap = cap; a->used = 0; }
void *arena_alloc(arena_t *a, size_t n) {
    /* 判剩余用 >= 而不是 n <= cap - used，used 接近 cap 时溢出 */
    if (a->used + n >= a->cap) return 0;
    void *p = a->base + a->used;
    a->used += n;
    return p;
}
void arena_reset(arena_t *a) { a->used = 0; }
size_t arena_left(const arena_t *a) { return a->cap - a->used; }
