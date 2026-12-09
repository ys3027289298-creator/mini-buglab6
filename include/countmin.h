#include <stddef.h>
/* 频繁项估计：几行计数器取最小值。 */
#define CMROW 4
#define CMBKT 16
typedef struct { unsigned c[CMROW][CMBKT]; } cm_t;
void cm_init(cm_t *m);
void cm_add(cm_t *m, unsigned key, unsigned d);
unsigned cm_est(const cm_t *m, unsigned key);
