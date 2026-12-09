#include <stddef.h>
/* 异步提交队列：提交条目、取完成条目。 */
#define IOR 8
typedef struct { int op; int fd; unsigned char *buf; unsigned len; } ioe_t;
typedef struct { ioe_t sq[IOR]; ioe_t cq[IOR]; unsigned sqh, sqt, cqh, cqt; } ioq_t;
void ioq_init(ioq_t *q);
int  ioq_submit(ioq_t *q, int op, int fd, unsigned char *b, unsigned len);
int  ioq_complete(ioq_t *q, ioe_t *out);
