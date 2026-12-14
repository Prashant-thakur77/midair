"""Deterministic shrinker: the smallest, simplest scenario that still fools the relay the same way.

Passes, repeated until a whole round changes nothing (or the budget runs out):
  1. delete events, last first (a break is kept when the failure is about a break);
  2. move each number to its plain default (load 1.0, 50 Hz, the scenario
     language's defaults), else halfway there by bisection;
  3. round each number to 1, then 2, then 3 significant figures;
  4. shorten the record to whole seconds;
  5. seed 0.
A step is kept only if the scenario is still valid and gives the same wrong
outcome. Steps run in a fixed order with no randomness, so the same input
always shrinks to the same output.
"""
from __future__ import annotations

import copy
import math

from host.sim import scenario as scn

PLAIN = {"load_scale": 1.0, "f_hz": 50.0, "height_m": 9.0, "pf": 0.9, "lr_mult": 6.0, "accel_s": 1.5,
         "pf_lr": 0.3, "r_ohm": 1.0, "clear_cycles": 3.0, "mult": 2.0, "decay_s": 3.0}
NUMERIC = ("kw_frac", "pf", "hp", "lr_mult", "accel_s", "pf_lr", "kvar", "r_ohm", "clear_cycles", "mult",
           "decay_s", "height_m")
BISECT_STEPS = 5


def _sig(x: float, n: int) -> float:
    if x == 0 or not math.isfinite(x):
        return x
    return round(x, n - 1 - int(math.floor(math.log10(abs(x)))))


def shrink(sc: dict, still_fools, budget: int = 400) -> tuple[dict, dict]:
    """still_fools(scenario) -> bool. sc must already fool. Returns (shrunk, stats)."""
    best = copy.deepcopy(sc)
    stats = {"evals": 0, "kept": 0}

    def ok(cand: dict) -> bool:
        if stats["evals"] >= budget:
            return False
        stats["evals"] += 1
        if still_fools(cand):
            stats["kept"] += 1
            return True
        return False

    def try_value(getter, setter, target):
        nonlocal best
        cur = getter(best)
        if cur == target:
            return
        cand = copy.deepcopy(best)
        setter(cand, target)
        if ok(cand):
            best = cand
            return
        lo, hi = cur, target          # lo still fools, hi does not
        for _ in range(BISECT_STEPS):
            mid = _sig((lo + hi) / 2.0, 6)
            if mid in (lo, hi):
                break
            cand = copy.deepcopy(best)
            setter(cand, mid)
            if ok(cand):
                best, lo = cand, mid
            else:
                hi = mid

    def try_round(getter, setter):
        nonlocal best
        cur = getter(best)
        for n in (1, 2, 3):
            r = _sig(cur, n)
            if r == cur:
                return
            cand = copy.deepcopy(best)
            setter(cand, r)
            if ok(cand):
                best = cand
                return

    def top(k):
        return (lambda s: s[k]), (lambda s, v: s.__setitem__(k, v))

    def evf(i, k):
        return (lambda s: s["events"][i][k]), (lambda s, v: s["events"][i].__setitem__(k, v))

    keep_break = scn.expected(sc) == "break"
    while stats["evals"] < budget:
        before = copy.deepcopy(best)
        # 1. delete events
        for i in range(len(best["events"]) - 1, -1, -1):
            if len(best["events"]) == 1:
                break
            if keep_break and best["events"][i]["kind"] == "break":
                continue
            cand = copy.deepcopy(best)
            del cand["events"][i]
            if ok(cand):
                best = cand
        # 2. plain values, 3. rounding
        for k in ("load_scale", "f_hz"):
            g, s = top(k)
            try_value(g, s, PLAIN[k])
            try_round(g, s)
        for i in range(len(best["events"])):
            for k in NUMERIC:
                if k not in best["events"][i]:
                    continue
                g, s = evf(i, k)
                if k in PLAIN:
                    try_value(g, s, PLAIN[k])
                try_round(g, s)
            g, s = evf(i, "t")
            try_round(g, s)
        # 4. whole-second record
        need = max(e["t"] for e in best["events"]) + 0.2
        for e in best["events"]:
            if e["kind"] == "break":
                from host.storm.family import AFTER_LAND_S
                from host.sim.feeders import free_fall_s
                need = max(need, e["t"] + free_fall_s(e.get("height_m", 9.0)) + AFTER_LAND_S)
        for dur in sorted({float(math.ceil(need)), float(math.ceil(best["duration_s"]))}):
            if dur < best["duration_s"] and dur >= need:
                cand = copy.deepcopy(best)
                cand["duration_s"] = dur
                if ok(cand):
                    best = cand
                    break
        # 5. seed 0
        if best["seed"] != 0:
            cand = copy.deepcopy(best)
            cand["seed"] = 0
            if ok(cand):
                best = cand
        if best == before:
            break
    best["events"] = sorted(best["events"], key=lambda e: e["t"])
    return best, stats
