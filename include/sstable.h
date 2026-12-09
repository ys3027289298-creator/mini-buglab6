#include <stddef.h>
#include <stdint.h>
/* 磁盘表：数据块 + 索引块 + 布隆块，读时按索引找。 */
typedef struct { uint32_t off; uint32_t len; int key; } sst_idx_t;
typedef struct { unsigned char *data; uint32_t dlen; sst_idx_t idx[16]; int n; } sst_t;
/* 按 key 查，返回数据偏移，找不到返回 -1 */
long sst_find(const sst_t *s, int key);
