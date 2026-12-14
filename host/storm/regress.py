"""The permanent regression suite: every case the storm-maker found, shrunk.

host/storm/regressions/R###.json holds the shrunk scenario, what the relay
should have done and what it did, a plain-English explanation, the detector it
beat (content hash of qnx/detect plus the dev-tuned settings, and the git
commit) and the name of its COMTRADE record (R###.cfg / R###.dat: the six
phase channels the relay saw and its TRIP output).

known_failing.json lists cases that still fool the relay, each with the
reason it is not fixed; they are published as still failing. Every other
regression must pass (tests/py/test_storm.py).
"""
from __future__ import annotations

import glob
import hashlib
import json
import os
import subprocess

import numpy as np

from host.sim import render
from host.sim import scenario as scn
from host.storm.judge import judge

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
REG_DIR = os.path.join(ROOT, "host", "storm", "regressions")
KNOWN = os.path.join(REG_DIR, "known_failing.json")
FS = 4000
PRE_S = 0.5
POST_S = 1.5


def detector_id() -> dict:
    h = hashlib.sha256()
    files = sorted(glob.glob(os.path.join(ROOT, "qnx", "detect", "*.[ch]")))
    files.append(os.path.join(ROOT, "host", "eval", "tuned.json"))
    for p in files:
        h.update(os.path.relpath(p, ROOT).encode())
        with open(p, "rb") as fh:
            h.update(fh.read())
    try:
        git = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True, text=True,
                             check=True).stdout.strip()
        dirty = bool(subprocess.run(["git", "status", "--porcelain", "--", "qnx/detect", "host/eval/tuned.json"],
                                    cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip())
    except (OSError, subprocess.CalledProcessError):
        git, dirty = "unknown", True
    return {"sha256_16": h.hexdigest()[:16], "git": git, "uncommitted_changes": dirty}


# ---------- words ----------

_PH = {1: "A", 2: "B", 3: "C"}


def _phases(ps) -> str:
    return "".join(_PH[p] for p in ps)


def describe_event(ev: dict) -> str:
    k, t = ev["kind"], ev["t"]
    if k == "break":
        return (f"at {t:.2f} s phase {_PH[ev['phase']]} breaks on span {ev['span']} and falls {ev['height_m']:g} m "
                f"onto {ev['surface'].replace('_', ' ')}")
    if k == "load_step":
        verb = "switches on" if ev.get("on", True) else "switches off"
        return f"at {t:.2f} s a load of {100 * ev['kw_frac']:.3g} % of the feeder ({_phases(ev['phases'])}) {verb} at bus {ev['bus']}"
    if k == "motor_start":
        return f"at {t:.2f} s a {ev['hp']:.3g} hp motor ({_phases(ev['phases'])}) starts at bus {ev['bus']}"
    if k == "cap_switch":
        verb = "switches on" if ev.get("on", True) else "switches off"
        return f"at {t:.2f} s a {ev['kvar']:.3g} kvar capacitor bank ({_phases(ev['phases'])}) {verb} at bus {ev['bus']}"
    if k == "der_trip":
        return f"at {t:.2f} s an inverter of {100 * ev['kw_frac']:.3g} % of the feeder ({_phases(ev['phases'])}) trips at bus {ev['bus']}"
    if k == "fuse_blow":
        return (f"at {t:.2f} s a {ev['r_ohm']:.3g} ohm fault on phase {_PH[ev['phase']]} of span {ev['span']} "
                f"blows its fuse in {ev['clear_cycles']:.2g} cycles")
    if k == "cold_load":
        return f"at {t:.2f} s span {ev['span']} picks up cold load at {ev['mult']:.2g} times, decaying over {ev['decay_s']:.2g} s"
    if k == "fault_main":
        return f"at {t:.2f} s a {ev['r_ohm']:.3g} ohm fault ({_phases(ev['phases'])}) at bus {ev['bus']}"
    return f"at {t:.2f} s {k}"


WANT = {"break": "trip before the wire lands", "none": "stay closed", "oc": "trip by overcurrent"}
DID = {"missed": "did not trip", "ground": "tripped only after the wire landed", "early_trip": "tripped before the break",
       "false_trip": "tripped", "oc_missed": "did not trip"}


def explain(sc: dict, j: dict, reason: str) -> str:
    load = f"at {100 * sc['load_scale']:.0f} % load"
    evs = "; ".join(describe_event(e) for e in sc["events"])
    exp = scn.expected(sc)
    did = DID.get(j["outcome"], j["outcome"])
    path = ", ".join(j["trip"]["path"]) if j["trip"]["trip"] else \
        (", ".join(j["closest"]["path"]) if j.get("closest") else "no event opened")
    why = f"Decision path: {path}." if path else ""
    return (f"On {sc['feeder'].upper()} {load}, {evs}. The relay should {WANT[exp]}; MIDAIR {did}. {why} "
            f"Why the storm-maker tried it: {reason}").replace("  ", " ")


# ---------- COMTRADE (IEEE C37.111-1999, ASCII) ----------

CHANNELS = [("IA", "A", "A", 0.001), ("IB", "B", "A", 0.001), ("IC", "C", "A", 0.001),
            ("VA", "A", "V", 0.01), ("VB", "B", "V", 0.01), ("VC", "C", "V", 0.01)]
COLS = [0, 1, 2, 4, 5, 6]


def write_comtrade(base: str, samples: np.ndarray, trip_sample: int | None, start: int, end: int, title: str):
    x = samples[start:end, COLS].astype(np.int64)
    n = x.shape[0]
    div = [max(1, int(np.ceil(np.abs(x[:, k]).max() / 99999.0))) for k in range(6)]
    with open(base + ".cfg", "w", newline="\r\n") as fh:
        fh.write(f"{title},MIDAIR storm-maker,1999\n")
        fh.write("7,6A,1D\n")
        for k, (name, ph, unit, scale) in enumerate(CHANNELS):
            fh.write(f"{k + 1},{name},{ph},,{unit},{scale * div[k]:.9g},0,0,-99999,99999,1,1,P\n")
        fh.write("1,TRIP,,,0\n")
        fh.write("50\n1\n")
        fh.write(f"{FS},{n}\n")
        fh.write("01/01/2026,00:00:00.000000\n")
        t0 = start / FS
        tt = (trip_sample / FS) if trip_sample is not None else t0
        fh.write(f"01/01/2026,00:00:{tt - t0:09.6f}\n" if trip_sample is not None else "01/01/2026,00:00:00.000000\n")
        fh.write("ASCII\n1\n")
    with open(base + ".dat", "w", newline="\r\n") as fh:
        for i in range(n):
            vals = ",".join(str(int(round(x[i, k] / div[k]))) for k in range(6))
            tr = 1 if trip_sample is not None and start + i >= trip_sample else 0
            fh.write(f"{i + 1},{i * 250},{vals},{tr}\n")


# ---------- store ----------

def existing() -> list[dict]:
    out = []
    for p in sorted(glob.glob(os.path.join(REG_DIR, "R[0-9][0-9][0-9].json"))):
        with open(p, encoding="utf-8") as fh:
            out.append(json.load(fh))
    return out


def body_key(sc: dict) -> str:
    body = {k: v for k, v in sc.items() if k != "id"}
    return hashlib.sha256(json.dumps(body, sort_keys=True).encode()).hexdigest()[:16]


def save(sc: dict, fam: dict, found_by: str, shrink_stats: dict, events_before: int) -> dict | None:
    """Write R###.json and its COMTRADE; None if the same scenario is already stored."""
    os.makedirs(REG_DIR, exist_ok=True)
    have = existing()
    key = body_key(sc)
    if any(body_key(r["scenario"]) == key for r in have):
        return None
    num = 1 + max([int(r["id"][1:]) for r in have] or [0])
    rid = f"R{num:03d}"
    sc = dict(sc, id=f"storm-{rid}")
    j = judge(sc)
    if not j["fooled"]:
        raise RuntimeError(f"{rid}: the shrunk scenario no longer fools the relay")
    _, out = render.run(sc)
    t_first = min(e["t"] for e in sc["events"])
    start = max(0, int((t_first - PRE_S) * FS))
    trip_s = j["trip"]["sample_decision"] if j["trip"]["trip"] else None
    end_t = max(e["t"] for e in sc["events"]) + POST_S
    if trip_s is not None:
        end_t = max(end_t, trip_s / FS + 0.2)
    end = min(out["samples"].shape[0], int(end_t * FS))
    write_comtrade(os.path.join(REG_DIR, rid), out["samples"], trip_s, start, end, rid)
    rec = {"id": rid, "family": fam["name"], "reason": fam["reason"], "found_by": found_by,
           "expected": scn.expected(sc), "outcome_when_found": j["outcome"],
           "explanation": explain(j["scenario"], j, fam["reason"]),
           "detector": detector_id(), "comtrade": [f"{rid}.cfg", f"{rid}.dat"],
           "comtrade_window_s": [start / FS, end / FS],
           "shrink": {"events_before": events_before, "events_after": len(sc["events"]), **shrink_stats},
           "scenario": sc}
    with open(os.path.join(REG_DIR, rid + ".json"), "w", encoding="utf-8") as fh:
        json.dump(rec, fh, indent=1, sort_keys=True)
        fh.write("\n")
    return rec


def known_failing() -> dict:
    if not os.path.exists(KNOWN):
        return {}
    with open(KNOWN, encoding="utf-8") as fh:
        return json.load(fh)


def run_suite() -> list[dict]:
    """Judge every regression with the detector as it is now."""
    known = known_failing()
    rows = []
    for r in existing():
        j = judge(r["scenario"])
        rows.append({"id": r["id"], "family": r["family"], "expected": r["expected"],
                     "outcome_when_found": r["outcome_when_found"], "outcome_now": j["outcome"],
                     "fixed": not j["fooled"], "known_failing": r["id"] in known,
                     "why_not_fixed": known.get(r["id"])})
    return rows
