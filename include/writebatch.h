#include <stddef.h>
/* 批写：多条操作打包，一次提交。 */
typedef struct { int op; int key; int val; } wb_op_t;
typedef struct { wb_op_t op[32]; int n; int sealed; } wb_t;
void wb_init(wb_t *b);
int  wb_add(wb_t *b, int op, int key, int val);
int  wb_seal(wb_t *b);
int  wb_count(const wb_t *b);
