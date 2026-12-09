#!/usr/bin/env bash
# iosub 异步提交队列 —— 八条验收一键验证。
#
# 阶段：
#   1. ASan+UBSan 构建并运行 tests/test_iosub.c（八条标准的完整断言，
#      含 20/8->12 拒、8..2048 每一档、100 万次对账、交错精确一次）；
#   2. -O2 构建并运行 tests/bench_iosub.c（submit<=40ns、complete<=35ns 闸门）；
#   3. 编译期 -DIOR=8/16/2048 覆盖探针（容量分档的编译期形态）；
#   4. 构建 libiosub.so 并运行 server/e2e_check.py（真实 HTTP+SQLite+前端
#      与 C 队列贯通，cap=8 复现 8 成 12 拒 + HTTP 429 + 读写对账）。
#
# 用法：bash scripts/verify_iosub.sh   （可 MODE=tsan 覆盖第一步的 sanitizer）
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
MODE="${MODE:-asan}"

echo "############################################################"
echo "# Stage 1/4: 验收测试（${MODE}，八条标准全量断言）"
echo "############################################################"
make "build/${MODE}/test_iosub"
"./build/${MODE}/test_iosub"

echo "############################################################"
echo "# Stage 2/4: -O2 延迟闸门 (submit<=40ns / complete<=35ns)"
echo "############################################################"
make bench-iosub

echo "############################################################"
echo "# Stage 3/4: 编译期容量覆盖 -DIOR=8 / 16 / 2048"
echo "############################################################"
for N in 8 16 2048; do
  PROBE="build/iosub_macro_probe_${N}"
  gcc -O2 -DNDEBUG -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -Iinclude \
      "-DIOR=${N}" tests/iosub_macro_probe.c src/iosub.c -o "${PROBE}"
  "./${PROBE}"
done

echo "############################################################"
echo "# Stage 4/4: 服务端 + SQLite 请求表 + 前端 E2E"
echo "############################################################"
make libiosub
python3 server/e2e_check.py

echo "############################################################"
echo "# ALL IOSUB VERIFICATION STAGES PASSED"
echo "############################################################"
