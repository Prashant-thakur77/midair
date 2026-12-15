"""Detector soak (REQUIREMENTS, Evidence, host part): 8 feeders x 24 h of switching and storms.

Builds a clip library and runs `soak` (host/tools/soak.c) once per feeder, in
parallel, each with its own seed. The clips:

  * every dev scenario that is not a break or a fault (IEEE 13: load steps,
    capacitor switching, cold-load pickup, DER trips, motor starts, lateral
    fuses blowing), rendered by the simulator;
  * storms: random points of every storm-maker family that expects no trip
    (host/storm/families and the stored proposals), drawn with a fixed seed.
    These are random points of the families, not the worst cases the
    optimiser finds (those are the regressions in host/storm/regressions).

Each clip's quiet head (whole cycles before its first event, cut where it
loops without a step) is repeated between clips for an exponential time with
mean --gap seconds. Clips are chained so that the far-end picture carries
over: a seam may bring far-end phases back (a section restored) but never take
one away, because a far-end phase lost with a step in the current is what a
break looks like. So a cold-load pickup whose section starts dead follows a
fuse blow that left that section dead. None of the clips is a broken conductor or a fault, so
every trip is false. The engine is the same object code feederd runs, with the
dev-tuned settings. Held-out feeders are never touched.

Writes evidence/soak/{library.json, F<n>.json, summary.json, RESULTS.md}.
Usage: python -m host.eval.soak [--hours 24] [--feeders 8] [--gap 30] [--storm-points 10]
Platform: Linux development host. The engine time per sample is a host
measurement, not a real-time claim; lost samples and deadline misses on the
target are the target soak (REQUIREMENTS, Evidence, scripts/target-soak).
"""
from __future__ import annotations

import argparse
import glob
import hashlib
import json
import os
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np

from host.eval import pipeline, runner, settings
from host.eval.lockrun import ROOT
from host.sim import render, synth
from host.storm import family as fm

BIN_HOST = os.path.join(ROOT, "build", "host")
NO_TRIP_KINDS = ("load_step", "cap_switch", "cold_load", "der_trip", "motor_start", "fuse_blow")
FEEDER = "ieee13"
STORM_FILES = sorted(glob.glob(os.path.join(ROOT, "host", "storm", "families", "*.json"))
                     + glob.glob(os.path.join(ROOT, "host", "storm", "proposals", "*.json")))
LEAD_S = 0.1            # the quiet head ends this long before the clip's first event
MIN_QUIET = 400         # samples: a clip needs at least this much quiet before its event
TAIL_S = 0.2            # the far-end picture at a clip's end: the last message per node in this stretch


def farend_mask(vpres, t0: float, t1: float, nn: int = 4) -> list[int]:
    """Phases present per far-end node: the last message of each node in [t0, t1)."""
    last: dict[int, int] = {}
    for t, node, present, _ in vpres:
        if t0 <= t < t1:
            last[node] = int(present)
    return [last.get(i, 0) for i in range(nn)]


def may_follow(state: list[int], head: list[int]) -> bool:
    return all((h & s) == s for s, h in zip(state, head))


def reachable(clips: list[dict], start: list[int]) -> set[int]:
    """Clip indices the chaining rule can ever reach from the start state."""
    seen_states, todo, out = {tuple(start)}, [list(start)], set()
    while todo:
        st = todo.pop()
        for i, c in enumerate(clips):
            if may_follow(st, c["head"]):
                out.add(i)
                if tuple(c["tail"]) not in seen_states:
                    seen_states.add(tuple(c["tail"]))
                    todo.append(list(c["tail"]))
    return out


def quiet_len(wave: dict, t_first: float) -> int:
    n0 = int((t_first - LEAD_S) * synth.FS) // pipeline.PERIOD * pipeline.PERIOD
    if n0 < MIN_QUIET:
        return 0
    return pipeline.loop_len(wave["samples"], n0)


def dev_clips() -> tuple[list[dict], list[dict]]:
    clips, skipped = [], []
    for path in runner.split_paths("dev"):
        kind = os.path.basename(path).rsplit("-", 1)[0].split("-", 2)[-1]
        if kind not in NO_TRIP_KINDS:
            continue
        sc, wave = runner.load_wave(path)
        q = quiet_len(wave, min(e["t"] for e in sc["events"]))
        if not q:
            skipped.append({"id": sc["id"], "why": "event too early for a quiet head"})
            continue
        clips.append(with_masks({"id": sc["id"], "kind": kind, "wave": wave, "quiet": q}))
    return clips, skipped


