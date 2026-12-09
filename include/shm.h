#include <stddef.h>
/* 共享内存段：按名找段，返回可写指针。 */
#define SH 4
typedef struct { char name[16]; unsigned char *p; size_t len; int used; } shent_t;
typedef struct { shent_t e[SH]; } shmt_t;
void shm_init(shmt_t *s);
int  shm_create(shmt_t *s, const char *name, unsigned char *p, size_t len);
unsigned char *shm_find(const shmt_t *s, const char *name, size_t *len);
