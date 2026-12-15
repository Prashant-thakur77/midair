#!/usr/bin/env python3
"""Export two development-feeder event records for the site's record viewer.

Development data only (data/dev): one conductor break and one motor start, an event
that must not trip. Each record is the station's own 4 kHz sample stream around the
event, the far-end voltage-presence messages, and the decision the detector makes
when the same samples are replayed through it (host replay of the relay's object code).

Usage: python site/scripts/export_record.py   (writes site/src/data/records.json)
"""
from __future__ import annotations

import json
import os
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)

from host import mdetect  # noqa: E402
from host.eval.runner import load_wave  # noqa: E402
from host.eval.settings import load_tuned, settings_for  # noqa: E402

SCENARIOS = [
    ("break", "dev-ieee13-brk-00000"),
    ("motor", "dev-ieee13-motor_start-00350"),
]
FS = 4000
PRE_S, POST_S = 0.06, 0.14   # window around the event
STEP = 4                     # keep every 4th sample: 1 kHz on screen


def one(kind: str, sid: str) -> dict:
    path = os.path.join(ROOT, "data", "dev", "scenarios", sid + ".json")
    if "/heldout/" in path:
        raise SystemExit("export_record reads development data only")
    sc, out = load_wave(path)
    truth = out["truth"]
    res = mdetect.replay(settings_for(sc["feeder"], "full", load_tuned()), out["samples"], out["vpres"],
                         out["farend_phases"], out["farend_vthr"])
    t_evt = truth.get("t_break") or next((e["t"] for e in sc["events"] if "t" in e), 1.0)
    i0 = max(0, int((t_evt - PRE_S) * FS))
    i1 = min(len(out["samples"]), int((t_evt + POST_S) * FS))
    x = out["samples"][i0:i1:STEP].astype(float)
    trip = res["trip"]
    t_dec = trip["sample_decision"] / FS if trip.get("trip") else None
    t_seen = trip["sample_event"] / FS if trip.get("trip") else None
    vp = [(round(t - t_evt, 4), n, p) for (t, n, p, _r) in out["vpres"] if t_evt - PRE_S <= t <= t_evt + POST_S]
    return {
        "kind": kind, "id": sid, "feeder": sc["feeder"], "fs_shown": FS // STEP,
        "t0_ms": round((i0 / FS - t_evt) * 1000, 2),
        "i_a": [[round(v / 1000.0, 2) for v in x[:, k]] for k in range(3)],      # 9-2LE current: 1 mA per count
        "v_kv": [[round(v / 100000.0, 3) for v in x[:, k]] for k in range(4, 7)],  # 9-2LE voltage: 10 mV per count
        "vpres": vp, "farend_phases": out["farend_phases"],
        "truth": {k: truth[k] for k in ("kind", "span", "phase", "height_m", "fall_s") if k in truth},
        "trip": bool(trip.get("trip")), "cause": trip.get("cause"),
        "decision_ms": round((t_dec - t_evt) * 1000, 2) if t_dec is not None else None,
        "seen_ms": round((t_seen - t_evt) * 1000, 2) if t_seen is not None else None,
        "path": trip.get("path", []),
    }


def main() -> None:
    recs = [one(k, s) for k, s in SCENARIOS]
    dst = os.path.join(ROOT, "site", "src", "data", "records.json")
    with open(dst, "w", encoding="utf-8") as f:
        json.dump({"split": "dev", "note": "Development feeder; host replay of the relay's detector.", "records": recs}, f)
        f.write("\n")
    for r in recs:
        print(r["id"], "trip" if r["trip"] else "no trip", r["cause"], r["seen_ms"], r["decision_ms"])


if __name__ == "__main__":
    main()