def with_masks(c: dict) -> dict:
    w = c["wave"]
    T = w["samples"].shape[0] / synth.FS
    c["head"] = farend_mask(w["vpres"], 0.0, c["quiet"] / synth.FS)
    c["tail"] = farend_mask(w["vpres"], T - TAIL_S, T)
    return c


def storm_clips(points: int, seed: int) -> tuple[list[dict], list[dict]]:
    fams, rejected = fm.load_families(STORM_FILES, render.feeder)
    rng = np.random.default_rng(seed)
    clips, skipped = [], [{"family": r["name"], "why": r["why"]} for r in rejected]
    for fam in fams:
        if fam.get("expect") != "none":
            continue
        for _ in range(points):
            sc = fm.decode(fam, rng.random(len(fam["params"])))
            try:
                sc, wave = render.run(sc)
            except Exception as e:      # a point the scenario validator refuses
                skipped.append({"id": sc["id"], "why": f"{type(e).__name__}: {e}"})
                continue
            q = quiet_len(wave, min(e["t"] for e in sc["events"]))
            if not q:
                skipped.append({"id": sc["id"], "why": "event too early for a quiet head"})
                continue
            clips.append(with_masks({"id": sc["id"], "kind": "storm:" + fam["name"], "wave": wave, "quiet": q}))
    return clips, skipped


def start_state(clips: list[dict]) -> list[int]:
    """The far-end picture of a feeder in normal service: the commonest clip head."""
    heads = [tuple(c["head"]) for c in clips]
    return list(max(set(heads), key=heads.count))


def write_library(path: str, clips: list[dict], start: list[int]) -> dict:
    kinds = sorted({c["kind"] for c in clips})
    w0 = clips[0]["wave"]
    phases = list(w0["farend_phases"])
    vthr = [float(v) for v in w0["farend_vthr"]]
    nn = len(phases)
    for c in clips:
        if list(c["wave"]["farend_phases"]) != phases:
            raise ValueError(f"{c['id']}: far-end set-up differs from the first clip")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    h = hashlib.sha256()
    with open(path, "wb") as fh:
        def put(b: bytes):
            fh.write(b)
            h.update(b)
        put(b"MSK1" + struct.pack("<II", len(clips), len(kinds)))
        for k in kinds:
            put(k.encode()[:47].ljust(48, b"\0"))
        put(struct.pack("<B4B3x4f4B", nn, *(phases + [0] * (4 - nn)), *(vthr + [0.0] * (4 - nn)), *start))
        for c in clips:
            x = np.ascontiguousarray(c["wave"]["samples"], dtype="<i4")
            vp = c["wave"]["vpres"]
            put(struct.pack("<IIII", kinds.index(c["kind"]), x.shape[0], c["quiet"], len(vp)))
            put(c["id"].encode()[:47].ljust(48, b"\0"))
            put(struct.pack("<4B4B", *c["head"], *c["tail"]))
            put(x.tobytes())
            for (t, node, present, rms) in vp:
                put(struct.pack("<QBB2x3i", int(round(t * 1e9)), node, present, *[int(r) for r in rms]))
    return {"kinds": kinds, "sha256_16": h.hexdigest()[:16], "bytes": os.path.getsize(path),
            "farend_phases": phases, "farend_vthr": vthr}


def steady_pu(c: dict, pick51: float, pick51n: float) -> tuple[float, float]:
    """The clip's steady load before its event (the stretch the soak loops between clips), per unit of
    the 51 pickup (highest phase RMS) and of the 51N pickup (residual RMS)."""
    x = c["wave"]["samples"][:c["quiet"], :3].astype(np.float64) * 0.001
    ph = float(np.sqrt((x ** 2).mean(axis=0)).max())
    res = float(np.sqrt((x.sum(axis=1) ** 2).mean()))
    return round(ph / pick51, 3), round(res / pick51n, 3)


