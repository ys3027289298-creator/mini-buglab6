#!/usr/bin/env python3
"""mini-buglab6 iosub 异步提交队列的服务端落地。

把验收修复后的 C 有界队列用到服务端读写路径上：

  HTTP POST /api/requests
    -> 请求状态先落 SQLite requests 表（stage=persisted）
    -> 通过 ctypes 调用 C ioq_submit 进入异步提交队列
       队列满：返回 HTTP 429，请求行记为 rejected（验收标准 1）
    -> 后台单 worker 用 C ioq_complete 逐条取出（每条恰好一次）
    -> 对 key 做真实文件读/写，阶段推进 executing -> completed/failed
    -> 每次阶段变化写 request_events，前端经 GET /api/requests/<id>
       显示每个请求走到哪一步。

前端页面：GET /（server/web/index.html，轮询 /api/requests）。

仅用 Python 标准库 + 仓库自带的 C 队列动态库。
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sqlite3
import threading
import time
import uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse, parse_qs

from iosub_bridge import IoQueue

ROOT = Path(__file__).resolve().parent.parent
WEB_DIR = Path(__file__).resolve().parent / "web"

STAGE_RECEIVED = "received"
STAGE_PERSISTED = "persisted"   # 已落入 requests 表
STAGE_QUEUED = "queued"         # 已被 C 队列接受
STAGE_EXECUTING = "executing"   # worker 取出，正在读写
STAGE_COMPLETED = "completed"
STAGE_REJECTED = "rejected"     # 队列满，提交失败
STAGE_FAILED = "failed"

# 阶段单调序号：HTTP 提交线程的 queued 与 worker 的 executing/completed
# 并发推进，高负载下 queued 更新可能晚于 completed 到达；状态机必须
# 拒绝回退，否则已完成的请求会被迟到的 queued 覆盖。
STAGE_RANK = {
    STAGE_RECEIVED: 0,
    STAGE_PERSISTED: 1,
    STAGE_QUEUED: 2,
    STAGE_EXECUTING: 3,
    STAGE_COMPLETED: 4,
}
TERMINAL_STAGES = {STAGE_COMPLETED, STAGE_REJECTED, STAGE_FAILED}


class RequestStore:
    """SQLite 请求表 + 阶段事件表。"""

    def __init__(self, db_path: Path):
        db_path.parent.mkdir(parents=True, exist_ok=True)
        self._lock = threading.RLock()
        self._db = sqlite3.connect(str(db_path), check_same_thread=False)
        self._db.row_factory = sqlite3.Row
        self._db.execute("PRAGMA journal_mode=WAL;")
        self._db.execute("""
            CREATE TABLE IF NOT EXISTS requests (
                id           TEXT PRIMARY KEY,
                seq          INTEGER UNIQUE,
                op           TEXT NOT NULL CHECK (op IN ('read','write')),
                key          TEXT NOT NULL,
                payload_len  INTEGER NOT NULL DEFAULT 0,
                stage        TEXT NOT NULL,
                status       TEXT NOT NULL,
                result       TEXT,
                error        TEXT,
                created_at   TEXT NOT NULL DEFAULT (datetime('now','localtime')),
                updated_at   TEXT NOT NULL DEFAULT (datetime('now','localtime'))
            )""")
        self._db.execute("""
            CREATE TABLE IF NOT EXISTS request_events (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                request_id  TEXT NOT NULL,
                stage       TEXT NOT NULL,
                note        TEXT,
                at          TEXT NOT NULL DEFAULT (datetime('now','localtime'))
            )""")
        self._db.execute("CREATE INDEX IF NOT EXISTS idx_requests_seq ON requests(seq)")
        self._db.execute("CREATE INDEX IF NOT EXISTS idx_events_req ON request_events(request_id)")
        self._db.commit()

    def _event(self, cur, rid: str, stage: str, note: str | None) -> None:
        cur.execute(
            "INSERT INTO request_events(request_id, stage, note) VALUES (?,?,?)",
            (rid, stage, note),
        )

    def create(self, op: str, key: str, payload_len: int) -> dict:
        """分配序号并把请求行落库（第一步：状态持久化）。"""
        rid = uuid.uuid4().hex
        with self._lock:
            cur = self._db.cursor()
            row = cur.execute("SELECT COALESCE(MAX(seq),0)+1 AS s FROM requests").fetchone()
            seq = int(row["s"])
            cur.execute(
                "INSERT INTO requests(id,seq,op,key,payload_len,stage,status) "
                "VALUES (?,?,?,?,?,?,?)",
                (rid, seq, op, key, payload_len, STAGE_PERSISTED, STAGE_PERSISTED),
            )
            self._event(cur, rid, STAGE_PERSISTED, f"请求状态已写入 requests 表 seq={seq}")
            self._db.commit()
        return {"id": rid, "seq": seq}

    def mark(self, rid: str, stage: str, status: str | None = None,
             result: str | None = None, error: str | None = None,
             note: str | None = None) -> bool:
        """推进请求阶段。返回是否真正写入（被单调状态机拒绝时返回 False）。"""
        with self._lock:
            cur = self._db.cursor()
            row = cur.execute("SELECT stage FROM requests WHERE id=?", (rid,)).fetchone()
            if row is None:
                return False
            cur_stage = row["stage"]
            # 终态粘性：completed/rejected/failed 之后，迟到的早期阶段
            # 更新（典型：提交线程的 queued 晚于 worker 的 completed）一律丢弃。
            if cur_stage in TERMINAL_STAGES and stage not in TERMINAL_STAGES:
                return False
            # 非终态阶段只允许单调向前，拒绝任何回退。
            if (stage in STAGE_RANK and cur_stage in STAGE_RANK
                    and STAGE_RANK[stage] < STAGE_RANK[cur_stage]):
                return False
            cur.execute(
                "UPDATE requests SET stage=?, status=COALESCE(?,status), "
                "result=COALESCE(?,result), error=COALESCE(?,error), "
                "updated_at=datetime('now','localtime') WHERE id=?",
                (stage, status, result, error, rid),
            )
            self._event(cur, rid, stage, note)
            self._db.commit()
            return True

    def get(self, rid: str) -> dict | None:
        with self._lock:
            row = self._db.execute("SELECT * FROM requests WHERE id=?", (rid,)).fetchone()
            return dict(row) if row else None

    def get_by_seq(self, seq: int) -> dict | None:
        with self._lock:
            row = self._db.execute("SELECT * FROM requests WHERE seq=?", (seq,)).fetchone()
            return dict(row) if row else None

    def events(self, rid: str) -> list[dict]:
        with self._lock:
            rows = self._db.execute(
                "SELECT stage, note, at FROM request_events WHERE request_id=? ORDER BY id",
                (rid,),
            ).fetchall()
            return [dict(r) for r in rows]

    def list(self, limit: int = 100, status: str | None = None) -> list[dict]:
        limit = max(1, min(int(limit), 500))
        with self._lock:
            if status:
                rows = self._db.execute(
                    "SELECT * FROM requests WHERE status=? ORDER BY seq DESC LIMIT ?",
                    (status, limit),
                ).fetchall()
            else:
                rows = self._db.execute(
                    "SELECT * FROM requests ORDER BY seq DESC LIMIT ?", (limit,)
                ).fetchall()
            return [dict(r) for r in rows]

    def counts(self) -> dict:
        with self._lock:
            rows = self._db.execute(
                "SELECT status, COUNT(*) AS n FROM requests GROUP BY status"
            ).fetchall()
        out = {r["status"]: int(r["n"]) for r in rows}
        out["total"] = sum(out.values())
        return out

    def close(self) -> None:
        with self._lock:
            self._db.close()


class KvStore:
    """极简文件 KV：读/写路径上的真实存储，键做路径穿越防护。"""

    _SAFE = re.compile(r"^[A-Za-z0-9_./\-]+$")

    def __init__(self, root: Path):
        self.root = root.resolve()
        self.root.mkdir(parents=True, exist_ok=True)

    def _path(self, key: str) -> Path:
        if not key or not self._SAFE.match(key) or ".." in key.split("/"):
            raise ValueError(f"非法 key: {key!r}")
        p = (self.root / key).resolve()
        if not str(p).startswith(str(self.root) + os.sep) and p != self.root:
            raise ValueError(f"key 越界: {key!r}")
        return p

    def write(self, key: str, data: bytes) -> int:
        p = self._path(key)
        p.parent.mkdir(parents=True, exist_ok=True)
        tmp = p.with_name(p.name + f".tmp-{os.getpid()}-{threading.get_ident()}")
        try:
            tmp.write_bytes(data)
            os.replace(tmp, p)
        finally:
            try:
                tmp.unlink()
            except FileNotFoundError:
                pass
        return len(data)

    def read(self, key: str) -> bytes | None:
        p = self._path(key)
        if not p.is_file():
            return None
        return p.read_bytes()


class Worker(threading.Thread):
    """单消费者：不断从 C 队列 complete，执行读/写并推进 DB 阶段。"""

    def __init__(self, store: RequestStore, kv: KvStore, queue: IoQueue):
        super().__init__(daemon=True, name="iosub-worker")
        self.store = store
        self.kv = kv
        self.q = queue
        self.resume = threading.Event()
        self.resume.set()  # set = 正常消费；clear = 压测冻结
        self.stop_flag = threading.Event()

    def freeze(self) -> None:
        self.resume.clear()

    def unfreeze(self) -> None:
        self.resume.set()
        self.q.wake.set()

    def shutdown(self) -> None:
        self.stop_flag.set()
        self.resume.set()
        self.q.wake.set()

    def run(self) -> None:
        while not self.stop_flag.is_set():
            # 冻结时把 worker 停在循环顶部，绝不调用 complete，
            # 这样冻结期间的提交只会累积在 C 队列里，可确定性复现满拒。
            if not self.resume.is_set():
                while not self.resume.is_set() and not self.stop_flag.is_set():
                    self.resume.wait(timeout=0.1)
                if self.stop_flag.is_set():
                    break
            item = self.q.complete()
            if item is None:
                self.q.wake.wait(timeout=0.05)
                self.q.wake.clear()
                continue
            seq, op, data = item
            row = self.store.get_by_seq(seq)
            if row is None:
                print(f"[worker] 警告：队列条目 seq={seq} 在请求表中不存在", flush=True)
                continue
            rid = row["id"]
            op_name = "write" if op == 1 else "read"
            self.store.mark(
                rid, STAGE_EXECUTING, status=STAGE_EXECUTING,
                note=f"ioq_complete 取出 seq={seq}，执行 {op_name} key={row['key']} ({len(data)}B)",
            )
            try:
                if op == 1:
                    n = self.kv.write(row["key"], data)
                    self.store.mark(
                        rid, STAGE_COMPLETED, status=STAGE_COMPLETED,
                        result=f"write ok: {n} bytes -> {row['key']}",
                        note=f"写入存储 {row['key']} 完成",
                    )
                else:
                    got = self.kv.read(row["key"])
                    if got is None:
                        self.store.mark(
                            rid, STAGE_FAILED, status=STAGE_FAILED,
                            error=f"key not found: {row['key']}",
                            note="读路径：键不存在",
                        )
                    else:
                        preview = got[:120].decode("utf-8", "replace").replace("\n", " ")
                        self.store.mark(
                            rid, STAGE_COMPLETED, status=STAGE_COMPLETED,
                            result=f"read ok: {len(got)} bytes: {preview}",
                            note=f"读取存储 {row['key']} 完成",
                        )
            except Exception as exc:  # 读写失败也要让请求走到终态
                self.store.mark(
                    rid, STAGE_FAILED, status=STAGE_FAILED,
                    error=f"{type(exc).__name__}: {exc}", note="执行异常",
                )


class App:
    def __init__(self, args):
        self.store = RequestStore(Path(args.db))
        self.kv = KvStore(Path(args.store))
        self.queue = IoQueue(args.lib, args.cap)
        self.worker = Worker(self.store, self.kv, self.queue)
        self.cap = int(args.cap)

    def start(self) -> None:
        self.worker.start()

    def close(self) -> None:
        self.worker.shutdown()
        self.worker.join(timeout=2)
        self.queue.close()
        self.store.close()


def make_handler(app: App):
    class Handler(BaseHTTPRequestHandler):
        server_version = "iosub-feedback/1.0"

        def log_message(self, fmt, *args):
            print(f"[http] {self.address_string()} {fmt % args}", flush=True)

        # ---- 响应工具 ----
        def _json(self, obj, code=200):
            body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def _html(self, path: Path):
            try:
                body = path.read_bytes()
            except FileNotFoundError:
                self._json({"error": "frontend missing"}, 404)
                return
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def _body_json(self) -> dict:
            length = int(self.headers.get("Content-Length") or 0)
            if length <= 0:
                return {}
            raw = self.rfile.read(length)
            return json.loads(raw.decode("utf-8"))

        # ---- 路由 ----
        def do_GET(self):
            parsed = urlparse(self.path)
            path = parsed.path
            qs = parse_qs(parsed.query)
            try:
                if path in ("/", "/index.html"):
                    self._html(WEB_DIR / "index.html")
                elif path == "/api/health":
                    self._json({"ok": True, "cap": app.cap,
                                "depth": app.queue.depth(),
                                "worker_paused": not app.worker.resume.is_set()})
                elif path == "/api/stats":
                    self._json({
                        "cap": app.cap,
                        "depth": app.queue.depth(),
                        "queue": {
                            "accepted": app.queue.accepted,
                            "rejected": app.queue.rejected,
                            "completed": app.queue.completed,
                        },
                        "requests": app.store.counts(),
                        "worker_paused": not app.worker.resume.is_set(),
                    })
                elif path == "/api/requests":
                    limit = int(qs.get("limit", ["100"])[0])
                    status = qs.get("status", [None])[0]
                    self._json({"requests": app.store.list(limit, status)})
                elif path.startswith("/api/requests/"):
                    rid = path.rsplit("/", 1)[-1]
                    row = app.store.get(rid)
                    if row is None:
                        self._json({"error": "request not found", "id": rid}, 404)
                    else:
                        self._json({"request": row, "events": app.store.events(rid)})
                else:
                    self._json({"error": "not found", "path": path}, 404)
            except Exception as exc:
                self._json({"error": f"{type(exc).__name__}: {exc}"}, 500)

        def do_POST(self):
            parsed = urlparse(self.path)
            path = parsed.path
            try:
                if path == "/api/requests":
                    self._create_one()
                elif path == "/api/burst":
                    self._burst()
                elif path == "/api/admin/freeze":
                    app.worker.freeze()
                    self._json({"ok": True, "worker_paused": True})
                elif path == "/api/admin/resume":
                    app.worker.unfreeze()
                    self._json({"ok": True, "worker_paused": False})
                else:
                    self._json({"error": "not found", "path": path}, 404)
            except json.JSONDecodeError as exc:
                self._json({"error": f"invalid JSON: {exc}"}, 400)
            except Exception as exc:
                self._json({"error": f"{type(exc).__name__}: {exc}"}, 500)

        def _create_one(self):
            body = self._body_json()
            op = str(body.get("op", "write")).lower()
            if op not in ("read", "write"):
                self._json({"error": "op must be 'read' or 'write'"}, 400)
                return
            key = str(body.get("key") or f"auto/{uuid.uuid4().hex[:12]}")
            payload = str(body.get("payload", "")).encode("utf-8")
            rec = app.store.create(op, key, len(payload))
            ok = app.queue.submit(rec["seq"], 1 if op == "write" else 0, payload)
            if not ok:
                app.store.mark(
                    rec["id"], STAGE_REJECTED, status=STAGE_REJECTED,
                    error=f"ioq full: cap={app.cap}, submit returned failure",
                    note="队列满，提交被拒绝（验收标准 1）",
                )
                self._json({
                    "accepted": False, "id": rec["id"], "seq": rec["seq"],
                    "op": op, "key": key, "cap": app.cap,
                    "reason": "queue full",
                }, 429)
                return
            app.store.mark(
                rec["id"], STAGE_QUEUED, status=STAGE_QUEUED,
                note=f"ioq_submit 成功 seq={rec['seq']}（容量 {app.cap}）",
            )
            self._json({"accepted": True, "id": rec["id"], "seq": rec["seq"],
                        "op": op, "key": key}, 202)

        def _burst(self):
            body = self._body_json()
            n = int(body.get("n", 20))
            n = max(1, min(n, 10000))
            op = str(body.get("op", "write")).lower()
            if op not in ("read", "write"):
                self._json({"error": "op must be 'read' or 'write'"}, 400)
                return
            op_code = 1 if op == "write" else 0
            prefix = re.sub(r"[^A-Za-z0-9_./\-]", "_", str(body.get("key_prefix", "burst")))
            payload_tpl = str(body.get("payload", "burst-payload-{i}"))
            items = []
            accepted = rejected = 0
            for i in range(n):
                key = f"{prefix}/{i}"
                payload = payload_tpl.format(i=i).encode("utf-8")
                rec = app.store.create(op, key, len(payload))
                ok = app.queue.submit(rec["seq"], op_code, payload)
                if ok:
                    accepted += 1
                    app.store.mark(rec["id"], STAGE_QUEUED, status=STAGE_QUEUED,
                                   note=f"burst #{i}: ioq_submit 成功 seq={rec['seq']}")
                    items.append({"id": rec["id"], "seq": rec["seq"], "i": i, "accepted": True})
                else:
                    rejected += 1
                    app.store.mark(rec["id"], STAGE_REJECTED, status=STAGE_REJECTED,
                                   error=f"ioq full: cap={app.cap}",
                                   note=f"burst #{i}: 队列满被拒")
                    items.append({"id": rec["id"], "seq": rec["seq"], "i": i, "accepted": False})
            self._json({"n": n, "accepted": accepted, "rejected": rejected,
                        "cap": app.cap, "worker_paused": not app.worker.resume.is_set(),
                        "items": items}, 200)

    return Handler


def main():
    ap = argparse.ArgumentParser(description="iosub 异步队列服务端（HTTP+SQLite+前端）")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=18080)
    ap.add_argument("--cap", type=int, default=int(os.environ.get("IOQ_CAP", "64")))
    ap.add_argument("--db", default=str(ROOT / "server" / "data" / "requests.db"))
    ap.add_argument("--store", default=str(ROOT / "server" / "data" / "kv"))
    ap.add_argument("--lib", default=str(ROOT / "build" / "libiosub.so"))
    args = ap.parse_args()

    app = App(args)
    app.start()
    handler = make_handler(app)

    class Server(ThreadingHTTPServer):
        request_queue_size = 256  # 压测突发时避免 accept 队列打满
        daemon_threads = True

    httpd = Server((args.host, args.port), handler)
    print(f"[server] iosub queue cap={args.cap} lib={args.lib}", flush=True)
    print(f"[server] sqlite requests table: {args.db}", flush=True)
    print(f"[server] kv store: {args.store}", flush=True)
    print(f"[server] frontend: http://{args.host}:{args.port}/", flush=True)

    import signal

    def shutdown(signum, frame):
        print(f"[server] signal {signum}, shutting down...", flush=True)
        threading.Thread(target=httpd.shutdown, daemon=True).start()

    signal.signal(signal.SIGINT, shutdown)
    signal.signal(signal.SIGTERM, shutdown)
    try:
        httpd.serve_forever(poll_interval=0.2)
    finally:
        httpd.server_close()
        app.close()


if __name__ == "__main__":
    main()
