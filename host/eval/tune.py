"""Tune detector parameters on the dev split (IEEE 13) only.

Every method gets the same false-trip budget on dev (default 0 false trips
on the 342 dev non-break events) and is tuned to catch as many dev breaks as
it can inside that budget: MIDAIR full, MIDAIR single-ended, and the I2/I1
baseline. The 51/51N baseline uses the setting study only.

The held-out guard is installed first: this process cannot open data/heldout.

Usage: python -m host.eval.tune [--evals N] [--budget K] [--out host/eval/tuned.json]
"""
from __future__ import annotations

import argparse
import json
import math
import os
import time

import numpy as np

from host.sim import guard

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

# name, lo, hi, kind ('f' float, 'i' integer, 'l' log-float)
COMMON = [
    ("ev_di_frac", 0.01, 0.15, "l"), ("ev_di_min_pu", 0.0005, 0.02, "l"), ("ev_burst", 2.0, 30.0, "l"),
    ("drop_frac", 0.01, 0.3, "l"), ("drop_min_pu", 0.0005, 0.03, "l"),
    ("fd_frac", 0.2, 3.0, "l"), ("fd_min_pu", 0.02, 0.5, "l"),
    ("settle_ms", 20, 45, "i"), ("decide_window_ms", 40, 120, "i"),
    ("hif_i3_min_pu", 0.0005, 0.02, "l"), ("hif_var_min", 0.02, 0.6, "l"),
    ("hif_window_cycles", 6, 32, "i"), ("hif_confirm_cycles", 3, 30, "i"), ("hif_block_ms", 200, 4000, "i"),
]
SINGLE = [("single_w0", -3, 6, "f"), ("single_w1", -3, 6, "f"), ("single_w2", -6, 3, "f"),
          ("single_w3", -3, 6, "f"), ("single_w4", -3, 3, "f"), ("single_w5", -4, 4, "f")]
BC46 = [("bc46_ratio", 0.05, 0.6, "l"), ("bc46_delay_ms", 20, 5000, "i"), ("bc46_i1_min_pu", 0.005, 0.3, "l")]


def decode(spec, z):
    out = {}
    for (name, lo, hi, kind), u in zip(spec, z):
        u = min(1.0, max(0.0, float(u)))
        if kind == "l":
            v = math.exp(math.log(lo) + u * (math.log(hi) - math.log(lo)))
        else:
            v = lo + u * (hi - lo)
        if kind == "i":
            v = int(round(v))
        out[name] = v
    return out


def encode(spec, vals):
    z = []
    for name, lo, hi, kind in spec:
        v = vals.get(name, (lo + hi) / 2)
        if kind == "l":
            u = (math.log(v) - math.log(lo)) / (math.log(hi) - math.log(lo))
        else:
            u = (v - lo) / (hi - lo)
        z.append(min(1.0, max(0.0, u)))
    return np.array(z)


class Objective:
    def __init__(self, paths, mode, budget, base_tuned, w_ground=0.3):
        self.paths, self.mode, self.budget = paths, mode, budget
        self.base, self.w_ground = base_tuned, w_ground
        self.n = 0

    def run(self, section_vals: dict) -> tuple[float, dict]:
        from host.eval import metrics, runner
        tuned = json.loads(json.dumps(self.base))
        tuned.setdefault(self.mode, {}).update(section_vals)
        rows = runner.evaluate(self.paths, [self.mode], tuned)
        s = next(iter(metrics.summarize(rows).values()))
        over = max(0, s["false_trips"] - self.budget)
        early = s["early_trip"]
        score = s["air"] + self.w_ground * s["ground"] - 1000.0 * over - 1000.0 * early   # the budget is hard
        self.n += 1
        return score, s


def cma_search(obj: Objective, spec, start: dict, evals: int, seed: int, log):
    from cmaes import CMA
    x0 = encode(spec, start)
    opt = CMA(mean=x0, sigma=0.2, bounds=np.array([[0.0, 1.0]] * len(spec)), seed=seed,
              population_size=max(8, 4 + int(3 * math.log(len(spec)))))
    best_score, best_s = obj.run(decode(spec, x0))
    best = decode(spec, x0)
    log(f"  start score={best_score:.2f} {short(best_s)}")
    done = 1
    while done < evals:
        sols = []
        for _ in range(opt.population_size):
            z = opt.ask()
            sc, s = obj.run(decode(spec, z))
            done += 1
            sols.append((z, -sc))
            # ties keep the earlier (more central) point
            if sc > best_score + 1e-9:
                best_score, best, best_s = sc, decode(spec, z), s
                log(f"  [{done}] score={sc:.2f} {short(s)}")
        opt.tell(sols)
    return best, best_score, best_s


def short(s):
    return (f"air={s['air']} ground={s['ground']} missed={s['missed']} false={s['false_trips']} "
            f"early={s['early_trip']} p50={s['decision_ms_p50']}")


FAULT_RISE_GRID = [0.02, 0.05, 0.1, 0.15, 0.2, 0.3, 0.5]


