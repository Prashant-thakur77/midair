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
import shutil
import signal
import subprocess
import sys
import tempfile
import time

from host.eval import runner, settings
from host.eval.lockrun import BIN_HOST, BIN_QNX, CREW, ROOT, Run
from host.sim import render, synth
from host.wsclient import WS

PERIOD = 400            # samples: 5 cycles at 50 Hz (6 at 60 Hz) at 4 kHz
SEAM_SEARCH = 400       # samples searched below the whole-period cut for the smoothest loop seam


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


def loop_len(x, n0: int) -> int:
    """The cut near n0 whose loop seam is smoothest: sample n is the one that would follow
    n-1, so the best cut is where x[n], x[n+1] match x[0], x[1]. The scenario frequency is
    near but not exactly nominal, so a whole number of nominal periods alone leaves a step."""
    x = x.astype("int64")
    best, best_n = None, n0
    for n in range(max(PERIOD, n0 - SEAM_SEARCH), n0 + 1):
        if n + 1 >= len(x):
            continue
        err = int(abs(x[n] - x[0]).sum() + abs(x[n + 1] - x[1]).sum())
        if best is None or err < best:
            best, best_n = err, n
    return best_n


def quiet_part(wave: dict, t_break: float) -> dict:
    """The stretch before the break, cut to whole periods, with the recorded VPRES of that stretch."""
    n = loop_len(wave["samples"], int((t_break - 0.1) * synth.FS) // PERIOD * PERIOD)
    return {"samples": wave["samples"][:n], "vpres": [v for v in wave["vpres"] if v[0] * synth.FS < n],
            "farend_phases": wave["farend_phases"], "truth": {}}


def replay_row(sid: str) -> dict:
    for ln in open(os.path.join(ROOT, "evidence", "dev", "rows.jsonl")):
        r = json.loads(ln)
        if r["id"] == sid and r["mode"] == "full":
            return r
    return {}


def case(R: Run, path: str, idx: int, screens: str | None = None) -> dict:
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
    R.start("linecheck", [f"{BIN_QNX}/linecheck", "--conf", econf], f"linecheck{idx}.log")
    events = os.path.join(tmp, f"events{idx}")
    R.start("recorder", [f"{BIN_QNX}/recorder", "--feeders", "1", "--out", events], f"recorder{idx}.log")
    labels = os.path.join(tmp, f"labels{idx}.json")
    R.start("labeller", [f"{BIN_QNX}/labeller", "--feeders", "1", "--out", labels, "--spans",
                         f"1:{os.path.join(ROOT, 'qnx', 'labeller', 'spans', sc['feeder'] + '.txt')}"],
            f"labeller{idx}.log")
    port = 8080 + idx
    R.start("crewd", [f"{BIN_QNX}/crewd", "--feeders", "1", "--www", hmi_root(tmp), "--port", str(port), "--events",
                      events, "--labels", labels, "--evidence", os.path.join(ROOT, "evidence")], f"crewd{idx}.log")
    flog = f"feederd{idx}.log"
    R.start("feederd", [f"{BIN_QNX}/feederd", "--feeder", "1", "--conf", conf], flog)
    R.wait_for(lambda: any(e.get("ev") == "feederd_connected" for e in R.log_events(lk_log)), 5, "feederd")
    sv1 = os.path.join(tmp, f"{sid}-quiet.jsonl")
    R.start("svpub", [f"{BIN_HOST}/svpub", "v0", qmdw, "--loop", "--duration", "30", "--log", sv1],
            f"svpubq{idx}.log")
    R.wait_for(lambda: (R.status() or {}).get("breaker_healthy") == 1, 5, "breaker IED")
    R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
    R.wait_for(lambda: (R.status() or {}).get("state") == 0, 3, "line check")
    st = R.status() or {}
    lc = [e for e in R.log_events(lk_log) if e.get("ev") == "linecheck_result"]
    R.check(f"{sid}: two crew, line check probes the far end and passes, feeder CLOSED",
            st.get("state") == 0, status=st, linecheck=lc[:1])
    R.wait_for(lambda: any('"breaker_close"' in ln for ln in open(sv1)), 3, "breaker close")
    R.wait_for(lambda: False, 2.5, "healthy feeder runs long enough for the record's 2 s before the event")
    fe = farend_view(R)
    R.check(f"{sid}: edged sees every far-end node fresh on the healthy feeder",
            fe is not None and all(fe), fresh=fe)
    R.kill("svpub", signal.SIGTERM)

    svlog = os.path.join(tmp, f"{sid}.jsonl")
    subprocess.run([f"{BIN_HOST}/svpub", "v0", mdw, "--start-closed", "--log", svlog], check=True, timeout=60, env=R.env,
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
    R.check(f"{sid}: a break locks the feeder, with exactly one trip", st.get("state") == 2 and st.get("trips") == 1,
            status=st)
    trips_at_lock = st.get("trips")
    rec = check_record(R, sid, wave, events, f"recorder{idx}.log", trips[0] if trips else None, sv, rr)
    lab = check_label(R, sid, sc, wave, labels, trips[0] if trips else None)
    hmi = check_crewd(R, sid, port, trips[0] if trips else None)

    # after the break: a close must be stopped by the line check (the broken phase never reaches the far end)
    sv2 = os.path.join(tmp, f"{sid}-after.jsonl")
    # the breaker IED comes back reporting the breaker open, and the wire stays broken
    R.start("svpub", [f"{BIN_HOST}/svpub", "v0", mdw, "--loop", "--duration", "30", "--log", sv2, "--broken"],
            f"svpuba{idx}.log")
    R.wait_for(lambda: (R.status() or {}).get("breaker_healthy") == 1, 5, "breaker IED")
    # the two crew confirm from the control-room screen: crewd forwards, lockoutd decides
    ws = WS("127.0.0.1", port)
    ws.send_json({"type": "close", "feeder": 1, "crew": CREW[0][0], "pin": CREW[0][1]})
    a = ws.recv_json("close_result")
    ws.send_json({"type": "close", "feeder": 1, "crew": CREW[1][0], "pin": CREW[1][1]})
    b = ws.recv_json("close_result")
    ws.close()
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
            and lcd[0]["missing"] == 1 << (wave["truth"]["phase"] - 1)
            and [a["result"], b["result"]] == ["tokens", "linecheck"] and b["state"] == "close_pending_test",
            closes_via_crewd=[{k: x.get(k) for k in ("result", "state", "words")} for x in (a, b)],
            lockoutd=fail[:1], linecheck=lcd[:1], status=st, nodes_beyond_break=want)
    shots = None
    if screens and idx == 0:
        from host.eval.screens import shoot
        shots = shoot(f"http://127.0.0.1:{port}", screens)
        R.check(f"{sid}: every HMI screen renders against the live processes without a page error",
                all(not s["errors"] for s in shots) and len(shots) == 9,
                screens=[{"screen": s["screen"], "errors": s["errors"]} for s in shots])
    R.kill("svpub", signal.SIGTERM)
    for name in ("crewd", "labeller", "recorder", "feederd", "linecheck", "edged", "samplerd", "lockoutd"):
        R.kill(name, signal.SIGTERM)
    stats = json.load(open(os.path.join(tmp, f"edged{idx}.json")))
    return {"scenario": sid, "span": wave["truth"]["span"], "phase": wave["truth"]["phase"],
            "replay": {"cause": rr.get("cause"), "decision_ms": rr.get("decision_ms")},
            "pipeline": {"cause": trips[0]["cause"] if trips else None,
                         "trip_rx_ms_after_break": rx[0].get("ms_after_break") if rx else None},
            "edged": stats, "record": rec, "label": lab, "hmi": hmi, "checks": R.checks[n0:]}


def hmi_root(tmp: str) -> str:
    """The HMI build if there is one, else a stand-in page (crewd's checks here do not need the app)."""
    dist = os.path.join(ROOT, "hmi", "dist")
    if os.path.exists(os.path.join(dist, "index.html")):
        return dist
    d = os.path.join(tmp, "www")
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "index.html"), "w") as fh:
        fh.write("<!doctype html><title>MIDAIR</title>\n")
    return d


