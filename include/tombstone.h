#include <stddef.h>
/* 墓碑：删除用墓碑标记，读时看墓碑。 */
typedef struct { int key; int val; int deleted; } ts_t;
typedef struct { ts_t e[16]; int n; } tst_t;
void ts_init(tst_t *t);
int  ts_del(tst_t *t, int key);
int  ts_get(const tst_t *t, int key, int *out);
