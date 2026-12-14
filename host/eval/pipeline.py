"""A falling wire through the whole relay, end to end on the host.

For each chosen dev break scenario, inside an unprivileged network namespace:
svpub plays the feeder (SV, the far-end nodes' VPRES, the breaker IED) on one
end of a veth pair; samplerd, edged, feederd, lockoutd and linecheck run on
the other end. The feeder is first closed the way a crew would close it (two
crew confirmations and a line check that probes the far-end nodes), on a
looped quiet stretch of the same feeder taken from before the break. Then the
scenario plays and the run checks that:

  - edged sees the far-end nodes (VPRES fresh) while the feeder is healthy,
  - feederd trips with the same cause the replay tool gives for that wave,
  - the GOOSE TRIP reaches the breaker IED and it opens, and how many
    milliseconds of the wave's own clock the trip arrived after the break
    (the replay tool's figure is written beside it),
  - lockoutd ends LOCKED (a break locks), and a crew close is then refused
    by the line check because the broken phase does not reach the far end.

Writes evidence/pipeline/host_break.json.
Usage: python -m host.eval.pipeline [--n 4] [--out evidence/pipeline]
Platform: host (Linux development machine), functional only: the host is not
a real-time system and its milliseconds are not a timing claim.
"""
from __future__ import annotations

import argparse
import json
import os
import signal
import subprocess
import sys
import tempfile

from host.eval import runner, settings
from host.eval.lockrun import BIN_HOST, BIN_QNX, CREW, ROOT, Run
from host.sim import render, synth

PERIOD = 200            # samples: 3 cycles at 60 Hz and 4 kHz, so a looped stretch has no seam


def pick(n: int) -> list[str]:
    """The first n dev break scenarios, one per span where possible."""
    rows = [json.loads(ln) for ln in open(os.path.join(ROOT, "evidence", "dev", "rows.jsonl"))]
    full = {r["id"]: r for r in rows if r["mode"] == "full" and r["kind"] == "break" and r["trip"]}
    paths = {os.path.basename(p)[:-5]: p for p in runner.split_paths("dev")}
    out, spans = [], set()
    for sid in sorted(full):
        if full[sid]["span"] not in spans and sid in paths:
            out.append(paths[sid])
            spans.add(full[sid]["span"])
        if len(out) == n:
            break
    return out


def quiet_part(wave: dict, t_break: float) -> dict:
    """The stretch before the break, cut to whole periods, with the recorded VPRES of that stretch."""
    n = int((t_break - 0.1) * synth.FS) // PERIOD * PERIOD
    return {"samples": wave["samples"][:n], "vpres": [v for v in wave["vpres"] if v[0] * synth.FS < n],
            "farend_phases": wave["farend_phases"], "truth": {}}


def replay_row(sid: str) -> dict:
    for ln in open(os.path.join(ROOT, "evidence", "dev", "rows.jsonl")):
        r = json.loads(ln)
        if r["id"] == sid and r["mode"] == "full":
            return r
    return {}


