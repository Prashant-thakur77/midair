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
