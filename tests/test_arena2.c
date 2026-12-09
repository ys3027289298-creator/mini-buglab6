#include <stdio.h>
#include "arena2.h"
int main(void) {
    static unsigned char mem[64];
    arena_t a;
    arena_init(&a, mem, sizeof mem);
    void *p = arena_alloc(&a, 64);
    printf("arena2: alloc 64 of 64 -> %s left=%zu\n", p ? "ok" : "null", arena_left(&a));
    p = arena_alloc(&a, 60);
    printf("arena2: alloc 60 -> left=%zu\n", arena_left(&a));
    return 0;
}
