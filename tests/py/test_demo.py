"""The judge's demo, run against the host build: the break is dead before it lands."""
import json
import os
import shutil
import subprocess
import sys

import pytest

from conftest import ROOT


def netns_ok():
    if not shutil.which("unshare") or not os.path.exists(os.path.join(ROOT, "build", "qnx", "crewd")):
        return False
    return subprocess.run(["unshare", "-rn", "true"], capture_output=True).returncode == 0


@pytest.mark.skipif(not netns_ok(), reason="needs unshare -rn and a host build")
def test_demo_local(tmp_path):
    out = tmp_path / "demo.json"
    r = subprocess.run([sys.executable, "-m", "host.eval.demo", "--local", "--out", str(out)], cwd=ROOT,
                       capture_output=True, text=True, timeout=300)
    assert r.returncode == 0, r.stdout + r.stderr
    rows = {s["kind"]: s for s in json.loads(out.read_text())["slots"]}
    brk = rows["break"]
    assert brk["open_s"] is not None and brk["t_break_s"] < brk["trip_rx_s"] < brk["open_s"] < brk["t_land_s"]
    assert brk["dead_before_ground_s"] > 0 and brk["state_after"] == "locked" and brk["trips"] == 1
    assert rows["fault"]["open_s"] is not None and rows["fault"]["state_after"] == "tripped"
    assert rows["quiet"]["open_s"] is None and rows["quiet"]["state_after"] == "closed"
    assert "dead" in r.stdout and "before it lands" in r.stdout


def test_quiet_set_is_before_every_event(tmp_path):
    from host.eval import demo
    meta = demo.prepare(str(tmp_path))
    hdr = open(meta["quiet_mdw"], "rb").read(20)
    import struct
    _, _, nf, n, fs = struct.unpack("<4sIIII", hdr)
    assert nf == len(meta["slots"]) == 3 and fs == 4000
    assert all(n / fs < (s["t_break"] if s["t_break"] is not None else 1e9) for s in meta["slots"])


@pytest.mark.skipif(not netns_ok(), reason="needs unshare -rn and a host build")
def test_demo_stay_serves_the_control_room_on_the_host(tmp_path):
    """--stay keeps the relay running and carries its control room out of the namespace; SIGTERM stops it all."""
    import signal
    import socket
    import time
    import urllib.request
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    p = subprocess.Popen([sys.executable, "-m", "host.eval.demo", "--local", "--stay", "--port", str(port),
                          "--out", str(tmp_path / "demo.json")], cwd=ROOT, stdout=subprocess.PIPE, text=True)
    try:
        for line in p.stdout:
            if "Control room:" in line:
                break
        page = urllib.request.urlopen(f"http://127.0.0.1:{port}/", timeout=10).read().decode()
        assert "MIDAIR" in page
    finally:
        p.send_signal(signal.SIGTERM)
        p.wait(timeout=60)
    time.sleep(1)
    left = subprocess.run(["pgrep", "-f", f"host.eval.demo --inner --out {tmp_path}"], capture_output=True, text=True)
    assert left.stdout.strip() == ""
