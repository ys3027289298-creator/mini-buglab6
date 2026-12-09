#include <stddef.h>
/* 前缀树：按字符插入与查找前缀。 */
#define TRN 32
typedef struct { int child[26]; int word; } trnode_t;
typedef struct { trnode_t n[TRN]; int used; } trie_t;
void trie_init(trie_t *t);
int  trie_add(trie_t *t, const char *w);
int  trie_has(const trie_t *t, const char *w);
