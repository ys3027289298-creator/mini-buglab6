#include <stdio.h>
#include "trie2.h"
int main(void) {
    static trie_t t;
    trie_init(&t);
    trie_add(&t, "cat");
    trie_add(&t, "car");
    printf("trie2: has cat=%d has car=%d has dog=%d (dog must be 0)\n",
           trie_has(&t, "cat"), trie_has(&t, "car"), trie_has(&t, "dog"));
    return 0;
}
