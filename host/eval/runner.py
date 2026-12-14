"""Run scenarios through the relay engine (the C library via ctypes) in parallel.

Rendered waveforms are cached next to the split as .npz files keyed on the
scenario text and the simulator source, so a change to either re-renders.
"""
from __future__ import annotations

import glob
import hashlib
import json
import multiprocessing as mp
import os

import numpy as np

from host import mdetect
from host.eval import metrics
from host.eval.settings import settings_for
from host.sim import render
from host.sim import scenario as scn

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
_SIM_HASH = None


def sim_hash() -> str:
    global _SIM_HASH
    if _SIM_HASH is None:
        h = hashlib.sha256()
        for p in sorted(glob.glob(os.path.join(ROOT, "host", "sim", "*.py"))):
            with open(p, "rb") as fh:
                h.update(fh.read())
        _SIM_HASH = h.hexdigest()[:16]
    return _SIM_HASH


def wave_path(scen_path: str) -> str:
    d = os.path.join(os.path.dirname(os.path.dirname(scen_path)), "waves")
    return os.path.join(d, os.path.basename(scen_path).replace(".json", ".npz"))


def load_wave(scen_path: str) -> tuple[dict, dict]:
    """Return (validated scenario, synth output), rendering on a cache miss."""
    with open(scen_path, "rb") as fh:
        raw = fh.read()
    key = hashlib.sha256(raw + sim_hash().encode()).hexdigest()
    wp = wave_path(scen_path)
    if os.path.exists(wp):
        try:
            z = np.load(wp, allow_pickle=False)
            if str(z["key"]) == key:
                meta = json.loads(str(z["meta"]))
                vp = z["vpres"]
                vpres = [(float(r[0]), int(r[1]), int(r[2]), [int(r[3]), int(r[4]), int(r[5])]) for r in vp]
                out = {"samples": z["samples"], "vpres": vpres, "truth": meta["truth"],
                       "farend_phases": meta["farend_phases"], "farend_vthr": meta["farend_vthr"]}
                return meta["scenario"], out
        except (OSError, KeyError, ValueError):
            pass
    sc, out = render.run(json.loads(raw))
    os.makedirs(os.path.dirname(wp), exist_ok=True)
    vp = np.array([[t, n, p, r[0], r[1], r[2]] for (t, n, p, r) in out["vpres"]], dtype=np.float64).reshape(-1, 6)
    meta = {"scenario": sc, "truth": _jsonable(out["truth"]), "farend_phases": out["farend_phases"],
            "farend_vthr": out["farend_vthr"]}
    tmp = wp + ".tmp.npz"
    np.savez(tmp, samples=out["samples"], vpres=vp, meta=json.dumps(meta), key=key)
    os.replace(tmp, wp)
    return sc, out


def _jsonable(d):
    if isinstance(d, dict):
        return {k: _jsonable(v) for k, v in d.items()}
    if isinstance(d, (list, tuple)):
        return [_jsonable(v) for v in d]
    if isinstance(d, (np.integer,)):
        return int(d)
    if isinstance(d, (np.floating,)):
        return float(d)
    return d


def run_one(args) -> list[dict]:
    path, modes, tuned, extra, want_features = args
    sc, out = load_wave(path)
    rows = []
    for mode in modes:
        s = settings_for(sc["feeder"], mode, tuned, extra)
        res = mdetect.replay(s, out["samples"], out["vpres"], out["farend_phases"], out["farend_vthr"])
        row = metrics.score(sc, out["truth"], res, mode)
        if want_features:
            row["features"] = res["features"]
        rows.append(row)
    return rows


_pool = None


def pool(workers: int | None = None):
    global _pool
    if _pool is None:
        ctx = mp.get_context("fork")
        _pool = ctx.Pool(workers or max(1, min(16, os.cpu_count() or 1)))
    return _pool


def evaluate(paths: list[str], modes: list[str], tuned: dict | None = None, extra: dict | None = None,
             features: bool = False, workers: int | None = None) -> list[dict]:
    tasks = [(p, modes, tuned, extra, features) for p in paths]
    if workers == 1:
        res = [run_one(t) for t in tasks]
    else:
        res = pool(workers).map(run_one, tasks, chunksize=4)
    return [r for rs in res for r in rs]


def split_paths(split: str) -> list[str]:
    from host.sim.dataset import split_dir
    d = split_dir(split)
    return sorted(os.path.join(d, n) for n in os.listdir(d) if n.endswith(".json"))
