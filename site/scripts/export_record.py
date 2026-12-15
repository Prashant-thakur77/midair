#!/usr/bin/env python3
"""Export two development-feeder event records for the site's record viewer.

Development data only (data/dev): one conductor break and one motor start, an event
that must not trip. Each record is the station's own 4 kHz sample stream around the
event, the far-end voltage-presence messages, and the decision the detector makes
when the same samples are replayed through it (host replay of the relay's object code).

It also writes each record's full sample stream and far-end messages, gzipped, to
site/public/relay/, with the settings and the host replay's result for each relay mode,
so the page can run the relay's own C code (built to WebAssembly by site/wasm/build.sh)
on the same input and check that it reaches the same decision.

Usage: python site/scripts/export_record.py   (writes site/src/data/records.json and site/public/relay/)
"""
from __future__ import annotations

import gzip
import json
import os
import struct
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
MODES = ["full", "single", "base_51", "base_46bc"]
LINKS = {"working": None, "late50": 0.050, "lost": "lost"}   # far-end link cases the page offers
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


def decision(d: dict, t_evt: float) -> dict:
    """A host replay decision, in the terms the page compares against."""
    if not d.get("trip"):
        return {"trip": False}
    return {"trip": True, "cause": d.get("cause"), "sample_event": int(d["sample_event"]),
            "sample_decision": int(d["sample_decision"]),
            "decision_ms": round((d["sample_decision"] / FS - t_evt) * 1000, 2), "path": d.get("path", [])}


def relay_input(kind: str, sid: str, dst: str) -> dict:
    """Full input of one record for the in-browser replay, and the host results to match."""
    path = os.path.join(ROOT, "data", "dev", "scenarios", sid + ".json")
    if "/heldout/" in path:
        raise SystemExit("export_record reads development data only")
    sc, out = load_wave(path)
    truth = out["truth"]
    t_evt = truth.get("t_break") or next((e["t"] for e in sc["events"] if "t" in e), 1.0)
    x = np.asarray(out["samples"][:, [0, 1, 2, 4, 5, 6]], dtype=np.int64)  # In and Vn carry truth: left out
    d2 = np.concatenate([x[:1], np.diff(x, axis=0)])
    d2 = np.concatenate([d2[:1], np.diff(d2, axis=0)])        # second differences: the stream compresses better
    cols = np.ascontiguousarray(d2.T, dtype="<i4")
    vp = b"".join(struct.pack("<dIIiii", t, n, p, *[int(v) for v in r]) for (t, n, p, r) in out["vpres"])
    blob = struct.pack("<II", x.shape[0], len(out["vpres"])) + cols.tobytes() + vp
    fn = sid + ".bin.gz"
    with open(os.path.join(dst, fn), "wb") as f:
        f.write(gzip.compress(blob, 9, mtime=0))
    tuned = load_tuned()
    modes = {}
    for m in MODES:
        st = settings_for(sc["feeder"], m, tuned)
        runs = {}
        for link, how in LINKS.items():
            if how is None:
                vp_l = out["vpres"]
            elif how == "lost":      # nothing from the far end arrives once the wire parts
                vp_l = [v for v in out["vpres"] if v[0] < t_evt]
            else:                    # every message arrives late
                vp_l = [(t + how, n, p, r) for (t, n, p, r) in out["vpres"]]
            res = mdetect.replay(st, out["samples"], vp_l, out["farend_phases"], out["farend_vthr"])
            runs[link] = dict(decision(res["trip"], t_evt), samples=int(res["samples"]))
        modes[m] = {"settings": {k: (mdetect.MODES[v] if k == "mode" else v) for k, v in st.items()}, "runs": runs}
    return {"kind": kind, "id": sid, "file": fn, "fs": FS, "t_evt_s": t_evt, "n": int(x.shape[0]),
            "nv": len(out["vpres"]), "farend_phases": [int(v) for v in out["farend_phases"]],
            "farend_vthr": [float(v) for v in out["farend_vthr"]],
            "fall_ms": round(truth["fall_s"] * 1000, 1) if truth.get("fall_s") else None, "modes": modes}


def main() -> None:
    recs = [one(k, s) for k, s in SCENARIOS]
    rdst = os.path.join(ROOT, "site", "public", "relay")
    os.makedirs(rdst, exist_ok=True)
    relay = [relay_input(k, s, rdst) for k, s in SCENARIOS]
    with open(os.path.join(rdst, "records.json"), "w", encoding="utf-8") as f:
        json.dump({"split": "dev", "note": "Development feeder. Input to the relay's detector, and the host replay's decision for each relay mode.",
                   "layout": "u32 n, u32 nv, then 6 columns (Ia Ib Ic Va Vb Vc) of n int32 second differences (sum twice to recover the samples), then nv messages of f64 t_s, u32 node, u32 present, 3 int32 rms_mv; little-endian, gzip",
                   "records": relay}, f, indent=1)
        f.write("\n")
    for r in relay:
        print(r["id"], {f"{m}/{k}": (h.get("decision_ms") if h["trip"] else "no trip") for m, v in r["modes"].items() for k, h in v["runs"].items()})
    dst = os.path.join(ROOT, "site", "src", "data", "records.json")
    with open(dst, "w", encoding="utf-8") as f:
        json.dump({"split": "dev", "note": "Development feeder; host replay of the relay's detector.", "records": recs}, f)
        f.write("\n")
    for r in recs:
        print(r["id"], "trip" if r["trip"] else "no trip", r["cause"], r["seen_ms"], r["decision_ms"])


if __name__ == "__main__":
    main()
