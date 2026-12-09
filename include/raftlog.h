#include <stddef.h>
/* 复制日志：按任期与序号追加，只接受连续的。 */
typedef struct { unsigned term; unsigned idx; int val; } rent_t;
typedef struct { rent_t e[32]; int n; } rlog2_t;
void rlog2_init(rlog2_t *r);
int  rlog2_append(rlog2_t *r, unsigned term, unsigned idx, int val);
int  rlog2_last_idx(const rlog2_t *r);
