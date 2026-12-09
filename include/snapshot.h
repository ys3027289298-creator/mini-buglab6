#include <stddef.h>
/* 快照：按序号取某一时刻的视图。 */
typedef struct { int key; int val; unsigned seq; } snap_ent_t;
typedef struct { snap_ent_t e[32]; int n; } snap_t;
void snap_init(snap_t *s);
int  snap_put(snap_t *s, int key, int val, unsigned seq);
int  snap_at(const snap_t *s, int key, unsigned seq, int *out);
