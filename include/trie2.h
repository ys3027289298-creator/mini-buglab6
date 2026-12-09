#include <stddef.h>
/* 前缀树：按字符插入、精确查找与前缀枚举。
 * 节点池在堆上按需扩容，根固定为节点 0，新节点从 1 开始分配；
 * child 下标 -1 表示无子节点，word 仅在词终节点为 1。 */
#define TRIE_ALPHA     26    /* 只接受小写字母 a-z */
#define TRIE_MAX_LEN   64    /* 词长上限 1..64 */
#define TRIE_MAX_WORDS 10000 /* 验收规模：一万个词 */
/* 最坏情况：每个词每个字符都产生一个新节点，再加一个根节点 */
#define TRIE_MAX_NODES (TRIE_MAX_WORDS * TRIE_MAX_LEN + 1)

typedef struct { int child[TRIE_ALPHA]; int word; } trnode_t;
typedef struct {
    trnode_t *n;
    int       used;   /* 已用节点数，节点 0 恒为根 */
    int       cap;    /* 节点池当前容量 */
} trie_t;

void trie_init(trie_t *t);
void trie_free(trie_t *t);
/* 插入一个词：空串、含非 a-z 字符、超长或节点池耗尽时返回 0；幂等，重复插入返回 1 */
int  trie_add(trie_t *t, const char *w);
/* 精确查找：只有完整插入过的词才返回 1，前缀或未插过的词返回 0 */
int  trie_has(const trie_t *t, const char *w);
/* 前缀匹配：把所有以 prefix 开头的已插入词写入 out（每项至少 TRIE_MAX_LEN+1 字节），
 * 最多写 cap 项；返回命中总数，返回值大于 cap 表示结果被截断；prefix 为空串时枚举全部 */
int  trie_prefix(const trie_t *t, const char *prefix, char out[][TRIE_MAX_LEN + 1], int cap);
