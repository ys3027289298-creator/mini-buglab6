#include "futex2.h"
void fw_init(fw_t *f) { f->waiters = 0; f->futex_word = 0; f->pending = 0; }
int fw_wait(fw_t *f) {
    /* 先判词再挂，判与挂之间没有原子性，能错过唤醒 */
    if (f->futex_word) return 1;
    f->waiters++;
    return 0;
}
void fw_wake(fw_t *f, int n) {
    /* 唤醒数量超过等待者时不修正 waiters，计数变负 */
    f->waiters -= n;
    f->futex_word = 1;
}
int fw_waiters(const fw_t *f) { return f->waiters; }
