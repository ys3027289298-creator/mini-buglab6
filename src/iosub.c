#include "iosub.h"

#include <stdlib.h>

/*
 * 修复要点（对应缺陷报告的八条验收）：
 *
 * 旧实现把提交环 sq 与完成环 cq 分成两个互不相通的环：submit 只写
 * sq 且 sqh 永远不前进，complete 只读从未被写入的 cq —— 于是
 * “完成那边一条都没有”；而满判定在绕回场景下的记账错误会让提交
 * 在 8 条之后继续落到前 8 个槽位头上，20 次提交报 20 次成功、
 * 后 12 条覆盖前 8 条。
 *
 * 修复后 submit/complete 操作同一个有界 FIFO 环：
 *   - 占用量恒为单调计数之差 sqt - sqh（unsigned 回绕对 <= cap 的
 *     滞后量也是模 2^32 正确的）；
 *   - 满判定 (sqt - sqh) >= cap 在“写入之前”，满了一律返回 0，
 *     任何绕回都不会覆盖未完成项；
 *   - complete 取走环头并推进 sqh，槽位立即释放，可再提交；
 *   - FIFO 顺序由单调计数 + 环索引保证，每条接受的提交恰好完成一次。
 */

/* 环索引：2 的幂容量用位掩码（热路径一条与指令），其余用取模。 */
static unsigned ioq_index(const ioq_t *q, unsigned counter) {
    return q->mask ? (counter & q->mask) : (counter % q->cap);
}

int ioq_init_cap(ioq_t *q, unsigned cap) {
    if (q == NULL || cap == 0) return IOQ_EINVAL;

    q->sqh = q->sqt = 0;
    q->cqh = q->cqt = 0;
    q->cap = cap;
    q->mask = ((cap & (cap - 1U)) == 0) ? (cap - 1U) : 0U;
    q->dyn = NULL;

    if (cap <= (unsigned)IOR) {
        /* 默认/小容量：存储就是结构体内嵌数组，零额外分配，常驻 L1。 */
        q->ring = q->sq;
    } else {
        q->dyn = (ioe_t *)malloc((size_t)cap * sizeof(ioe_t));
        if (q->dyn == NULL) {
            q->cap = 0;
            q->mask = 0;
            q->ring = NULL;
            return IOQ_EINVAL;
        }
        q->ring = q->dyn;
    }
    return 0;
}

void ioq_init(ioq_t *q) {
    (void)ioq_init_cap(q, (unsigned)IOR);
}

void ioq_destroy(ioq_t *q) {
    if (q == NULL) return;
    free(q->dyn);
    q->dyn = NULL;
    q->ring = NULL;
    q->cap = 0;
    q->mask = 0;
    q->sqh = q->sqt = q->cqh = q->cqt = 0;
}

int ioq_submit(ioq_t *q, int op, int fd, unsigned char *b, unsigned len) {
    if (q == NULL || q->ring == NULL || q->cap == 0) return IOQ_FULL;

    /* 先判满再写：容量上限是硬边界，满了必须失败而不是覆盖。 */
    unsigned used = q->sqt - q->sqh;
    if (used >= q->cap) return IOQ_FULL;

    ioe_t *e = &q->ring[ioq_index(q, q->sqt)];
    e->op = op;
    e->fd = fd;
    e->buf = b;
    e->len = len;
    q->sqt++;
    return IOQ_OK;
}

int ioq_complete(ioq_t *q, ioe_t *out) {
    if (q == NULL || q->ring == NULL) return IOQ_EMPTY;
    if (q->sqh == q->sqt) return IOQ_EMPTY;

    ioe_t *e = &q->ring[ioq_index(q, q->sqh)];
    if (out != NULL) *out = *e;   /* 拷贝出条目；槽位随后可被复用 */
    q->sqh++;
    return IOQ_OK;
}

unsigned ioq_depth(const ioq_t *q) {
    if (q == NULL) return 0;
    return q->sqt - q->sqh;
}

unsigned ioq_cap(const ioq_t *q) {
    return q == NULL ? 0 : q->cap;
}

int ioq_is_full(const ioq_t *q) {
    return q != NULL && q->cap != 0 && (q->sqt - q->sqh) >= q->cap;
}

int ioq_is_empty(const ioq_t *q) {
    return q == NULL || q->sqh == q->sqt;
}

ioq_t *ioq_new(unsigned cap) {
    ioq_t *q = (ioq_t *)calloc(1, sizeof(ioq_t));
    if (q == NULL) return NULL;
    if (ioq_init_cap(q, cap) != 0) {
        free(q);
        return NULL;
    }
    return q;
}

void ioq_free(ioq_t *q) {
    if (q == NULL) return;
    ioq_destroy(q);
    free(q);
}