def check_crewd(R: Run, sid: str, port: int, trip: dict | None) -> dict:
    """What the control-room screen receives: the trip, the lock, and live waveforms."""
    ws = WS("127.0.0.1", port)
    ws.send_json({"type": "watch", "feeder": 1})
    seen = {"state": None, "wave": None}
    end = time.time() + 3
    while time.time() < end and not (seen["state"] and seen["wave"]):
        m = ws.recv_json()
        if m["type"] == "state":
            f = m["feeders"][0]
            if f["relay"] and f["relay"]["trip"]["trip"] and f["lock"] and f["lock"]["state"] == "locked":
                seen["state"] = f
        elif m["type"] == "wave":
            seen["wave"] = m
    ws.close()
    f, w = seen["state"] or {}, seen["wave"] or {}
    ok = (bool(f) and trip is not None and f["relay"]["trip"]["cause"] == trip.get("cause")
          and f["lock"]["trips"] == 1 and bool(w) and len(w["ch"]["ia"]) == 200 and w["fs"] == 1000)
    R.check(f"{sid}: crewd shows the trip, the lock and 200 ms of live waveforms on the control-room socket", ok,
            relay_trip=f.get("relay", {}).get("trip") if f else None, lock=f.get("lock") if f else None,
            wave_points=len(w["ch"]["ia"]) if w else 0,
            breaker_open_after_trip_ms=f.get("timing", {}).get("breaker_open_after_trip_ms") if f else None)
    return {"cause": f["relay"]["trip"]["cause"] if f else None, "lock": f["lock"]["state"] if f else None,
            "decision_ms": f["relay"]["trip"]["decision_ms"] if f else None,
            "breaker_open_after_trip_ms": f.get("timing", {}).get("breaker_open_after_trip_ms") if f else None}


