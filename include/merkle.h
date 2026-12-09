#include <stddef.h>
#include <stdint.h>
/* 默克尔树：叶子两两合并成父节点。 */
#define MK 8
typedef struct { uint32_t h[MK]; int n; } mk_t;
void mk_init(mk_t *m);
void mk_leaf(mk_t *m, int i, uint32_t h);
uint32_t mk_root(const mk_t *m);
