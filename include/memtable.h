#include <stddef.h>
/* 内存表：跳表实现，插入与查找。 */
#define MT 64
typedef struct { int key; int val; int next; } mtnode_t;
typedef struct { mtnode_t n[MT]; int head; int used; } memt_t;
void mt_init(memt_t *m);
int  mt_put(memt_t *m, int key, int val);
int  mt_get(const memt_t *m, int key, int *out);
