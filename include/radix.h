#ifndef RADIX_H
#define RADIX_H

#include <stddef.h>
#include <stdint.h>

/*
 * 基数树：32 位无符号键按字节分组，所有四个字节都参与选路。
 *
 * 结构分两段（基数可以不同，这仍是一棵基数树）：
 *   1. 前两个字节（从最低字节起：b0=key&0xff 在根表选第一层，
 *      b1=(key>>8)&0xff 在第二层 256 项表里选叶桶）是两级 256 路
 *      直接路由，和“按字节分组、一级一层”的骨架一致；
 *   2. 后两个字节组成 16 位后缀 suf=key>>16，落在该 (b0,b1) 前缀
 *      对应的叶桶里。随机百万键时每个 16 位前缀平均只有约 15 个键，
 *      叶桶用容量翻倍的开放寻址表（负载 <= 0.7）解析后缀，避免为最后
 *      两个字节铺开 256x256 的稀疏大表（那要近 1GB）。
 *
 * 查询关键路径只有两次缓存友好的字节表命中加一次叶桶探测；
 * 同一个键重复插入保留第一次的值，不新增条目、不覆盖已有键。
 * 键里任何字节为 0x00 都只是普通下标/后缀，不会截断或撞键。
 */
#define RXN 4 /* 32 位键的字节数 */

/* 叶桶槽位：suffix 是高 16 位（key >> 16），used 为占用标记。 */
typedef struct rxslot {
    uint32_t suffix; /* 剩余两个字节组成的 16 位后缀 */
    int val;         /* 值 */
    uint32_t used;   /* 1 = 占用 */
} rxslot_t;

/* 叶桶：一个 (b0,b1) 前缀下所有键的末两字节映射。 */
typedef struct rxbucket {
    rxslot_t *s; /* 开放寻址槽数组，容量 cap 为 2 的幂；空桶 s=NULL */
    uint32_t cap;
    uint32_t n; /* 桶内条目数 */
} rxbucket_t;

/* 第二层字节表：b1 的 256 个取值 -> 叶桶池下标，-1 为空。 */
typedef struct rxt1 {
    int bk[256];
} rxt1_t;

typedef struct {
    int t0[256];        /* 根表：b0 -> 第二层表池下标，-1 为空 */
    rxt1_t *t1;         /* 第二层表池（realloc 增长，下标引用） */
    size_t t1_n, t1_cap;
    rxbucket_t *bk;     /* 叶桶池（realloc 增长，下标引用） */
    size_t bk_n, bk_cap;
    uint32_t key_n;     /* 不同键的条目数：新键 +1，重复插入不变 */
    uint32_t magic;     /* 初始化标记 */
} radix_t;

#define RX_MAGIC 0x52583432u /* "RX42" */

/* 初始化空树；对已初始化的 radix_t 再次调用会先释放旧存储再重置，
 * 所以同一个结构可以反复 rx_init 当清空复用。对未初始化的栈结构
 * （magic 不是 RX_MAGIC）只做从零初始化，不会 free 野指针。 */
void rx_init(radix_t *r);

/* 插入键值。新键返回 1；键已存在时保留第一次写入的值并返回 1；
 * 参数非法或内存不足返回 0。 */
int rx_put(radix_t *r, unsigned key, int val);

/* 按键查值：命中把值写入 *out 并返回 1；不存在或参数非法返回 0，
 * *out 不被修改。 */
int rx_get(const radix_t *r, unsigned key, int *out);

/* 释放全部内部存储。 */
void rx_free(radix_t *r);

/* 观测计数。 */
size_t rx_key_count(const radix_t *r);    /* 不同键条目数（= 新键插入次数） */
size_t rx_route_count(const radix_t *r); /* 已分配的第二层字节表数（根表恒在） */
size_t rx_bucket_count(const radix_t *r);/* 已分配的叶桶数 */
size_t rx_node_count(const radix_t *r);   /* 结构节点数 = 1 个根表 + 第二层表 + 叶桶 */

/* 结构审计：遍历 t0->t1->叶桶，校验所有下标合法、桶内 used 槽数与 n 一致、
 * 没有不可达的表/桶；把实际可达的键条目数写回 *reach_keys（可为 NULL）。
 * 结构完整返回 1，发现损坏返回 0。 */
int rx_audit(const radix_t *r, size_t *reach_keys);

#endif /* RADIX_H */
