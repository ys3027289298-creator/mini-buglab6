#include <stdio.h>
#include "writebatch.h"
int main(void) {
    wb_t b;
    wb_init(&b);
    wb_add(&b, 1, 1, 1);
    wb_seal(&b);
    int after = wb_count(&b);
    int ok = wb_add(&b, 1, 2, 2);
    printf("writebatch: sealed count=%d add_after_seal=%d count=%d (expect add 0)\n",
           after, ok, wb_count(&b));
    return 0;
}
