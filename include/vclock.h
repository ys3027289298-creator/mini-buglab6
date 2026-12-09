#include <stddef.h>
/* 向量时钟：每节点一个计数，比较因果。 */
#define VN 4
typedef struct { unsigned c[VN]; } vc_t;
void vc_init(vc_t *v);
void vc_inc(vc_t *v, int node);
/* 返回 1 表示 a 先于 b；-1 表示 b 先于 a；0 表示并发或相等 */
int  vc_cmp(const vc_t *a, const vc_t *b);
