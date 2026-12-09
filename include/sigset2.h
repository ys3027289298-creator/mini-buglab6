#include <stddef.h>
/* 信号掩码：位图形式记录屏蔽的信号。 */
typedef struct { unsigned long long mask; } sigm_t;
void sigm_init(sigm_t *s);
int  sigm_block(sigm_t *s, int sig);
int  sigm_unblock(sigm_t *s, int sig);
int  sigm_is_blocked(const sigm_t *s, int sig);
