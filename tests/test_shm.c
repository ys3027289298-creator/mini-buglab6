#include <stdio.h>
#include <string.h>
#include "shm.h"
int main(void) {
    static shmt_t s;
    static unsigned char buf[64];
    shm_init(&s);
    shm_create(&s, "abcd", buf, 64);
    size_t len = 0;
    printf("shm: find abcd=%p len=%zu\n", (void *)shm_find(&s, "abcd", &len), len);
    /* 名字十六字节，没有终止符 */
    char nm[17];
    memset(nm, 'x', 16); nm[16] = 0;
    shm_create(&s, nm, buf, 32);
    printf("shm: 16-char name found=%d (expect 1)\n", shm_find(&s, nm, &len) != 0);
    return 0;
}
