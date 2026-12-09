#include <stddef.h>
/* 压实：把两层按 key 合并，同 key 保留新的一层。 */
typedef struct { int key; int val; int lvl; } kv_t;
int compact_merge(const kv_t *a, int na, const kv_t *b, int nb, kv_t *out, int cap);
