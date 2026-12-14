"""A minimal WebSocket client (RFC 6455) for tests and the pipeline run: it
talks to crewd the way the HMI does. Standard library only."""
from __future__ import annotations

import base64
import hashlib
import json
import os
import socket
import struct
import time

GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


class WS:
    def __init__(self, host: str, port: int, path: str = "/ws", timeout: float = 5.0):
        self.s = socket.create_connection((host, port), timeout=timeout)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET {path} HTTP/1.1\r\nHost: {host}:{port}\r\nUpgrade: websocket\r\n"
                        f"Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
        head = b""
        while b"\r\n\r\n" not in head:
            chunk = self.s.recv(1)
            if not chunk:
                raise ConnectionError("closed during handshake")
            head += chunk
        lines = head.decode().split("\r\n")
        if not lines[0].startswith("HTTP/1.1 101"):
            raise ConnectionError(lines[0])
        want = base64.b64encode(hashlib.sha1(key.encode() + GUID).digest()).decode()
        hdr = {k.strip().lower(): v.strip() for k, v in (ln.split(":", 1) for ln in lines[1:] if ":" in ln)}
        if hdr.get("sec-websocket-accept") != want:
            raise ConnectionError("bad Sec-WebSocket-Accept")
        self.buf = b""

    def _need(self, n: int) -> bytes:
        while len(self.buf) < n:
            chunk = self.s.recv(65536)
            if not chunk:
                raise ConnectionError("closed")
            self.buf += chunk
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def recv(self) -> tuple[int, bytes]:
        b0, b1 = self._need(2)
        n = b1 & 0x7F
        if n == 126:
            n = struct.unpack(">H", self._need(2))[0]
        elif n == 127:
            n = struct.unpack(">Q", self._need(8))[0]
        if b1 & 0x80:
            raise ConnectionError("server frame is masked")
        return b0 & 0x0F, self._need(n)

    def recv_json(self, want_type: str | None = None, timeout: float = 5.0) -> dict:
        end = time.time() + timeout
        while time.time() < end:
            op, data = self.recv()
            if op == 8:
                raise ConnectionError("server closed")
            if op != 1:
                continue
            m = json.loads(data)
            if want_type is None or m.get("type") == want_type:
                return m
        raise TimeoutError(want_type)

    def send_frame(self, op: int, payload: bytes, mask: bool = True):
        hdr = bytes([0x80 | op])
        n = len(payload)
        mbit = 0x80 if mask else 0
        if n < 126:
            hdr += bytes([mbit | n])
        elif n < 65536:
            hdr += bytes([mbit | 126]) + struct.pack(">H", n)
        else:
            hdr += bytes([mbit | 127]) + struct.pack(">Q", n)
        if mask:
            k = os.urandom(4)
            payload = bytes(b ^ k[i & 3] for i, b in enumerate(payload))
            hdr += k
        self.s.sendall(hdr + payload)

    def send_json(self, m: dict):
        self.send_frame(1, json.dumps(m).encode())

    def close(self):
        try:
            self.send_frame(8, struct.pack(">H", 1000))
        except OSError:
            pass
        self.s.close()
