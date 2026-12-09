#include <stddef.h>
/* 事件表：注册 fd 与关注的事件。容量可在编译期用 -DEP=容量 覆盖，覆盖 8..3268 各档。 */
#ifndef EP
#define EP 8
#endif
typedef struct { int fd; unsigned mask; int used; } epent_t;
typedef struct { epent_t e[EP]; int n; } ept_t;
void ep_init(ept_t *t);
int  ep_add(ept_t *t, int fd, unsigned mask);
int  ep_del(ept_t *t, int fd);
int  ep_count(const ept_t *t);
