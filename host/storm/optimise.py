"""CMA-ES over a family's parameters, minimising the relay's decision margin.

Each generation's points are judged in parallel worker processes. The search
stops when it has collected `max_found` distinct fooling points or spent its
evaluation budget. Everything is seeded, so a run is repeatable.
"""
from __future__ import annotations

import multiprocessing as mp
import os

import numpy as np
from cmaes import CMA

from host.storm import family as fm
from host.storm.judge import judge_safe

_pool = None


def pool(workers: int | None = None):
    global _pool
    if _pool is None:
        _pool = mp.get_context("fork").Pool(workers or max(1, min(16, os.cpu_count() or 1)))
    return _pool


def close_pool():
    global _pool
    if _pool is not None:
        _pool.close()
        _pool.join()
        _pool = None


def judge_many(scenarios: list[dict], workers: int | None = None) -> list[dict]:
    if workers == 1:
        return [judge_safe(s) for s in scenarios]
    return pool(workers).map(judge_safe, scenarios, chunksize=1)


def search(fam: dict, budget: int = 160, max_found: int = 3, seed: int = 0, sigma: float = 0.3,
           workers: int | None = None, log=None) -> dict:
    """Search one validated family. Returns the trace and the fooling points."""
    d = len(fam["params"])
    lo = np.zeros(d)
    hi = np.ones(d)
    mean = np.array(fam.get("start", [0.5] * d), dtype=float)
    if d == 1:
        # CMA needs two dimensions; a dummy coordinate that nothing reads
        lo, hi, mean = np.zeros(2), np.ones(2), np.array([mean[0], 0.5])
    opt = CMA(mean=mean, sigma=sigma, bounds=np.stack([lo, hi], axis=1), seed=seed,
              population_size=max(8, 4 + int(3 * np.log(max(d, 2)))))
    evals, best, found, trace = 0, None, [], []
    keys = set()
    while evals < budget and len(found) < max_found:
        xs = [opt.ask() for _ in range(opt.population_size)]
        scs = [fm.decode(fam, x[:d]) for x in xs]
        res = judge_many(scs, workers)
        evals += len(xs)
        tell = []
        for x, sc, r in zip(xs, scs, res):
            tell.append((x, float(r["margin"])))
            if best is None or r["margin"] < best["margin"]:
                best = {"u": x[:d].tolist(), "margin": r["margin"], "outcome": r["outcome"], "scenario": sc}
            if r["fooled"]:
                k = fm.point_key(sc)
                if k not in keys:
                    keys.add(k)
                    found.append({"u": x[:d].tolist(), "scenario": sc, "outcome": r["outcome"],
                                  "margin": r["margin"], "row": r.get("row")})
        opt.tell(tell)
        gen_best = min(m for _, m in tell)
        trace.append({"evals": evals, "best": gen_best})
        if log:
            log(f"  {fam['name']}: {evals} evaluations, best margin {gen_best:+.3f}, fooled {len(found)}")
        if opt.should_stop():
            break
    return {"family": fam["name"], "evals": evals, "best": best, "found": found[:max_found], "trace": trace}
