#include "shm.h"
#include <string.h>

/* FNV-1a，覆盖长度与全部字节；同一名字必得同一槽，不同名字只在
 * 精确比较后才算相同。 */
static unsigned sh_hash(const char *name, size_t n) {
    unsigned x = 2166136261u;
    for (size_t i = 0; i < n; i++) x = (x ^ (unsigned char)name[i]) * 16777619u;
    return x;
}

/* 返回名字所在槽位；未找到时返回第一个空槽。调用方保证表未满。 */
static size_t sh_slot(const shmt_t *s, const char *name, size_t n) {
    size_t i = sh_hash(name, n) & (SH_HSZ - 1u);
    while (s->h[i] >= 0) {
        const shent_t *e = &s->e[s->h[i]];
        if (e->namelen == n && !memcmp(e->name, name, n)) break;
        i = (i + 1u) & (SH_HSZ - 1u);
    }
    return i;
}

void shm_init(shmt_t *s) {
    for (int i = 0; i < SH; i++) s->e[i].used = 0;
    for (int i = 0; i < SH_HSZ; i++) s->h[i] = -1;
    s->used = 0;
}

int shm_create(shmt_t *s, const char *name, unsigned char *p, size_t len) {
    if (!name) return 0;
    size_t n = strlen(name);
    if (n == 0 || n > SH_NLEN) return 0;      /* 只接受 1..64 字节 */
    if (s->used >= SH) return 0;
    size_t slot = sh_slot(s, name, n);
    if (s->h[slot] >= 0) return 0;            /* 同名已存在 */
    int id = (int)s->used++;
    shent_t *e = &s->e[id];
    memcpy(e->name, name, n);
    e->namelen = n;
    e->p = p;
    e->len = len;
    e->used = 1;
    s->h[slot] = id;
    return 1;
}

unsigned char *shm_find(const shmt_t *s, const char *name, size_t *len) {
    if (!name) return 0;
    size_t n = strlen(name);
    if (n == 0 || n > SH_NLEN) return 0;
    size_t slot = sh_slot(s, name, n);
    if (s->h[slot] < 0) return 0;
    const shent_t *e = &s->e[s->h[slot]];
    *len = e->len;
    return e->p;
}
