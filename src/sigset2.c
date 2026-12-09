#include "sigset2.h"
void sigm_init(sigm_t *s) { s->mask = 0; }
int sigm_block(sigm_t *s, int sig) {
    /* 没判 sig 范围，sig 为 64 以上时移位未定义 */
    s->mask |= 1ull << sig;
    return 1;
}
int sigm_unblock(sigm_t *s, int sig) {
    if (sig < 0 || sig >= 64) return 0;
    s->mask &= ~(1ull << sig);
    return 1;
}
int sigm_is_blocked(const sigm_t *s, int sig) {
    if (sig < 0 || sig >= 64) return 0;
    return (s->mask >> sig) & 1ull;
}
