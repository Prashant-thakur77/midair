"""Labeller samples: the relay's own feature vector at the verdict that matters.

For each scenario the detection library (the code feederd runs) replays the
samples in MIDAIR full mode; the feature vector is taken at the trip if the
relay tripped, else at the first event's verdict (the same moments feederd
publishes them for the labeller). A scenario in which the relay saw no event
gives no sample: the labeller only names events the relay saw.

Targets: the event class, and for breaks the fraction of the broken phase's
station current that the break removed ("lost fraction"), which crewd turns
into likely spans with the feeder's own load map.
"""
from __future__ import annotations

import multiprocessing as mp
import os

import numpy as np

from host import mdetect
from host.eval.settings import settings_for

CLASSES = ["break", "load_change", "fuse", "motor_start", "capacitor", "der_trip", "other"]
KIND_CLASS = {"break": 0, "load_step": 1, "fuse_blow": 2, "motor_start": 3, "cap_switch": 4, "der_trip": 5,
              "cold_load": 6, "fault_main": 6}


def label(sc: dict) -> int:
    kinds = [e["kind"] for e in sc["events"]]
    if "break" in kinds:
        return 0
    return KIND_CLASS[sorted(sc["events"], key=lambda e: e["t"])[0]["kind"]]


def sample(sc: dict, out: dict, tuned: dict | None = None) -> dict | None:
    s = settings_for(sc["feeder"], "full", tuned)
    res = mdetect.replay(s, out["samples"], out["vpres"], out["farend_phases"], out["farend_vthr"])
    if res["features"] is None:
        return None
    cls = label(sc)
    lost = float("nan")
    tr = out["truth"]
    if cls == 0 and tr.get("i_pre_a", 0) > 1e-6:
        lost = float(np.clip(tr["i_drop_a"] / tr["i_pre_a"], 0.0, 1.0))
    return {"id": sc["id"], "feeder": sc["feeder"], "x": np.array(res["features"], dtype=np.float32),
            "y": cls, "lost": lost, "trip": res["trip"]["trip"],
            "span": tr.get("span") if cls == 0 else None, "phase": tr.get("phase") if cls == 0 else None}


def _from_path(args):
    path, tuned = args
    from host.eval.runner import load_wave
    sc, out = load_wave(path)
    return sample(sc, out, tuned)


def _from_scenario(args):
    sc, tuned = args
    from host.sim import render
    try:
        scv, out = render.run(sc)
    except RuntimeError:          # a circuit with no power-flow solution: no sample
        return None
    return sample(scv, out, tuned)


def _map(fn, items, workers=None):
    with mp.get_context("fork").Pool(workers or max(1, min(16, os.cpu_count() or 1))) as pool:
        return pool.map(fn, items, chunksize=4)


def from_paths(paths: list[str], tuned: dict | None = None) -> list[dict]:
    return [r for r in _map(_from_path, [(p, tuned) for p in paths]) if r is not None]


def from_scenarios(scs: list[dict], tuned: dict | None = None) -> list[dict]:
    return [r for r in _map(_from_scenario, [(s, tuned) for s in scs]) if r is not None]


def extra_dev_feeder(n_nonbreak: int, break_reps: int, seed: int) -> list[dict]:
    """More IEEE 13 (dev feeder) scenarios from the dataset generator with
    their own seed, so the labeller sees more than the dev split's 438."""
    from host.sim.dataset import break_scenarios, nonbreak_scenarios
    from host.sim.render import feeder
    f = feeder("ieee13")
    rng = np.random.default_rng(seed)
    return break_scenarios(f, break_reps, rng, "train") + nonbreak_scenarios(f, n_nonbreak, rng, "train")


def stack(samples: list[dict]):
    X = np.stack([s["x"] for s in samples]).astype(np.float32)
    y = np.array([s["y"] for s in samples], dtype=np.int64)
    r = np.array([s["lost"] for s in samples], dtype=np.float32)
    return X, y, r
