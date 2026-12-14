"""crewd as a process: static files, path refusals, the 10 Hz WebSocket state,
waveforms on request, event downloads, close requests without lockoutd, and
misbehaving clients."""
import json
import os
import socket
import subprocess
import time

import pytest

from conftest import ROOT
from host.wsclient import WS

CREWD = os.path.join(ROOT, "build", "qnx", "crewd")
pytestmark = pytest.mark.skipif(not os.path.exists(CREWD), reason="needs the host build")


def free_port() -> int:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def raw(port: int, req: bytes) -> bytes:
    s = socket.create_connection(("127.0.0.1", port), timeout=5)
    s.sendall(req)
    out = b""
    while True:
        b = s.recv(65536)
        if not b:
            break
        out += b
    s.close()
    return out


def get(port: int, path: str, method: str = "GET") -> tuple[int, dict, bytes]:
    r = raw(port, f"{method} {path} HTTP/1.1\r\nHost: x\r\n\r\n".encode())
    head, _, body = r.partition(b"\r\n\r\n")
    lines = head.decode().split("\r\n")
    hdr = {k.strip().lower(): v.strip() for k, v in (ln.split(":", 1) for ln in lines[1:] if ":" in ln)}
    return int(lines[0].split()[1]), hdr, body


@pytest.fixture
def crewd(tmp_path):
    www = tmp_path / "www"
    (www / "assets").mkdir(parents=True)
    (www / "index.html").write_text("<!doctype html><title>MIDAIR</title>")
    (www / "assets" / "app.js").write_text("console.log(1)")
    ev = tmp_path / "events" / "F1" / "20261214T202154.340_break_farend"
    ev.mkdir(parents=True)
    (ev / "record.cfg").write_text("F1,MIDAIR,1999\n")
    (ev / "event.json").write_text('{"feeder":1}')
    (tmp_path / "events" / "F2" / "20261214T202201.789_event").mkdir(parents=True)
    labels = tmp_path / "labels.json"
    labels.write_text('{"advice_only":true,"feeders":[{"feeder":1,"labelled":false}]}\n')
    port = free_port()
    env = dict(os.environ, MIDAIR_SHM=f"midair-crewd-test-{port}")
    p = subprocess.Popen([CREWD, "--feeders", "2", "--www", str(www), "--port", str(port), "--events",
                          str(tmp_path / "events"), "--labels", str(labels), "--evidence", str(tmp_path)],
                         env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    for _ in range(100):
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
            break
        except OSError:
            time.sleep(0.05)
    yield port, tmp_path
    p.terminate()
    p.wait(5)


def test_static_files_and_refusals(crewd):
    port, _ = crewd
    code, hdr, body = get(port, "/")
    assert code == 200 and b"MIDAIR" in body and hdr["content-type"].startswith("text/html")
    assert "default-src 'self'" in hdr["content-security-policy"]
    code, hdr, body = get(port, "/assets/app.js")
    assert code == 200 and hdr["content-type"].startswith("text/javascript") and body == b"console.log(1)"
    code, _, body = get(port, "/fall-clock")               # a screen address: the app
    assert code == 200 and b"MIDAIR" in body
    assert get(port, "/missing.js")[0] == 404
    code, hdr, body = get(port, "/", "HEAD")
    assert code == 200 and body == b"" and int(hdr["content-length"]) > 0
    assert get(port, "/", "POST")[0] == 405
    for bad in ("/../etc/passwd", "/assets/../../x", "/.hidden", "/a%2e%2e/x"):
        assert get(port, bad)[0] == 403, bad
    assert get(port, "/ws")[0] == 426                       # no upgrade headers
    big = b"GET / HTTP/1.1\r\nX: " + b"a" * 9000 + b"\r\n\r\n"
    assert raw(port, big).startswith(b"HTTP/1.1 413")
    assert raw(port, b"NONSENSE\r\n\r\n").startswith(b"HTTP/1.1 400")


def test_events_list_and_comtrade_download(crewd):
    port, _ = crewd
    code, _, body = get(port, "/api/events")
    ev = json.loads(body)
    assert code == 200 and [e["dir"] for e in ev["events"]] == ["F2/20261214T202201.789_event",
                                                               "F1/20261214T202154.340_break_farend"]
    assert ev["events"][1]["cause"] == "break_farend" and ev["events"][1]["feeder"] == 1
    code, hdr, body = get(port, "/events/F1/20261214T202154.340_break_farend/record.cfg")
    assert code == 200 and body.startswith(b"F1,MIDAIR") and "attachment" in hdr["content-disposition"]
    assert get(port, "/events/F1/../../labels.json")[0] == 403
    assert get(port, "/evidence/labels.json")[0] == 200


def test_websocket_state_at_10hz_and_waves(crewd):
    port, _ = crewd
    ws = WS("127.0.0.1", port)
    hello = ws.recv_json("hello")
    assert hello["feeders"] == 2 and hello["tick_ms"] == 100
    assert ws.recv_json("events")["events"]
    t0 = time.time()
    states = []
    while time.time() - t0 < 2.0:
        states.append(ws.recv_json("state"))
    assert 15 <= len(states) <= 25                          # 10 Hz
    s = states[-1]
    assert [f["feeder"] for f in s["feeders"]] == [1, 2]
    assert s["feeders"][0]["relay"] is None and s["lockoutd"] is False   # nothing else is running
    assert s["labels"]["advice_only"] is True
    assert all(b["seq"] == a["seq"] + 1 for a, b in zip(states, states[1:]))
    ws.send_json({"type": "watch", "feeder": 1})            # no ring yet: no wave frames, no harm
    ws.recv_json("state")
    ws.close()


def test_close_request_without_lockoutd_is_refused_in_words(crewd):
    port, _ = crewd
    ws = WS("127.0.0.1", port)
    ws.send_json({"type": "close", "feeder": 1, "crew": 101, "pin": "1234"})
    r = ws.recv_json("close_result")
    assert r["result"] == "no_lockoutd" and "not reachable" in r["words"]
    ws.send_json({"type": "close", "feeder": 9, "crew": 101, "pin": "1234"})
    assert ws.recv_json("close_result")["result"] == "bad"
    ws.send_json({"type": "close", "feeder": 1, "crew": 101, "pin": "12ab"})
    r = ws.recv_json("close_result")
    assert r["result"] == "crewd" and "4 to 8 digits" in r["words"]
    for _ in range(3):                                      # rate limit per screen: 4 forwarded per 10 s
        ws.send_json({"type": "close", "feeder": 1, "crew": 101, "pin": "1234"})
        ws.recv_json("close_result")
    ws.send_json({"type": "close", "feeder": 1, "crew": 101, "pin": "1234"})
    r = ws.recv_json("close_result")
    assert r["result"] == "crewd" and "too many requests" in r["words"]
    ws.close()


def test_unmasked_frame_closes_the_connection(crewd):
    port, _ = crewd
    ws = WS("127.0.0.1", port)
    ws.recv_json("hello")
    ws.send_frame(1, b'{"type":"watch","feeder":1}', mask=False)
    with pytest.raises(ConnectionError):
        for _ in range(50):
            op, data = ws.recv()
            if op == 8:
                raise ConnectionError("closed by server")
    # the server is still serving others
    assert get(port, "/")[0] == 200


def test_sixteen_screens_and_one_more(crewd):
    port, _ = crewd
    socks = [WS("127.0.0.1", port) for _ in range(16)]
    for w in socks:
        w.recv_json("hello")
    s = socket.create_connection(("127.0.0.1", port), timeout=2)
    s.sendall(b"GET / HTTP/1.1\r\n\r\n")
    s.settimeout(1.0)
    try:
        got = s.recv(100)
    except socket.timeout:
        got = b""
    assert not got.startswith(b"HTTP/1.1 200")              # no free slot: not served while full
    s.close()
    socks[0].close()
    time.sleep(0.3)
    assert get(port, "/")[0] == 200
    for w in socks[1:]:
        w.close()
