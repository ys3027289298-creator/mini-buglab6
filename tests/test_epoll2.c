#include <stdio.h>
#include "epoll2.h"
int main(void) {
    ept_t t;
    ep_init(&t);
    for (int i = 0; i < 4; i++) ep_add(&t, i, 1u);
    printf("epoll2: added 4 count=%d\n", ep_count(&t));
    for (int i = 0; i < 4; i++) ep_del(&t, i);
    printf("epoll2: deleted all count=%d (expect 0)\n", ep_count(&t));
    return 0;
}
