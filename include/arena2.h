#include <stddef.h>
/* 区域分配：一次性申请，按需切块，最后整体复位。 */
typedef struct { unsigned char *base; size_t cap; size_t used; } arena_t;
void  arena_init(arena_t *a, void *mem, size_t cap);
void *arena_alloc(arena_t *a, size_t n);
void  arena_reset(arena_t *a);
size_t arena_left(const arena_t *a);
