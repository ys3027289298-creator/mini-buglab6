#ifndef IOSUB_H
#define IOSUB_H

#include <stddef.h>

/*
 * 异步提交队列（修复版）。
 *
 * 语义：一个有界 FIFO 环。ioq_submit 把一条请求放入环尾，
 * 队列满时返回 0（失败），绝不覆盖尚未完成的条目；ioq_complete
 * 从环头取出最早提交的一条，环空时返回 0。complete 推进环头后
 * 腾出的槽位立即可被后续 submit 复用；每条被接受的提交恰好被
 * complete 取出一次（FIFO、不丢不重）。
 *
 * 容量有两种指定方式：
 *   1. 编译期：默认 IOR=8，可用 -DIOR=2048 覆盖（头文件做了 ifndef 保护，
 *      与命令行 -D 不冲突）；ioq_init 使用 IOR。
 *   2. 运行期：ioq_init_cap(q, cap)，cap 可取 1..(UINT_MAX) 任意档位，
 *      验收第 7 条的 8..2048 全档位扫描走这条路径。
 *
 * 热路径只用单调计数 + 取模/位掩码，无系统调用、无锁、无分配
 * （cap <= IOR 时存储就在结构体内嵌数组里，常驻 cache），
 * 满足 submit <= 40ns、complete <= 35ns 的闸门。
 */
#ifndef IOR
#define IOR 8
#endif

#define IOQ_OK 1
#define IOQ_FULL 0
#define IOQ_EMPTY 0
#define IOQ_EINVAL (-1)

typedef struct {
    int op;                 /* 操作类型：0=读，1=写（服务端读写路径使用） */
    int fd;                 /* 业务侧序号/请求序号，压测时即提交序号 */
    unsigned char *buf;     /* 负载指针（队列只拷贝结构体，生命周期由提交方保持） */
    unsigned len;           /* 负载长度 */
} ioe_t;

/*
 * 结构体前 6 个字段（sq/cq 双环数组与 sqh/sqt/cqh/cqt 计数器）
 * 与初版布局、命名完全一致，旧测试直接打印 q.sqh/q.sqt 仍可编译。
 * 修复后统一使用 sq 环 + sqh/sqt 一对单调计数器；cq/cqh/cqt
 * 保留仅为 ABI/源码兼容，不再参与数据流。
 */
typedef struct {
    ioe_t sq[IOR];
    ioe_t cq[IOR];
    unsigned sqh, sqt;
    unsigned cqh, cqt;

    /* ---- 修复新增：实际容量、2 的幂快路径掩码、统一环存储 ---- */
    unsigned cap;           /* 当前容量（ioq_init 时等于 IOR） */
    unsigned mask;          /* cap 为 2 的幂时为 cap-1，否则为 0（走取模） */
    ioe_t *ring;            /* 实际读写的环：默认指向 sq，扩容时指向 dyn */
    ioe_t *dyn;             /* ioq_init_cap(cap > IOR) 时 malloc 的存储 */
} ioq_t;

/* 初始化为容量 IOR（默认 8）的空队列。 */
void ioq_init(ioq_t *q);

/* 以运行期容量 cap 初始化。返回 0 成功；-1 参数非法或内存分配失败。
 * cap <= IOR 时使用内嵌 sq 存储；cap > IOR 时分配动态环。 */
int  ioq_init_cap(ioq_t *q, unsigned cap);

/* 释放动态存储并复位（对内嵌队列是安全的空操作收尾）。 */
void ioq_destroy(ioq_t *q);

/* 提交一条。成功返回 1；队列满返回 0（调用方必须按失败处理，
 * 例如向客户端返回 429/503 并把请求记为 rejected）。 */
int  ioq_submit(ioq_t *q, int op, int fd, unsigned char *b, unsigned len);

/* 取出最早的一条完成项到 *out。有条目返回 1；环空返回 0。 */
int  ioq_complete(ioq_t *q, ioe_t *out);

/* 观测辅助：当前在队条数 / 容量 / 满空判定。 */
unsigned ioq_depth(const ioq_t *q);
unsigned ioq_cap(const ioq_t *q);
int     ioq_is_full(const ioq_t *q);
int     ioq_is_empty(const ioq_t *q);

/* FFI/服务端便利接口：在 C 侧分配一个队列（供 Python ctypes 等使用），
 * 返回 NULL 表示 cap 非法或分配失败；用 ioq_free 释放。 */
ioq_t *ioq_new(unsigned cap);
void   ioq_free(ioq_t *q);

#endif /* IOSUB_H */
