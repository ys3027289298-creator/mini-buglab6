#include <stddef.h>
/* 共享内存段：按名找段，返回可写指针。 */
#define SH      16384      /* 段表容量：一万个段之后仍有富余 */
#define SH_NLEN 64         /* 名字最长 64 字节，按长度存，不依赖结尾符 */
#define SH_HSZ  (SH * 2)   /* 哈希槽数，2 的幂，开放寻址 */
typedef struct {
    char name[SH_NLEN];
    size_t namelen;        /* 实际名字字节数，1..64 */
    unsigned char *p;
    size_t len;
    int used;
} shent_t;
typedef struct {
    shent_t e[SH];
    int h[SH_HSZ];         /* 段下标，-1 表示空槽；跨进程由 shm_init 重建 */
    size_t used;
} shmt_t;
void shm_init(shmt_t *s);
int  shm_create(shmt_t *s, const char *name, unsigned char *p, size_t len);
unsigned char *shm_find(const shmt_t *s, const char *name, size_t *len);
