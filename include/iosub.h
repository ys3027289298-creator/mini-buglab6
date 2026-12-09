#ifndef IOSUB_H
#define IOSUB_H

#include <stddef.h>
/* 异步提交队列：提交条目、取完成条目。 */
#ifndef IOR
#define IOR 8
#endif

#define IOQ_OK      1
#define IOQ_FULL    0
#define IOQ_EMPTY   0
#define IOQ_EINVAL (-1)

typedef struct { int op; int fd; unsigned char *buf; unsigned len; } ioe_t;

/*
 * 有界 FIFO 环。sqh 是环头（下一条要完成的），sqt 是环尾（下一个写入位置），
 * 在队条数恒为 sqt - sqh（unsigned 回绕下依然正确）。
 *
 * 容量默认 IOR（8），可在编译期用 -DIOR=N 覆盖，也可运行期用
 * ioq_init_cap(q, cap) 指定（验收分档 8..4096 走这条路径）。
 *
 * 结构体前 6 个字段保持初版布局（sq/cq 与 sqh/sqt/cqh/cqt），旧代码
 * 读取这些字段仍可编译；cq/cqh/cqt 只为兼容保留，不参与数据流。
 * 追加字段：cap / mask / ring / dyn。
 */
typedef struct {
    ioe_t sq[IOR];
    ioe_t cq[IOR];
    unsigned sqh, sqt;
    unsigned cqh, cqt;

    unsigned cap;        /* 当前容量 */
    unsigned mask;       /* cap 为 2 的幂时为 cap-1，否则 0（走取模） */
    ioe_t *ring;         /* 实际环存储：默认指向 sq，cap>IOR 时指向 dyn */
    ioe_t *dyn;          /* ioq_init_cap 分配的动态环，否则 NULL */
} ioq_t;

/* 初始化为容量 IOR 的空队列。 */
void ioq_init(ioq_t *q);

/* 以运行期容量 cap 初始化：0 成功，-1 参数非法或分配失败。 */
int  ioq_init_cap(ioq_t *q, unsigned cap);

/* 释放动态存储并复位。 */
void ioq_destroy(ioq_t *q);

/* 提交一条：成功返回 1；队列满返回 0（绝不覆盖未完成条目）。 */
int  ioq_submit(ioq_t *q, int op, int fd, unsigned char *b, unsigned len);

/* 取出最早提交的一条到 *out：有条目返回 1；环空返回 0。 */
int  ioq_complete(ioq_t *q, ioe_t *out);

/* 观测辅助。 */
unsigned ioq_depth(const ioq_t *q);
unsigned ioq_cap(const ioq_t *q);
int      ioq_is_full(const ioq_t *q);
int      ioq_is_empty(const ioq_t *q);

/* 堆上创建/销毁（供 ctypes 等服务端桥接使用），失败返回 NULL。 */
ioq_t *ioq_new(unsigned cap);
void   ioq_free(ioq_t *q);

#endif /* IOSUB_H */
