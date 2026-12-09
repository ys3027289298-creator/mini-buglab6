#include <stddef.h>
/* 等待队列：按地址挂等待者，唤醒时清空。 */
#define FW 8
typedef struct { int waiters; int futex_word; int pending; } fw_t;
void fw_init(fw_t *f);
int  fw_wait(fw_t *f);
void fw_wake(fw_t *f, int n);
int  fw_waiters(const fw_t *f);