def check_label(R: Run, sid: str, sc: dict, wave: dict, labels: str, trip: dict | None) -> dict:
    """The labeller names the trip from feederd's status block (advice only)."""
    from host.ml import data as mldata, mlabel

    def lab():
        try:
            f = json.load(open(labels))["feeders"][0]
        except (OSError, ValueError, KeyError, IndexError):
            return None
        return f if f.get("labelled") and f.get("tripped") else None
    R.wait_for(lambda: lab() is not None, 3, "label")
    L = lab() or {}
    ref = mldata.sample(sc, wave)
    want = mlabel.classes()[mlabel.infer(ref["x"])["cls"]] if ref else None
    ok = (bool(L) and trip is not None and L.get("cause") == trip.get("cause") and L.get("label") in mlabel.classes()
          and 0.0 <= L.get("lost_frac", -1) <= 1.0 and (L.get("label") != "break" or len(L.get("likely_spans", [])) > 0))
    R.check(f"{sid}: the labeller names the trip from feederd's status (cause, class, lost fraction, spans)", ok,
            label=L.get("label"), cause=L.get("cause"), lost_frac=L.get("lost_frac"),
            likely_spans=[x["span"] for x in L.get("likely_spans", [])], replay_label=want, true_span=wave["truth"]["span"])
    return {"label": L.get("label"), "replay_label": want, "lost_frac": L.get("lost_frac"),
            "likely_spans": [x["span"] for x in L.get("likely_spans", [])], "true_span": wave["truth"]["span"]}


