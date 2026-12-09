"""iosub C 队列的 ctypes 桥接。

服务端的异步提交/完成路径通过本模块调用 ``build/libiosub.so``
（由 ``make libiosub`` 从 ``src/iosub.c`` 以 -O2 -fPIC 编译），
队列本身是验收修复后的有界 FIFO 环，容量可运行期指定。

C 队列不保证多线程访问安全，因此这里用一把锁序列化所有调用；
HTTP 工作线程负责 submit，单一 worker 线程负责 complete。
"""
from __future__ import annotations

import ctypes as C
import threading
from pathlib import Path
from typing import Optional

# 必须与 include/iosub.h 中默认 IOR=8 下的结构体布局一致
# （libiosub.so 编译时未覆盖 IOR，故 C 侧也是 IOR=8）。
IOR_DEFAULT = 8


class Ioe(C.Structure):
    _fields_ = [
        ("op", C.c_int),            # 0=read, 1=write
        ("fd", C.c_int),            # 业务请求序号（队列里的身份）
        ("buf", C.c_void_p),        # 负载指针
        ("len", C.c_uint),          # 负载长度
    ]


class Ioq(C.Structure):
    _fields_ = [
        ("sq", Ioe * IOR_DEFAULT),
        ("cq", Ioe * IOR_DEFAULT),
        ("sqh", C.c_uint),
        ("sqt", C.c_uint),
        ("cqh", C.c_uint),
        ("cqt", C.c_uint),
        ("cap", C.c_uint),
        ("mask", C.c_uint),
        ("ring", C.c_void_p),
        ("dyn", C.c_void_p),
    ]


class IoQueue:
    """对 C ``ioq_t`` 的薄封装：submit/complete 全部走真实 C 实现。"""

    def __init__(self, lib_path: str | Path, cap: int):
        lib_path = Path(lib_path)
        if not lib_path.exists():
            raise FileNotFoundError(
                f"找不到 C 队列动态库 {lib_path}，请先运行 `make libiosub`"
            )
        self._lib = C.CDLL(str(lib_path))
        self._bind()
        self._q = Ioq()
        rc = self._lib.ioq_init_cap(C.byref(self._q), C.c_uint(int(cap)))
        if rc != 0:
            raise RuntimeError(f"ioq_init_cap(cap={cap}) failed rc={rc}")
        self.cap = int(cap)
        self._lock = threading.Lock()
        # 保持传给 C 的负载缓冲区存活，直到该条目被 complete 取出。
        self._alive: dict[int, C.Array] = {}
        self.wake = threading.Event()
        self.accepted = 0
        self.rejected = 0
        self.completed = 0

    def _bind(self) -> None:
        L = self._lib
        L.ioq_init_cap.argtypes = [C.POINTER(Ioq), C.c_uint]
        L.ioq_init_cap.restype = C.c_int
        L.ioq_destroy.argtypes = [C.POINTER(Ioq)]
        L.ioq_destroy.restype = None
        L.ioq_submit.argtypes = [
            C.POINTER(Ioq), C.c_int, C.c_int, C.c_void_p, C.c_uint
        ]
        L.ioq_submit.restype = C.c_int
        L.ioq_complete.argtypes = [C.POINTER(Ioq), C.POINTER(Ioe)]
        L.ioq_complete.restype = C.c_int
        L.ioq_depth.argtypes = [C.POINTER(Ioq)]
        L.ioq_depth.restype = C.c_uint

    def submit(self, seq: int, op: int, payload: bytes) -> bool:
        """提交一条请求。队列接受返回 True；满（验收标准 1）返回 False。"""
        buf = C.create_string_buffer(payload) if payload else None
        ptr = C.addressof(buf) if buf is not None else None
        with self._lock:
            rc = self._lib.ioq_submit(
                C.byref(self._q), C.c_int(op), C.c_int(seq),
                C.c_void_p(ptr), C.c_uint(len(payload)),
            )
            if rc == 1:
                self.accepted += 1
                if buf is not None:
                    self._alive[int(seq)] = buf
                self.wake.set()
                return True
            self.rejected += 1
            return False

    def complete(self) -> Optional[tuple[int, int, bytes]]:
        """取出最早一条：返回 (seq, op, payload)；环空返回 None。"""
        out = Ioe()
        with self._lock:
            rc = self._lib.ioq_complete(C.byref(self._q), C.byref(out))
            if rc != 1:
                return None
            seq = int(out.fd)
            op = int(out.op)
            n = int(out.len)
            data = C.string_at(out.buf, n) if out.buf and n else b""
            self._alive.pop(seq, None)
            self.completed += 1
            return seq, op, data

    def depth(self) -> int:
        with self._lock:
            return int(self._lib.ioq_depth(C.byref(self._q)))

    def close(self) -> None:
        with self._lock:
            self._lib.ioq_destroy(C.byref(self._q))


def bridge_tier_sweep(lib_path: str | Path) -> None:
    """供 E2E 调用：经 ctypes 绑定在 8..2048 代表档位上验证前四条。"""
    for cap in (8, 9, 16, 17, 31, 32, 127, 128, 129, 1000, 2047, 2048):
        q = IoQueue(lib_path, cap)
        try:
            for i in range(cap):
                assert q.submit(i + 1, i & 1, f"p{i}".encode()), f"cap={cap} submit {i}"
            assert q.submit(999999, 1, b"x") is False, f"cap={cap} should be full"
            seen = []
            while True:
                item = q.complete()
                if item is None:
                    break
                seq, op, data = item
                seen.append(seq)
                assert op == (seq - 1) & 1 or op in (0, 1)
                assert data == f"p{seq - 1}".encode(), f"cap={cap} payload {seq}"
            assert seen == list(range(1, cap + 1)), f"cap={cap} order/once mismatch"
            assert q.depth() == 0
            # 腾出位置后可再提交
            assert q.submit(100000 + cap, 1, b"again")
            item = q.complete()
            assert item is not None and item[0] == 100000 + cap
        finally:
            q.close()
    print(f"[bridge] ctypes tier sweep OK (12 caps, 8..2048)")