def overload_trip(t: dict, pu: dict) -> bool:
    """A 51 or 51N trip on a clip whose steady load is at or above that element's pickup: held in the
    soak's quiet stretch for tens of seconds, that is an overload, and timing out is what the element is set to do."""
    p51, p51n = pu.get(t["clip"], (0.0, 0.0))
    return (t["cause"] == "oc51" and p51 >= 1.0) or (t["cause"] == "oc51n" and p51n >= 1.0)


def by_cause(runs: list[dict], keep=lambda t: True) -> dict:
    out: dict[str, int] = {}
    for r in runs:
        for t in r["trip_list"]:
            if keep(t):
                out[t["cause"]] = out.get(t["cause"], 0) + 1
    return dict(sorted(out.items()))


def summarise(runs: list[dict], hours: float, pu: dict | None = None) -> dict:
    pu = pu or {}
    false = lambda t: not overload_trip(t, pu)  # noqa: E731
    kinds: dict[str, dict] = {}
    for r in runs:
        for k, v in r["clips"].items():
            s = kinds.setdefault(k, {"played": 0, "no_trip_verdicts": 0, "closest_margin": None, "trips": 0})
            s["played"] += v["played"]
            s["no_trip_verdicts"] += v["no_trip_verdicts"]
            if v["closest_margin"] is not None and (s["closest_margin"] is None or v["closest_margin"] > s["closest_margin"]):
                s["closest_margin"] = v["closest_margin"]
        for t in r["trip_list"]:
            kinds.setdefault(t["kind"], {"played": 0, "no_trip_verdicts": 0, "closest_margin": None, "trips": 0})
            kinds[t["kind"]]["trips"] += 1
    return {"feeders": len(runs), "hours_per_feeder": hours,
            "feeder_hours": round(sum(r["hours"] for r in runs), 3),
            "samples": sum(r["samples"] for r in runs), "clips_played": sum(r["seams"] for r in runs),
            "restorations": sum(r["restorations"] for r in runs),
            "events": sum(r["events"] for r in runs), "trips": sum(r["trips"] for r in runs),
            "trips_by_cause": by_cause(runs),
            "overload_trips": sum(overload_trip(t, pu) for r in runs for t in r["trip_list"]),
            "overload_clips": sorted(k for k, (a, b) in pu.items() if a >= 1.0 or b >= 1.0),
            "false_trips": sum(false(t) for r in runs for t in r["trip_list"]),
            "false_trips_by_cause": by_cause(runs, false),
            "false_trips_break_detector": sum(v for k, v in by_cause(runs).items() if k.startswith("break")),
            "false_trips_near_seam": sum(t["near_seam"] for r in runs for t in r["trip_list"] if false(t)),
            "false_trips_in_quiet": sum(t["in_quiet"] for r in runs for t in r["trip_list"] if false(t)),
            "rss_growth_kb_max": max(r["rss_kb_after"] - r["rss_kb_before"] for r in runs),
            "engine_ns_per_sample_mean": round(sum(r["engine_ns_per_sample"] * r["samples"] for r in runs)
                                               / max(1, sum(r["samples"] for r in runs)), 1),
            "engine_worst_ms_per_signal_second": max(r["engine_worst_ms_per_signal_second"] for r in runs),
            "by_kind": kinds}