def case(R: Run, path: str, idx: int) -> dict:
    sc, wave = runner.load_wave(path)
    sid = os.path.basename(path)[:-5]
    rr = replay_row(sid)
    tb = wave["truth"]["t_break"]
    tmp = R.tmp
    mdw = os.path.join(tmp, f"{sid}.mdw")
    qmdw = os.path.join(tmp, f"{sid}-quiet.mdw")
    render.write_mdw(mdw, [wave])
    render.write_mdw(qmdw, [quiet_part(wave, tb)])
    conf = os.path.join(tmp, f"{sid}.conf")
    with open(conf, "w") as fh:
        fh.write(settings.to_conf(settings.settings_for(sc["feeder"], "full"), f"pipeline {sid}"))
    econf = os.path.join(tmp, f"{sid}-edged.conf")
    with open(econf, "w") as fh:
        for i, (ph, vt) in enumerate(zip(wave["farend_phases"], wave["farend_vthr"])):
            fh.write(f"F1 node {i} phases {ph} vthr {vt:.3f}\n")
    if os.path.exists(R.lock):
        os.remove(R.lock)
    n0 = len(R.checks)
    lk_log = f"lockoutd{R.n_lockoutd + 1}.log"
    R.lockoutd()
    R.start("samplerd", [f"{BIN_QNX}/samplerd", "--if", "v1", "--feeders", "1"], f"samplerd{idx}.log")
    R.start("edged", [f"{BIN_QNX}/edged", "--conf", econf, "--stats", os.path.join(tmp, f"edged{idx}.json")],
            f"edged{idx}.log")
    R.start("linecheck", [f"{BIN_QNX}/linecheck", "--if", "v1", "--conf", econf], f"linecheck{idx}.log")
    flog = f"feederd{idx}.log"
    R.start("feederd", [f"{BIN_QNX}/feederd", "--feeder", "1", "--conf", conf], flog)
    R.wait_for(lambda: any(e.get("ev") == "feederd_connected" for e in R.log_events(lk_log)), 5, "feederd")
    sv1 = os.path.join(tmp, f"{sid}-quiet.jsonl")
    R.start("svpub", [f"{BIN_HOST}/svpub", "v0", qmdw, "--loop", "--duration", "30", "--log", sv1],
            f"svpubq{idx}.log")
    R.wait_for(lambda: (R.status() or {}).get("breaker_healthy") == 1, 5, "breaker IED")
    R.wait_for(lambda: os.path.exists(sv1) and any('"breaker_open"' in ln for ln in open(sv1)), 3, "boot lock")
    R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
    R.wait_for(lambda: (R.status() or {}).get("state") == 0, 3, "line check")
    st = R.status() or {}
    lc = [e for e in R.log_events(lk_log) if e.get("ev") == "linecheck_result"]
    R.check(f"{sid}: two crew, line check probes the far end and passes, feeder CLOSED",
            st.get("state") == 0, status=st, linecheck=lc[:1])
    R.wait_for(lambda: any('"breaker_close"' in ln for ln in open(sv1)), 3, "breaker close")
    R.wait_for(lambda: False, 0.3, "far end settles")
    fe = farend_view(R)
    R.check(f"{sid}: edged sees every far-end node fresh on the healthy feeder",
            fe is not None and all(fe), fresh=fe)
    R.kill("svpub", signal.SIGTERM)

    svlog = os.path.join(tmp, f"{sid}.jsonl")
    subprocess.run([f"{BIN_HOST}/svpub", "v0", mdw, "--log", svlog], check=True, timeout=60, env=R.env,
                   stdout=subprocess.DEVNULL)
    R.wait_for(lambda: any(e.get("event") == "trip" for e in R.log_events(flog)), 3, "trip")
    trips = [e for e in R.log_events(flog) if e.get("event") == "trip"]
    sv = [json.loads(ln) for ln in open(svlog)] if os.path.exists(svlog) else []
    rx = [e for e in sv if e["ev"] == "trip_rx"]
    opened = [e for e in sv if e["ev"] == "breaker_open"]
    R.check(f"{sid}: feederd trips with the replay tool's cause",
            bool(trips) and trips[0]["cause"] == rr.get("cause"), feederd=trips[:1], replay_cause=rr.get("cause"))
    R.check(f"{sid}: GOOSE TRIP reaches the breaker IED after the break and the breaker opens",
            bool(rx) and bool(opened) and rx[0].get("ms_after_break", -1) > 0,
            trip_rx_ms_after_break=rx[0].get("ms_after_break") if rx else None,
            replay_decision_ms=rr.get("decision_ms"))
    R.wait_for(lambda: (R.status() or {}).get("state") == 2, 3, "locked")
    st = R.status() or {}
    R.check(f"{sid}: a break locks the feeder", st.get("state") == 2, status=st)
    trips_at_lock = st.get("trips")

    # after the break: a close must be stopped by the line check (the broken phase never reaches the far end)
    sv2 = os.path.join(tmp, f"{sid}-after.jsonl")
    # the breaker IED comes back reporting the breaker open, and the wire stays broken
    R.start("svpub", [f"{BIN_HOST}/svpub", "v0", mdw, "--loop", "--duration", "30", "--log", sv2,
                      "--start-open", "--broken"], f"svpuba{idx}.log")
    R.wait_for(lambda: (R.status() or {}).get("breaker_healthy") == 1, 5, "breaker IED")
    a = R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    b = R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
    def failed():
        return [e for e in R.log_events(lk_log) if e.get("ev") == "linecheck_result" and e.get("pass") == 0]
    R.wait_for(lambda: bool(failed()), 3, "line check fail")
    fail = failed()
    lcd = [e for e in R.log_events(f"linecheck{idx}.log") if e.get("ev") == "linecheck" and e["result"] == "fail"]
    st = R.status() or {}
    want = [i for i, m in enumerate(wave["truth"].get("probe_missing", [])) if m]
    R.check(f"{sid}: after the break the line check fails, the feeder stays LOCKED, no further trip",
            bool(fail) and st.get("state") == 2 and st.get("trips") == trips_at_lock and bool(lcd)
            and lcd[0]["span_hint"] == (want[0] if want else -1)
            and lcd[0]["missing"] == 1 << (wave["truth"]["phase"] - 1), closes=[a, b], lockoutd=fail[:1], linecheck=lcd[:1], status=st,
            nodes_beyond_break=want)
    R.kill("svpub", signal.SIGTERM)
    for name in ("feederd", "linecheck", "edged", "samplerd", "lockoutd"):
        R.kill(name, signal.SIGTERM)
    stats = json.load(open(os.path.join(tmp, f"edged{idx}.json")))
    return {"scenario": sid, "span": wave["truth"]["span"], "phase": wave["truth"]["phase"],
            "replay": {"cause": rr.get("cause"), "decision_ms": rr.get("decision_ms")},
            "pipeline": {"cause": trips[0]["cause"] if trips else None,
                         "trip_rx_ms_after_break": rx[0].get("ms_after_break") if rx else None},
            "edged": stats, "checks": R.checks[n0:]}


