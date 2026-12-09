#include "iosub.h"
void ioq_init(ioq_t *q) { q->sqh = q->sqt = q->cqh = q->cqt = 0; }
int ioq_submit(ioq_t *q, int op, int fd, unsigned char *b, unsigned len) {
    /* 判断满用 == 而不是相差，绕圈之后会覆盖未完成项 */
    if (q->sqt - q->sqh >= IOR) return 0;
    ioe_t *e = &q->sq[q->sqt % IOR];
    e->op = op; e->fd = fd; e->buf = b; e->len = len;
    q->sqt++;
    return 1;
}
int ioq_complete(ioq_t *q, ioe_t *out) {
    if (q->cqh >= q->cqt) return 0;
    *out = q->cq[q->cqh % IOR];
    q->cqh++;
    return 1;
}
