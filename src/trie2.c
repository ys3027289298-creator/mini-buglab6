#include "trie2.h"
void trie_init(trie_t *t) {
    t->used = 0;
    for (int i = 0; i < TRN; i++) { t->n[i].word = 0; for (int j = 0; j < 26; j++) t->n[i].child[j] = -1; }
}
int trie_add(trie_t *t, const char *w) {
    int cur = 0;
    for (const char *p = w; *p; p++) {
        int c = *p - 'a';
        if (c < 0 || c > 25) return 0;
        /* 子节点没有分配，全指向根，导致所有词共享同一条路径 */
        if (t->n[cur].child[c] < 0) {
            if (t->used >= TRN) return 0;
            t->n[cur].child[c] = t->used++;
        }
        cur = 0;
    }
    t->n[cur].word = 1;
    return 1;
}
int trie_has(const trie_t *t, const char *w) {
    int cur = 0;
    for (const char *p = w; *p; p++) {
        int c = *p - 'a';
        if (c < 0 || c > 25) return 0;
        cur = t->n[cur].child[c];
        if (cur < 0) return 0;
    }
    return t->n[cur].word;
}