def farend_view(R: Run) -> list[bool] | None:
    """Per far-end node: fresh, as feederd's status block shows it (mdstat)."""
    r = subprocess.run([f"{BIN_QNX}/mdstat", "1"], capture_output=True, text=True, env=R.env, timeout=5)
    try:
        return json.loads(r.stdout).get("farend_fresh")
    except json.JSONDecodeError:
        return None


def inner(n: int, out_dir: str) -> dict:
    subprocess.run("ip link add v0 type veth peer name v1 && ip link set v0 up && ip link set v1 up",
                   shell=True, check=True)
    tmp = tempfile.mkdtemp(prefix="midair-pipeline-")
    R = Run(tmp)
    with open(R.crew, "w") as fh:
        for cid, pin in CREW:
            fh.write(subprocess.run([f"{BIN_QNX}/bkrctl", "pinhash", str(cid), pin], capture_output=True,
                                    text=True, check=True).stdout)
    cases = []
    try:
        for i, p in enumerate(pick(n)):
            cases.append(case(R, p, i))
    finally:
        R.stop_all()
    res = {"platform": "host", "passed": sum(c["pass"] for c in R.checks), "total": len(R.checks),
           "cases": cases,
           "note": "Functional run of real processes on a Linux development host in a network namespace. "
                   "Milliseconds here are host wall-clock effects, not a timing claim."}
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, "host_break.json"), "w") as fh:
        json.dump(res, fh, indent=1)
        fh.write("\n")
    return res


def run(n: int, out_dir: str) -> dict:
    subprocess.run(["unshare", "-rn", sys.executable, "-m", "host.eval.pipeline", "--inner", "--n", str(n),
                    "--out", out_dir], check=True, timeout=120 + 60 * n, cwd=ROOT)
    return json.load(open(os.path.join(out_dir, "host_break.json")))


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--n", type=int, default=4)
    ap.add_argument("--out", default=os.path.join(ROOT, "evidence", "pipeline"))
    ap.add_argument("--inner", action="store_true")
    a = ap.parse_args(argv)
    r = inner(a.n, a.out) if a.inner else run(a.n, a.out)
    for c in r["cases"]:
        for k in c["checks"]:
            print(("PASS " if k["pass"] else "FAIL ") + k["check"])
    print(f"{r['passed']}/{r['total']} checks passed")
    return 0 if r["passed"] == r["total"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