def check_record(R: Run, sid: str, wave: dict, events: str, log: str, trip: dict | None, sv: list,
                 rr: dict) -> dict:
    """The recorder's COMTRADE record of the trip, read back with an independent COMTRADE reader."""
    import comtrade

    def recs():
        return [e for e in R.log_events(log) if e.get("ev") == "record" and e.get("kind") == "trip"]
    R.wait_for(lambda: bool(recs()), 8, "record")
    found = recs()
    if not found:
        R.check(f"{sid}: recorder writes a COMTRADE record of the trip", False, log=R.log_events(log)[-3:])
        return {}
    d = found[0]["dir"]
    ev = json.load(open(os.path.join(d, "event.json")))
    c = comtrade.Comtrade()
    c.load(os.path.join(d, "record.cfg"), os.path.join(d, "record.dat"))
    fs = synth.FS
    n = c.total_samples
    ti = ev["pre_samples"]
    # the wave sample at the record's trigger: svpub restarted at wave sample 0 for this run
    # smpCnt wraps every second: take the lap that puts the trigger nearest the break
    tb = wave["truth"]["t_break"]
    s_trig = min((ev["smpcnt"]["trigger"] + 4000 * k for k in range(8)), key=lambda x: abs(x - tb * fs))
    opened = [e["sample"] for e in sv if e["ev"] == "breaker_open"]
    upto = (opened[0] - s_trig) if opened else 0
    ia = c.analog[0]
    ref = wave["samples"][:, 0] * 0.001
    step = float(c.cfg.analog_channels[0].a)
    # from the start of this svpub run (wave sample 0) to the breaker opening
    lo = -min(s_trig, ti)
    err = max(abs(ia[ti + j] - ref[s_trig + j]) for j in range(lo, max(1, upto)))
    dig = {name: c.status[k] for k, name in enumerate(c.status_channel_ids)}
    trip_idx = ti + (ev["ring"]["decision"] - ev["ring"]["trigger"])
    ph = "ABC"[wave["truth"]["phase"] - 1]
    lost_nodes = [i for i, m in enumerate(wave["truth"].get("probe_missing", [])) if m]
    vp = f"VPRES_N{lost_nodes[0]}{ph}" if lost_nodes else None
    ok = (n == 5 * fs and ev["pre_samples"] == 2 * fs and abs(c.frequency - 60.0) < 1e-9
          and c.cfg.sample_rates[0][0] == fs and c.analog_count == 8 and err <= step / 2 + 1e-9
          and dig["TRIP"][trip_idx] == 1 and dig["TRIP"][trip_idx - 1] == 0
          and dig["52a"][ti] == 1 and dig["52a"][-1] == 0
          and (vp is None or (dig[vp][ti - 200] == 1 and dig[vp][-1] == 0))
          and ev["decision"]["cause"] == rr.get("cause"))
    R.check(f"{sid}: COMTRADE record (2 s before, 3 s after) reads back with an independent reader: Ia equals the "
            "wave, TRIP, 52a and the broken phase's far-end bit change where they should",
            ok, samples=n, pre=ev["pre_samples"], fs=c.cfg.sample_rates[0][0], ia_max_err_a=err, ia_step_a=step,
            compared=upto - lo, trip_index=trip_idx, digital=list(dig), settings_crc=ev["settings_crc"],
            lost_in_record=ev["lost_in_record"], t_break=tb)
    return {"dir": os.path.basename(d), "event": ev, "ia_max_err_a": err, "compared_samples": upto - lo}


def farend_view(R: Run) -> list[bool] | None:
    """Per far-end node: fresh, as feederd's status block shows it (mdstat)."""
    r = subprocess.run([f"{BIN_QNX}/mdstat", "1"], capture_output=True, text=True, env=R.env, timeout=5)
    try:
        return json.loads(r.stdout).get("farend_fresh")
    except json.JSONDecodeError:
        return None


def inner(n: int, out_dir: str, screens: str | None = None) -> dict:
    subprocess.run("ip link set lo up && ip link add v0 type veth peer name v1 && ip link set v0 up && ip link set v1 up",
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
            cases.append(case(R, p, i, screens))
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
    if res["passed"] == res["total"]:      # keep waves, logs and records only when something failed
        shutil.rmtree(tmp, ignore_errors=True)
    return res


def run(n: int, out_dir: str, screens: str | None = None) -> dict:
    subprocess.run(["unshare", "-rn", sys.executable, "-m", "host.eval.pipeline", "--inner", "--n", str(n),
                    "--out", out_dir] + (["--screens", screens] if screens else []), check=True,
                   timeout=120 + 60 * n + (90 if screens else 0), cwd=ROOT)
    return json.load(open(os.path.join(out_dir, "host_break.json")))


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--n", type=int, default=4)
    ap.add_argument("--out", default=os.path.join(ROOT, "evidence", "pipeline"))
    ap.add_argument("--inner", action="store_true")
    ap.add_argument("--screens", default=None, help="also screenshot every HMI screen into this directory")
    a = ap.parse_args(argv)
    if a.screens:
        a.screens = os.path.abspath(a.screens)
    r = inner(a.n, a.out, a.screens) if a.inner else run(a.n, a.out, a.screens)
    for c in r["cases"]:
        for k in c["checks"]:
            print(("PASS " if k["pass"] else "FAIL ") + k["check"])
    print(f"{r['passed']}/{r['total']} checks passed")
    return 0 if r["passed"] == r["total"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
