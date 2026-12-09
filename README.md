# mini-buglab6

存储引擎与系统原语，缺陷在运行时暴露。

```
make run
```

## iosub 异步提交队列（本次修复）

`include/iosub.h` / `src/iosub.c` 是服务端读写路径使用的有界异步提交队列。
缺陷现场：容量只有 8，连续提交 20 次却报 20 次成功；前 8 次以内满了会拒，
超过 8 之后不再拒绝，后 12 条绕回落在前 8 个槽位头上把未完成项覆盖；
完成侧一条都取不出来，提交侧一直返回成功。

根因有两处：

1. 旧实现把提交环 `sq[]` 与完成环 `cq[]` 拆成两个互不相通的环：`ioq_submit`
   只写 `sq`，而推进 `sqh` 的动作不存在；`ioq_complete` 只读从未被写入的
   `cq` —— 所以完成永远为空，“提交的每一条都能被完成一次”不成立。
2. 满/绕回记账不可靠：满判定与环索引没有形成“先判满、再写入、单调计数”
   的硬边界，绕圈后写入会复用仍在队的槽位，造成覆盖与虚假成功。

修复后的语义（与验收八条一一对应）：

- `ioq_submit` / `ioq_complete` 操作**同一个有界 FIFO 环**，占用量为单调计数
  之差 `sqt - sqh`；**先判满 `used >= cap` 再写**，满了一律返回 `0`，
  任何绕回都不覆盖未完成项（验收 1、2、8：cap=8 提交 20 → 恰好 8 成 12 拒，
  且取出的是前 8 条）。
- `ioq_complete` 取走环头并推进 `sqh`，槽位立即释放，后续提交可复用
  （验收 3）；FIFO + 单调计数保证每条被接受的提交恰好完成一次、内容一致
  （验收 4）。
- 热路径无系统调用、无锁、无分配；2 的幂容量用位掩码索引。默认 `IOR=8`
  （可用 `-DIOR=N` 编译期覆盖，头文件有 `#ifndef` 保护）；新增
  `ioq_init_cap(q, cap)` 支持运行期任意容量，`ioq_destroy`/`ioq_new`/
  `ioq_free` 与 `ioq_depth/cap/is_full/is_empty` 为配套接口。
- 延迟闸门（验收 5）：`tests/bench_iosub.c` 以 `-O2` 测量，单次真实
  submit/complete 中位约 **20ns 以内**（含两次 clock 边界开销的保守采样；
  200 万次锁步批量约 **5ns/对**，即单次约 2.5ns），闸门
  submit ≤ 40ns、complete ≤ 35ns，超标退出码非零。
- 容量分档（验收 7）：`tests/test_iosub.c` 对 **cap=8..2048 共 2041 档
  逐档**执行 填满→满拒→FIFO 排空→再填满→再排空；另在 16 个代表档位
  （含 9/17/127/129/2047 等非 2 的幂）做 12 万次随机交错与 FIFO 台账核对。
- 百万对账（验收 6）：5 万轮 ×（20 提交 cap8 + 排空 8）= **100 万次提交**，
  每轮固定 8 成 12 拒，累计 accepted=400000 / rejected=600000 /
  completed=accepted；另有 100 万次严格一进一出序号全对账。

### 运行验收

```bash
# 1) ASan+UBSan 全量验收测试（2700 万项断言，0 失败；约 4 秒）
make build/asan/test_iosub && ./build/asan/test_iosub

# 2) -O2 延迟闸门
make bench-iosub

# 3) 编译期容量覆盖探针（8 / 16 / 2048）
gcc -O2 -Iinclude -DIOR=2048 tests/iosub_macro_probe.c src/iosub.c -o /tmp/p && /tmp/p

# 4) 一键全流程（以上 + 服务端 E2E）
bash scripts/verify_iosub.sh
```

`make run` 会构建并运行仓库全部 20 个组件的测试；`make MODE=tsan run`
可切换 ThreadSanitizer（WSL2 新内核上 TSan 若报
`unexpected memory mapping`，用
`setarch "$(uname -m)" -R ./build/tsan/test_iosub` 关闭 ASLR 即可）。

## 服务端读写路径落地（HTTP + SQLite 请求表 + 前端进度台）

`server/` 把修复后的 C 队列真正用在服务端读写路径上：

- `server/iosub_bridge.py`：ctypes 加载 `make libiosub` 产出的
  `build/libiosub.so`，所有队列调用经一把锁串行化（C 队列本身无锁），
  负载缓冲区在条目完成前保活。
- `server/server.py`：标准库 `ThreadingHTTPServer` + `sqlite3`。
  请求先落 `requests` 表（`id/seq/op/key/stage/status/result/...`）与
  `request_events` 阶段表，再调 C `ioq_submit`；队列满返回 **HTTP 429**
  并把请求记为 `rejected`。单一 worker 线程用 C `ioq_complete` 逐条取出，
  对 `server/data/kv/` 下的键做真实文件读/写，阶段推进
  `persisted → queued → executing → completed`（异常走 `failed`）。
- `server/web/index.html`：单文件前端，每秒轮询 `/api/stats` 与
  `/api/requests`，用五步进度条显示每个请求走到哪一步，点击卡片查看
  `request_events` 轨迹；提供提交表单、“突发 20 条（冻结消费）”复现按钮、
  冻结/恢复消费控制。

```bash
make libiosub          # 构建 C 队列共享库
make server            # 默认 127.0.0.1:18080，IOQ_CAP=64；可 PORT=... IOQ_CAP=8
# 浏览器打开 http://127.0.0.1:18080/
```

端到端验收 `server/e2e_check.py`（`make e2e-iosub`）会自动起一个
`cap=8` 的临时服务，断言：冻结后突发 20 条 = 接受 8 / 拒绝 12 且被接受的是
seq 1..8；恢复后 8 条全部完成且阶段轨迹完整；满队列单请求返回 429 并落
rejected；读写经 C 队列传递负载并落文件；60 个请求的表内状态与 C 队列总账
（47 accepted / 13 rejected / 47 completed / depth 0）完全相符；前端页面
正常返回。高负载机器上脚本自带连接重试与总账收敛等待。

## 目录

```
include/iosub.h          修复后的队列接口（兼容旧字段，新增运行期容量）
src/iosub.c              统一有界 FIFO 环实现
tests/test_iosub.c       八条验收的全量断言（ASan/UBSan 干净通过）
tests/bench_iosub.c      -O2 纳秒闸门基准（make bench-iosub）
tests/iosub_macro_probe.c  -DIOR=N 编译期容量探针
scripts/verify_iosub.sh  一键四阶段验收
server/                  Python 服务端（bridge / server / e2e_check / web）
```
