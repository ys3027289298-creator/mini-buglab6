/*
 * 编译期容量覆盖探针（不匹配 tests/test_*.c，不会被 Makefile 的 all/run 收集）。
 *
 * 用法（本探针与 src/iosub.c 必须使用同一个 -DIOR=N，否则结构体
 * 中内嵌数组的长度在两个翻译单元间不一致）：
 *   gcc -O2 -Iinclude -DIOR=2048 tests/iosub_macro_probe.c src/iosub.c -o /tmp/p
 *   /tmp/p
 *
 * 验证头文件的 #ifndef IOR 保护允许命令行覆盖默认 8，且该档容量下
 * 填满 / 满拒 / FIFO 排空全部正确（验收第 7 条的编译期形态）。
 */
#include <stdio.h>
#include "iosub.h"

int main(void) {
    if (IOR < 1 || IOR > (1 << 20)) {
        printf("macro probe: IOR=%d 非法\n", IOR);
        return 2;
    }
    static ioq_t q;
    ioq_init(&q);
    if (ioq_cap(&q) != (unsigned)IOR) {
        printf("macro probe: cap=%u != IOR=%d\n", ioq_cap(&q), IOR);
        return 1;
    }
    int ok = 0;
    for (int i = 0; i < IOR; i++) {
        if (ioq_submit(&q, 1, i, NULL, 4) == IOQ_OK) ok++;
    }
    int extra = ioq_submit(&q, 1, 999999, NULL, 4);
    if (ok != IOR || extra != IOQ_FULL) {
        printf("macro probe: fill ok=%d/%d extra_rc=%d\n", ok, IOR, extra);
        return 1;
    }
    ioe_t e;
    int n = 0;
    while (ioq_complete(&q, &e) == IOQ_OK) {
        if (e.fd != n) {
            printf("macro probe: FIFO 顺序错 at %d got %d\n", n, e.fd);
            return 1;
        }
        n++;
    }
    if (n != IOR) {
        printf("macro probe: drained=%d != IOR=%d\n", n, IOR);
        return 1;
    }
    /* 腾出位置后可再提交 */
    if (ioq_submit(&q, 0, 77, NULL, 8) != IOQ_OK || ioq_complete(&q, &e) != IOQ_OK || e.fd != 77) {
        printf("macro probe: 复用槽位失败\n");
        return 1;
    }
    ioq_destroy(&q);
    printf("iosub macro probe: -DIOR=%d OK (fill %d / reject 1 / drain %d)\n",
           IOR, IOR, n);
    return 0;
}
