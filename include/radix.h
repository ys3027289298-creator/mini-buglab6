#include <stddef.h>
/* 基数树：按字节分组，一级一层。 */
#define RXN 4
typedef struct { int child[256]; int val; int has; } rxnode_t;
typedef struct { rxnode_t n[RXN]; int used; int root; } radix_t;
void rx_init(radix_t *r);
int  rx_put(radix_t *r, unsigned key, int val);
int  rx_get(const radix_t *r, unsigned key, int *out);
