#ifndef HLL_H
#define HLL_H

#include <stddef.h>
#include <stdint.h>

/*
 * 基数估计（HyperLogLog）。
 *
 * 在服务端统计路径上，每个键先经混合哈希，再把桶内“首个 1 的位置”
 * （排名）记进对应寄存器的最大值；hll_estimate / hllx_estimate 用
 * 调和均值 + 小基数线性计数还原基数。寄存器整块序列化后写入数据库的
 * 估算表，重启或换实例时读回；前端按接口查到的每个键的基数就是该估计值，
 * 报表也从同一份寄存器导出。
 *
 * 两套接口：
 *  - 遗留固定 16 寄存器接口 hll_t / HL / hll_init|hll_add|hll_est，
 *    签名与基线完全一致，供既有调用方和 16 寄存器边界用例使用；
 *  - 通用精度接口 hllx_t，寄存器数 m = 2^p（p 运行期指定 4..18），
 *    万条/百万条精度指标走 p=14（m=16384）这一档。
 */

/* ---- 遗留：固定 16 个寄存器（基线 ABI） ---- */
#define HL 16

typedef struct {
    unsigned char reg[HL];
} hll_t;

void hll_init(hll_t *h);
void hll_add(hll_t *h, unsigned key);
unsigned hll_est(const hll_t *h);

/* ---- 通用精度 HyperLogLog ---- */

#define HLLX_P_MIN 4
#define HLLX_P_MAX 18
#define HLLX_VERSION 1u
#define HLLX_HDR_LEN 12u /* magic[4] + version[1] + p[1] + m[4] + reserved[2] */

typedef struct hllx {
    unsigned p;        /* 精度指数：寄存器数 m = 1u << p */
    unsigned m;        /* 寄存器数 */
    unsigned char *reg;/* m 个字节，每个寄存器存 1..64 的排名 */
    int owned;         /* reg 是否由 hllx_init 分配（hllx_free 只释放自己分配的） */
} hllx_t;

/* p 会被钳到 [HLLX_P_MIN, HLLX_P_MAX]；hllx_init 分配并清零寄存器。 */
void hllx_init(hllx_t *h, unsigned p);
/* 用调用方提供的缓冲区（至少 1u<<p 字节），不拥有内存。 */
void hllx_init_buf(hllx_t *h, unsigned p, unsigned char *buf);
void hllx_free(hllx_t *h);
void hllx_clear(hllx_t *h);

/* 加入一个 64 位键（内部做固定种子的 64 位混合，同键必进同桶同排名）。 */
void hllx_add_u64(hllx_t *h, uint64_t key);

/* 基数估计（非负、随寄存器只增不减）。 */
unsigned long long hllx_estimate(const hllx_t *h);

/* 合并同精度的另一个草图：逐寄存器取最大值（统计路径分片汇聚用）。 */
void hllx_merge(hllx_t *dst, const hllx_t *src);

/* 序列化为估算表行 blob：成功返回总长度（HLLX_HDR_LEN + m）；cap 不足或
 * 参数非法返回 0。反序列化要求 h 为零初始化或已 hllx_free，成功后 reg
 * 由本函数分配，调用方负责 hllx_free；失败返回 0 且 h 不被修改。 */
size_t hllx_serialize(const hllx_t *h, void *out, size_t cap);
size_t hllx_deserialize(hllx_t *h, const void *in, size_t len);

#endif /* HLL_H */
