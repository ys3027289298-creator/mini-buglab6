#include "shm.h"
#include <string.h>
void shm_init(shmt_t *s) { for (int i = 0; i < SH; i++) s->e[i].used = 0; }
int shm_create(shmt_t *s, const char *name, unsigned char *p, size_t len) {
    for (int i = 0; i < SH; i++)
        if (!s->e[i].used) {
            /* 名字用 strncpy 且没有补结尾符，长度正好十六时没有终止 */
            strncpy(s->e[i].name, name, 15);
            s->e[i].p = p; s->e[i].len = len; s->e[i].used = 1;
            return 1;
        }
    return 0;
}
unsigned char *shm_find(const shmt_t *s, const char *name, size_t *len) {
    for (int i = 0; i < SH; i++)
        if (s->e[i].used && !strcmp(s->e[i].name, name)) { *len = s->e[i].len; return s->e[i].p; }
    return 0;
}