def report(lib: dict, summ: dict, runs: list[dict], args) -> str:
    L = ["# Detector soak (host)", "",
         f"{summ['feeders']} feeders x {args.hours:g} h each ({summ['feeder_hours']:g} feeder-hours), "
         f"{lib['n_clips']} clips ({len(lib['kinds'])} kinds), a quiet stretch with mean {args.gap:g} s between clips. "
         "No clip is a broken conductor or a fault. Settings: dev-tuned, IEEE 13. "
         "Produced by `host/eval/soak.py`; per-feeder output in `F<n>.json`, the clip list in `library.json`.", "",
         f"- clips played: {summ['clips_played']} ({summ['restorations']} of them brought a dead far-end "
         "section back at the seam)",
         f"- detector events opened: {summ['events']}",
         f"- trips: {summ['trips']}; of them overload trips (below): {summ['overload_trips']}",
         f"- false trips: {summ['false_trips']} ({summ['false_trips_near_seam']} within 200 ms of a clip seam, "
         f"{summ['false_trips_in_quiet']} in a quiet stretch); by the break detector: "
         f"{summ['false_trips_break_detector']}; by cause: "
         + (", ".join(f"{k} {v}" for k, v in summ["false_trips_by_cause"].items()) or "none"),
         f"- resident memory growth over the run, worst feeder: {summ['rss_growth_kb_max']} kB",
         f"- engine time per sample on this host: {summ['engine_ns_per_sample_mean']} ns mean; "
         f"worst second of signal took {summ['engine_worst_ms_per_signal_second']} ms of engine time "
         "(a host measurement, not a real-time claim)", "",
         "| kind | played | no-trip verdicts | closest margin to a trip | trips |", "|---|---|---|---|---|"]
    for k, v in sorted(summ["by_kind"].items()):
        cm = "–" if v["closest_margin"] is None else f"{v['closest_margin']:.4f}"
        L.append(f"| {k} | {v['played']} | {v['no_trip_verdicts']} | {cm} | {v['trips']} |")
    L += ["", "Closest margin is the largest margin the detector reported on a no-trip verdict of that kind (the "
          "soak tool keeps the maximum). How a margin is computed, and its sign, depends on the method that "
          "decided (docs/DETECTOR.md, each method's section); it is reported as recorded, not as a pass mark. A seam is where one clip ends and the next quiet stretch "
          "begins: the wave steps to another load, frequency and phase at once, which no real feeder does; "
          "a trip there is still counted."]
    if lib["unreachable"]:
        L += ["", f"{len(lib['unreachable'])} clips are never played: their quiet head starts with a far-end "
              "section dead and no clip in the library leaves that section dead, so reaching them would take a seam "
              "that kills a section, which looks like a break: " + ", ".join(lib["unreachable"]) + "."]
    if summ["overload_clips"]:
        pu = {c["id"]: (c["steady_51_pu"], c["steady_51n_pu"]) for c in lib["clips"]}
        L += ["", "Overload trips. The soak loops each clip's steady load before its event for the quiet stretch "
              f"between clips (mean {args.gap:g} s), far longer than the clip itself. {len(summ['overload_clips'])} of "
              f"the {lib['n_clips']} clips carry a steady load at or above the pickup of the 51 or 51N element from the "
              "setting study (1.2 x peak load); held that long it is an overload, and the inverse-time element "
              "timing out is what it is set to do. A 51 or 51N trip on such a clip is counted as an overload trip, "
              "not a false trip. The clips, with steady load per unit of the 51 and 51N pickups:", ""]
        L += [f"- `{k}`: 51 {pu[k][0]:.3f}, 51N {pu[k][1]:.3f}" for k in summ["overload_clips"]]
        L += ["", "These are the same kind of case as the published known-failing storm cases R009 to R012 "
              "(the 51 element timing out on a heavy load at the setting-study pickup); the settings are left as "
              "they are."]
    if summ["trips"]:
        tally: dict[tuple, int] = {}
        pu_all = {c["id"]: (c["steady_51_pu"], c["steady_51n_pu"]) for c in lib["clips"]}
        for r in runs:
            for t in r["trip_list"]:
                k = (t["clip"], t["kind"], t["cause"], overload_trip(t, pu_all))
                tally[k] = tally.get(k, 0) + 1
        L += ["", "## Trips by clip", "", "| clip | kind | cause | overload trip | trips |", "|---|---|---|---|---|"]
        for (clip, kind, cause, ov), n in sorted(tally.items(), key=lambda kv: -kv[1]):
            L.append(f"| {clip} | {kind} | {cause} | {'yes' if ov else 'no'} | {n} |")
    return "\n".join(L) + "\n"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--hours", type=float, default=24.0)
    ap.add_argument("--feeders", type=int, default=8)
    ap.add_argument("--gap", type=float, default=30.0, help="mean quiet time between clips, s")
    ap.add_argument("--storm-points", type=int, default=10, help="random points per no-trip storm family")
    ap.add_argument("--seed", type=int, default=11)
    ap.add_argument("--workers", type=int, default=min(8, os.cpu_count() or 1))
    ap.add_argument("--out", default=os.path.join(ROOT, "evidence", "soak"))
    ap.add_argument("--lib", default=os.path.join(ROOT, "build", "soak", "library.msk"))
    ap.add_argument("--report-only", action="store_true",
                    help="rewrite summary.json and RESULTS.md from the library.json and F<n>.json in --out")
    a = ap.parse_args(argv)
    if a.report_only:
        lib = json.load(open(os.path.join(a.out, "library.json")))
        old = json.load(open(os.path.join(a.out, "summary.json")))
        runs = [json.load(open(os.path.join(a.out, f"F{k + 1}.json"))) for k in range(old["feeders"])]
        a.hours, a.gap = old["hours_per_feeder"], old["gap_s"]
        pu = {c["id"]: (c["steady_51_pu"], c["steady_51n_pu"]) for c in lib["clips"]}
        summ = summarise(runs, a.hours, pu)
        summ.update({k: old[k] for k in ("platform", "gap_s", "seed", "library_sha256_16", "n_clips", "note")})
        with open(os.path.join(a.out, "summary.json"), "w") as fh:
            json.dump(summ, fh, indent=1)
            fh.write("\n")
        with open(os.path.join(a.out, "RESULTS.md"), "w") as fh:
            fh.write(report(lib, summ, runs, a))
        return 0

    dclips, dskip = dev_clips()
    sclips, sskip = storm_clips(a.storm_points, a.seed)
    clips = dclips + sclips
    start = start_state(clips)
    reach = reachable(clips, start)
    st = settings.settings_for(FEEDER, "full")
    pu = {c["id"]: steady_pu(c, st["oc51_pickup_a"], st["oc51n_pickup_a"]) for c in clips}
    lib = write_library(a.lib, clips, start)
    lib.update(n_clips=len(clips), skipped=dskip + sskip, storm_files=[os.path.relpath(p, ROOT) for p in STORM_FILES],
               start_farend=start, unreachable=[c["id"] for i, c in enumerate(clips) if i not in reach],
               clips=[{"id": c["id"], "kind": c["kind"], "samples": int(c["wave"]["samples"].shape[0]),
                       "quiet": c["quiet"], "farend_head": c["head"], "farend_tail": c["tail"],
                       "steady_51_pu": pu[c["id"]][0], "steady_51n_pu": pu[c["id"]][1]} for c in clips])
    conf = os.path.join(os.path.dirname(a.lib), "settings.conf")
    with open(conf, "w") as fh:
        fh.write(settings.to_conf(settings.settings_for(FEEDER, "full"), "detector soak"))

    def one(k: int) -> dict:
        p = subprocess.run([os.path.join(BIN_HOST, "soak"), a.lib, conf, str(a.hours), str(a.seed * 100 + k + 1),
                            str(a.gap)], capture_output=True, text=True, check=True)
        return json.loads(p.stdout)

    with ThreadPoolExecutor(a.workers) as ex:
        runs = list(ex.map(one, range(a.feeders)))
    summ = summarise(runs, a.hours, pu)
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.out, "library.json"), "w") as fh:
        json.dump(lib, fh, indent=1)
        fh.write("\n")
    for k, r in enumerate(runs):
        with open(os.path.join(a.out, f"F{k + 1}.json"), "w") as fh:
            json.dump(r, fh, indent=1)
            fh.write("\n")
    summ.update(platform="host", gap_s=a.gap, seed=a.seed, library_sha256_16=lib["sha256_16"],
                n_clips=lib["n_clips"], note="Detector engine only, on a Linux development host. No clip is a break or a fault. "
                "A 51/51N trip on a clip whose steady load is at or above that element's pickup is counted as an "
                "overload trip; every other trip is false. Engine time is a host measurement, not a real-time claim.")
    with open(os.path.join(a.out, "summary.json"), "w") as fh:
        json.dump(summ, fh, indent=1)
        fh.write("\n")
    with open(os.path.join(a.out, "RESULTS.md"), "w") as fh:
        fh.write(report(lib, summ, runs, a))
    print(f"{summ['feeder_hours']:g} feeder-hours, {summ['clips_played']} clips, {summ['events']} events, "
          f"{summ['false_trips']} false trips, {summ['overload_trips']} overload trips, worst memory growth {summ['rss_growth_kb_max']} kB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
