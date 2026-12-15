"""svpub end to end through a veth pair in an unprivileged network namespace."""
import json
import os
import shutil
import subprocess

import pytest

from conftest import ROOT
from host.sim import render

BIN = os.path.join(ROOT, "build", "host")


def netns_ok():
    if not shutil.which("unshare") or not os.path.exists(os.path.join(BIN, "svpub")):
        return False
    r = subprocess.run(["unshare", "-rn", "true"], capture_output=True)
    return r.returncode == 0


@pytest.mark.skipif(not netns_ok(), reason="needs unshare -rn and a host build")
def test_svpub_publishes_every_sample_and_obeys_trip(tmp_path):
    sc = {"id": "p", "feeder": "ieee13", "seed": 9, "duration_s": 1.5,
          "events": [{"t": 0.5, "kind": "break", "span": "632670", "phase": 2}]}
    _, out = render.run(sc)
    mdw = tmp_path / "p.mdw"
    render.write_mdw(str(mdw), [out, out])
    log = tmp_path / "svpub.jsonl"
    stats = tmp_path / "stats.json"
    cap = tmp_path / "cap.txt"
    script = f"""
set -e
ip link add v0 type veth peer name v1; ip link set v0 up; ip link set v1 up
{BIN}/capture v1 2.2 0 > {cap} &
sleep 0.3
{BIN}/svpub v0 {mdw} --start-closed --log {log} --stats {stats} &
sleep 1.0
{BIN}/inject v1 trip 0x01 > /dev/null
wait
"""
    subprocess.run(["unshare", "-rn", "bash", "-c", script], check=True, timeout=30)
    summary = cap.read_text().strip().splitlines()[-1]
    assert "sv=12000" in summary and "rejected=0" in summary
    events = [json.loads(x) for x in log.read_text().splitlines()]
    kinds = [(e["ev"], e["feeder"]) for e in events]
    assert ("trip_rx", 1) in kinds and ("breaker_open", 1) in kinds
    assert ("trip_rx", 2) not in kinds
    rx = next(e for e in events if e["ev"] == "trip_rx")
    op = next(e for e in events if e["ev"] == "breaker_open")
    assert op["sample"] - rx["sample"] == 240        # 60 ms breaker opening time at 4 kHz
    st = json.loads(stats.read_text())
    assert st["ticks"] == 6000


@pytest.mark.skipif(not netns_ok(), reason="needs unshare -rn and a host build")
def test_svpub_smpcnt_runs_on_across_loops(tmp_path):
    """A looped wave keeps counting: smpCnt must not jump back to 0 at each lap."""
    import struct
    sc = {"id": "q", "feeder": "ieee13", "seed": 3, "duration_s": 1.1, "events": []}
    _, out = render.run(sc)
    mdw = tmp_path / "q.mdw"
    render.write_mdw(str(mdw), [out])
    pcap = tmp_path / "q.pcap"
    script = f"""
set -e
ip link add v0 type veth peer name v1; ip link set v0 up; ip link set v1 up
{BIN}/capture v1 3.0 0 {pcap} > /dev/null &
sleep 0.3
{BIN}/svpub v0 {mdw} --loop --duration 2.4 &
wait
"""
    subprocess.run(["unshare", "-rn", "bash", "-c", script], check=True, timeout=30)
    raw = pcap.read_bytes()
    off, counts = 24, []
    while off + 16 <= len(raw):
        incl = struct.unpack_from("<I", raw, off + 8)[0]
        frame = raw[off + 16: off + 16 + incl]
        off += 16 + incl
        i = frame.find(b"MIDAIR_F1")
        if i < 0:
            continue
        j = frame.find(b"\x82\x02", i + 9)
        counts.append(struct.unpack_from(">H", frame, j + 2)[0])
    assert len(counts) > 2 * 4400                      # more than two laps of the 1.1 s wave
    steps = [(b - a) % 4000 for a, b in zip(counts, counts[1:])]
    assert all(s == 1 for s in steps), sorted(set(steps))


@pytest.mark.skipif(not netns_ok(), reason="needs unshare -rn and a host build")
def test_svpub_vpres_counts_like_a_node(tmp_path):
    """Far-end VPRES carries a real GOOSE sequence (stNum from 1, sqNum +1 per message), so edged can count losses."""
    import re
    sc = {"id": "v", "feeder": "ieee13", "seed": 4, "duration_s": 1.0, "events": []}
    _, out = render.run(sc)
    mdw = tmp_path / "v.mdw"
    render.write_mdw(str(mdw), [out])
    cap = tmp_path / "cap.txt"
    script = f"""
set -e
ip link add v0 type veth peer name v1; ip link set v0 up; ip link set v1 up
{BIN}/capture v1 1.2 0 > {cap} &
sleep 0.3
{BIN}/svpub v0 {mdw} --duration 0.6 &
wait
"""
    subprocess.run(["unshare", "-rn", "bash", "-c", script], check=True, timeout=30)
    seq = {}
    for m in re.finditer(r"GOOSE appid=(0x[0-9a-f]+) .*?goID=VPRES stNum=(\d+) sqNum=(\d+)", cap.read_text()):
        seq.setdefault(m.group(1), []).append((int(m.group(2)), int(m.group(3))))
    assert seq, "no VPRES frames captured"
    for appid, s in seq.items():
        assert all(st >= 1 for st, _ in s), (appid, s)
        assert all(b == (st, sq + 1) for (st, sq), b in zip(s, s[1:])), (appid, s)