def fault_rise_stage(tuned: dict, paths: list[str], budget: int, log):
    """Stage 5: the far-end method's cleared-fault rule (fault_rise_pu, per
    unit of peak load current). Scored on dev under the same hard false-trip
    budget, then by the storm-maker's regressions (dev feeder only) that pass;
    ties keep the smaller value."""
    from host.storm import regress
    from host.storm.judge import judge
    log("stage 5: far-end cleared-fault rule (dev + storm regressions)")
    obj = Objective(paths, "full", budget, {"common": tuned["common"], "full": {}})
    base_full = {k: v for k, v in tuned.get("full", {}).items() if k != "fault_rise_pu"}
    regs = regress.existing()
    best = None
    for v in FAULT_RISE_GRID:
        vals = dict(base_full, fault_rise_pu=v)
        sc, s = obj.run(vals)
        t = {"common": tuned["common"], "full": vals}
        passed = sum(not judge(r["scenario"], t)["fooled"] for r in regs)
        log(f"  fault_rise_pu {v}: score={sc:.2f} regressions passing {passed}/{len(regs)} {short(s)}")
        key = (sc, passed)
        if best is None or key > best[0]:
            best = (key, v)
    tuned["full"] = dict(base_full, fault_rise_pu=best[1])
    log(f"  chosen fault_rise_pu {best[1]}")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--evals", type=int, default=160)
    ap.add_argument("--budget", type=int, default=0)
    ap.add_argument("--out", default=os.path.join(ROOT, "host", "eval", "tuned.json"))
    ap.add_argument("--log", default=os.path.join(ROOT, "evidence", "dev", "tune.log"))
    ap.add_argument("--only-fault-rise", action="store_true",
                    help="keep the tuned settings and run stage 5 only (log appended)")
    a = ap.parse_args(argv)
    guard.enter_tuning("host.eval.tune")
    from host.eval import runner
    from host.eval.settings import load_tuned

    os.makedirs(os.path.dirname(a.log), exist_ok=True)
    logf = open(a.log, "a" if a.only_fault_rise else "w")

    def log(msg):
        print(msg, flush=True)
        logf.write(msg + "\n")
        logf.flush()

    paths = runner.split_paths("dev")
    log(f"tuning on dev only: {len(paths)} scenarios, false-trip budget {a.budget}, {a.evals} evaluations per stage")
    t0 = time.time()
    tuned = load_tuned()
    tuned.setdefault("common", {})
    if a.only_fault_rise:
        fault_rise_stage(tuned, paths, a.budget, log)
        with open(a.out, "w") as fh:
            json.dump(tuned, fh, indent=1, sort_keys=True)
            fh.write("\n")
        log(f"wrote {a.out} in {time.time() - t0:.0f} s")
        return 0

    # 1. MIDAIR full: event, drop, fault-detector and second-layer parameters
    log("stage 1: MIDAIR full (common parameters)")
    obj = Objective(paths, "full", a.budget, {"common": {}, "full": {}})
    start = dict(tuned.get("common", {}))
    best, sc, s = cma_search(obj, COMMON, start, a.evals, 1, log)
    tuned["common"] = best
    tuned["full"] = {}
    log(f"  best {short(s)}")

    # 2. MIDAIR single-ended: score weights (threshold fixed at 1, bias weight free)
    log("stage 2: MIDAIR single-ended weights")
    obj = Objective(paths, "single", a.budget, {"common": tuned["common"], "single": {}})
    start = dict(tuned.get("single", {})) or {"single_w0": 1.0, "single_w1": 1.0, "single_w2": -1.0,
                                             "single_w3": 0.5, "single_w4": 0.0, "single_w5": 0.0}
    best, sc, s = cma_search(obj, SINGLE, start, a.evals, 2, log)
    tuned["single"] = best
    log(f"  best {short(s)}")

    # 3. full with a strict single-ended fallback for drops the far end cannot see
    log("stage 3: full-mode single-ended fallback threshold")
    obj = Objective(paths, "full", a.budget, {"common": tuned["common"], "full": {}})
    base_sc, base_s = obj.run({})
    best_fb, best_sc = {}, base_sc
    for thr in [1.0, 1.25, 1.5, 2.0, 2.5, 3.0, 4.0]:
        vals = dict(tuned["single"])
        vals.update({"full_single_fallback": 1, "single_full_threshold": thr})
        sc, s = obj.run(vals)
        log(f"  threshold {thr}: score={sc:.2f} {short(s)}")
        if sc > best_sc + 1e-9:
            best_sc, best_fb = sc, vals
    tuned["full"] = best_fb
    log(f"  chosen: {'fallback threshold ' + str(best_fb['single_full_threshold']) if best_fb else 'no fallback'}")

    # 4. baseline 2: I2/I1 element tuned to the same budget
    log("stage 4: baseline I2/I1 (46BC)")
    obj = Objective(paths, "base_46bc", a.budget, {"common": tuned["common"], "base_46bc": {}})
    best, sc, s = cma_search(obj, BC46, {"bc46_ratio": 0.25, "bc46_delay_ms": 500, "bc46_i1_min_pu": 0.05},
                             a.evals // 2, 4, log)
    tuned["base_46bc"] = best
    tuned["base_51"] = {}
    log(f"  best {short(s)}")

    fault_rise_stage(tuned, paths, a.budget, log)

    tuned["_note"] = (f"Tuned on the dev split only (IEEE 13, {len(paths)} scenarios) by host/eval/tune.py "
                      f"with a false-trip budget of {a.budget}. Amps parameters ending in _pu are per unit "
                      "of the feeder's peak load current from the setting study.")
    with open(a.out, "w") as fh:
        json.dump(tuned, fh, indent=1, sort_keys=True)
        fh.write("\n")
    log(f"wrote {a.out} in {time.time() - t0:.0f} s")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
