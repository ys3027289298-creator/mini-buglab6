#!/usr/bin/env python3
"""iosub 服务端落地的端到端验收（仅标准库）。

覆盖：
  0. ctypes 绑定在 8..2048 代表容量上的前四条；
  1. 起真实 server.py（cap=8，临时 SQLite + KV 目录）：
     - 冻结消费后突发 20 条 -> 接受 8 / 拒绝 12（验收第 8 条）；
     - 被拒请求在 requests 表中为 rejected，接受的 8 条经 worker
       逐条完成，阶段事件 persisted->queued->executing->completed；
     - 满队列时单个 POST /api/requests 返回 HTTP 429；
     - 恢复后腾出的槽位可继续提交，读写路径经 C 队列传递负载并落文件；
     - 30 次写 + 1 次读全部完成，请求表总数/状态对账；
     - 前端页面由服务端返回且包含接口入口。

退出码 0 表示全部通过。
"""
from __future__ import annotations

import json
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))

from iosub_bridge import bridge_tier_sweep  # noqa: E402

FAILURES: list[str] = []


def check(cond: bool, msg: str) -> None:
    print(("  PASS " if cond else "  FAIL ") + msg, flush=True)
    if not cond:
        FAILURES.append(msg)


def free_port() -> int:
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def http(method: str, base: str, path: str, body: dict | None = None, retries: int = 5):
    data = None
    headers = {}
    if body is not None:
        data = json.dumps(body).encode("utf-8")
        headers["Content-Type"] = "application/json"
    req = urllib.request.Request(base + path, data=data, headers=headers, method=method)
    last_exc = None
    for attempt in range(retries):
        try:
            with urllib.request.urlopen(req, timeout=20) as resp:
                raw = resp.read().decode("utf-8")
                return resp.status, (json.loads(raw) if raw else {})
        except urllib.error.HTTPError as e:
            # 4xx/5xx 是服务端明确响应，不重试
            raw = e.read().decode("utf-8", "replace")
            try:
                return e.code, json.loads(raw)
            except json.JSONDecodeError:
                return e.code, {"raw": raw}
        except (urllib.error.URLError, TimeoutError, OSError) as e:
            # 共享机器高负载下偶发连接/调度超时，退避后重试
            last_exc = e
            time.sleep(0.5 * (attempt + 1))
    raise RuntimeError(f"HTTP {method} {path} 重试 {retries} 次仍失败: {last_exc}")


def wait_health(base: str, timeout: float = 20.0) -> None:
    deadline = time.time() + timeout
    last = None
    while time.time() < deadline:
        try:
            st, j = http("GET", base, "/api/health")
            if st == 200 and j.get("ok"):
                return
        except Exception as e:  # 服务还没起来
            last = e
        time.sleep(0.2)
    raise RuntimeError(f"server not healthy: {last}")


def wait_terminal(base: str, ids: list[str], timeout: float = 60.0) -> dict:
    deadline = time.time() + timeout
    pending = set(ids)
    final: dict[str, dict] = {}
    while time.time() < deadline and pending:
        st, j = http("GET", base, "/api/requests?limit=500")
        by_id = {r["id"]: r for r in j.get("requests", [])}
        for rid in list(pending):
            r = by_id.get(rid)
            if r and r["status"] in ("completed", "rejected", "failed"):
                pending.discard(rid)
                final[rid] = r
        if pending:
            time.sleep(0.2)
    return final


def wait_stats(base: str, expect: dict, timeout: float = 60.0) -> dict:
    """轮询 /api/stats 直到所有期望键值满足（高负载下给落库/调度留收敛时间）。"""
    deadline = time.time() + timeout
    stats = {}
    while time.time() < deadline:
        st, stats = http("GET", base, "/api/stats")
        rc = stats.get("requests", {})
        qc = stats.get("queue", {})
        ok = (rc.get("total") == expect.get("total")
              and rc.get("rejected") == expect.get("rejected")
              and rc.get("completed") == expect.get("completed")
              and qc.get("accepted") == expect.get("q_accepted")
              and qc.get("rejected") == expect.get("q_rejected")
              and qc.get("completed") == expect.get("q_completed")
              and stats.get("depth") == expect.get("depth"))
        if ok:
            return stats
        time.sleep(0.3)
    return stats


