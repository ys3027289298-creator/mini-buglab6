#include <stddef.h>
/* 事件表：注册 fd 与关注的事件。 */
#define EP 8
typedef struct { int fd; unsigned mask; int used; } epent_t;
typedef struct { epent_t e[EP]; int n; } ept_t;
void ep_init(ept_t *t);
int  ep_add(ept_t *t, int fd, unsigned mask);
int  ep_del(ept_t *t, int fd);
int  ep_count(const ept_t *t);