def main() -> int:
    print("== Stage 0: ctypes 桥接容量分档（C 队列真实实现） ==", flush=True)
    lib = ROOT / "build" / "libiosub.so"
    if not lib.exists():
        print("  building libiosub via make ...", flush=True)
        subprocess.run(["make", "-C", str(ROOT), "libiosub"], check=True)
    bridge_tier_sweep(lib)

    tmp = Path(tempfile.mkdtemp(prefix="iosub-e2e-"))
    log_path = tmp / "server.log"
    port = free_port()
    base = f"http://127.0.0.1:{port}"
    log_f = open(log_path, "wb")
    print(f"== Stage 1: 启动 server.py cap=8 port={port} tmp={tmp} ==", flush=True)
    proc = subprocess.Popen(
        [sys.executable, str(ROOT / "server" / "server.py"),
         "--host", "127.0.0.1", "--port", str(port), "--cap", "8",
         "--db", str(tmp / "requests.db"), "--store", str(tmp / "kv"),
         "--lib", str(lib)],
        cwd=str(ROOT), stdout=log_f, stderr=subprocess.STDOUT,
    )
    try:
        wait_health(base)
        check(True, "服务健康检查 /api/health")

        print("== Stage 2: 冻结消费 + 突发 20（验收第 8 条：8 成 12 拒） ==", flush=True)
        st, j = http("POST", base, "/api/admin/freeze")
        check(st == 200 and j.get("worker_paused") is True, "冻结 worker")
        st, burst = http("POST", base, "/api/burst", {"n": 20, "key_prefix": "burst"})
        check(st == 200, f"burst HTTP 200 (got {st})")
        check(burst.get("accepted") == 8, f"接受 8 条（实际 {burst.get('accepted')}）")
        check(burst.get("rejected") == 12, f"拒绝 12 条（实际 {burst.get('rejected')}）")
        acc_ids = [it["id"] for it in burst["items"] if it["accepted"]]
        rej_ids = [it["id"] for it in burst["items"] if not it["accepted"]]
        check([it["seq"] for it in burst["items"] if it["accepted"]] == [1, 2, 3, 4, 5, 6, 7, 8],
              "被接受的是前 8 个序号 seq=1..8（后 12 条未覆盖前 8 条）")

        st, stats = http("GET", base, "/api/stats")
        check(stats["cap"] == 8 and stats["depth"] == 8, f"队列深度=8（depth={stats.get('depth')}）")
        check(stats["queue"]["accepted"] == 8 and stats["queue"]["rejected"] == 12,
              "C 队列计数器 accepted=8 rejected=12")

        st, lst = http("GET", base, "/api/requests?limit=50")
        rows = lst["requests"]
        check(len(rows) == 20, f"请求表共 20 行（实际 {len(rows)}）")
        n_queued = sum(1 for r in rows if r["stage"] == "queued")
        n_rejected = sum(1 for r in rows if r["stage"] == "rejected")
        check(n_queued == 8 and n_rejected == 12, f"表内 queued=8 rejected=12（{n_queued}/{n_rejected}）")

        print("== Stage 3: 恢复消费，8 条逐条完成且阶段轨迹完整 ==", flush=True)
        st, _ = http("POST", base, "/api/admin/resume")
        check(st == 200, "恢复 worker")
        final = wait_terminal(base, acc_ids)
        check(len(final) == 8 and all(r["status"] == "completed" for r in final.values()),
              "突发接受的 8 条全部 completed（每条恰好完成一次）")
        st, stats = http("GET", base, "/api/stats")
        check(stats["queue"]["completed"] == 8, f"C 队列 completed=8（实际 {stats['queue']['completed']}）")

        rid0 = acc_ids[0]
        st, detail = http("GET", base, f"/api/requests/{rid0}")
        stages = [e["stage"] for e in detail.get("events", [])]
        check(stages[:4] == ["persisted", "queued", "executing", "completed"],
              f"阶段轨迹 persisted->queued->executing->completed（实际 {stages}）")
        check("burst/0" in detail["request"]["result"], f"完成结果含写入信息：{detail['request'].get('result')}")

        print("== Stage 4: 满队列单请求返回 HTTP 429（验收第 1 条的接口形态） ==", flush=True)
        http("POST", base, "/api/admin/freeze")
        codes = []
        single_ids = []
        for i in range(9):
            st, j = http("POST", base, "/api/requests",
                         {"op": "write", "key": f"single/{i}", "payload": f"s{i}"})
            codes.append(st)
            single_ids.append(j.get("id"))
        check(codes[:8] == [202] * 8, f"前 8 个单请求 202（{codes[:8]}）")
        check(codes[8] == 429, f"第 9 个请求 HTTP 429（实际 {codes[8]}）")
        # 第 9 个请求的行应在表里是 rejected
        ninth_id = single_ids[8]
        st, d9 = http("GET", base, f"/api/requests/{ninth_id}")
        check(d9["request"]["status"] == "rejected" and "full" in (d9["request"].get("error") or ""),
              "429 请求在请求表中落为 rejected 且原因是队列满")
        http("POST", base, "/api/admin/resume")
        final_s = wait_terminal(base, [i for i in single_ids if i and i != ninth_id])
        check(len(final_s) == 8 and all(r["status"] == "completed" for r in final_s.values()),
              "恢复后 8 个单请求全部完成（腾出的位置可再提交）")

        print("== Stage 5: 读写路径端到端 + 百万级之外的总数对账 ==", flush=True)
        # 读回 Stage 2 写入的 burst/0（负载经 C 队列 buf/len 传递并落文件）
        st, rd = http("POST", base, "/api/requests",
                      {"op": "read", "key": "burst/0", "payload": ""})
        check(st == 202 and rd.get("accepted"), f"读请求已入队（HTTP {st}）")
        rd_final = wait_terminal(base, [rd["id"]])
        rr = rd_final.get(rd["id"], {})
        check(rr.get("status") == "completed" and "burst-payload-0" in (rr.get("result") or ""),
              f"读路径取回写入负载：{rr.get('result')}")

        write_ids = []
        for i in range(30):
            st, w = http("POST", base, "/api/requests",
                         {"op": "write", "key": f"e2e/w/{i}", "payload": f"value-{i}-" * 4})
            check(st == 202, f"写请求 {i} 入队 202（got {st}）") if i < 3 else None
            write_ids.append(w["id"])
        wf = wait_terminal(base, write_ids)
        ok30 = sum(1 for r in wf.values() if r["status"] == "completed")
        check(ok30 == 30, f"30 次写全部完成（{ok30}/30）")

        # 高负载下 worker 的最后一次 DB 阶段提交可能略晚于队列 dequeue 计数，
        # 轮询 /api/stats 直到总账收敛，再做断言。
        expect = {"total": 60, "rejected": 13, "completed": 47,
                  "q_accepted": 47, "q_rejected": 13, "q_completed": 47, "depth": 0}
        stats = wait_stats(base, expect, timeout=90)
        rc = stats.get("requests", {})
        qc = stats.get("queue", {})
        # 行：burst20 + 单请求9 + 读1 + 写30 = 60
        check(rc.get("total") == 60, f"请求表总数 60（实际 {rc.get('total')}）")
        check(rc.get("rejected") == 13, f"rejected=13（burst12 + 429单条1，实际 {rc.get('rejected')}）")
        check(rc.get("completed") == 47, f"completed=47（8+8+1+30，实际 {rc.get('completed')}）")
        check(qc.get("accepted") == 47 and qc.get("rejected") == 13 and qc.get("completed") == 47,
              f"C 队列总账 accepted/rejected/completed = "
              f"{qc.get('accepted')}/{qc.get('rejected')}/{qc.get('completed')}")
        check(stats.get("depth") == 0, "最终队列深度归零")

        print("== Stage 6: 前端页面由服务端提供 ==", flush=True)
        html = None
        for attempt in range(5):
            try:
                with urllib.request.urlopen(base + "/", timeout=20) as resp:
                    html = resp.read().decode("utf-8")
                    code = resp.status
                break
            except (urllib.error.URLError, TimeoutError, OSError) as e:
                if attempt == 4:
                    check(False, f"前端页面获取失败：{e}")
                time.sleep(0.5 * (attempt + 1))
        if html is not None:
            check(code == 200 and "请求进度台" in html and "/api/requests" in html,
                  "GET / 返回前端进度台且引用 /api/requests")

    finally:
        print("== 关闭服务进程 ==", flush=True)
        proc.terminate()
        try:
            proc.wait(timeout=8)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5)
        log_f.close()
        print(f"server log: {log_path}", flush=True)

    print("=" * 60, flush=True)
    if FAILURES:
        print(f"E2E FAILED: {len(FAILURES)} 项失败", flush=True)
        for m in FAILURES:
            print("  - " + m, flush=True)
        return 1
    print("E2E PASSED: 服务端/数据库/前端与 C 队列八条验收全部贯通", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
