"""Recompute functions for every published claim.

Each entry maps a claim key to a function taking the repository root and
returning the exact text the documents must show. Functions read only files
under evidence/, which scripts write; nothing here is typed by hand.
"""
from __future__ import annotations

import json
import os
import re
from typing import Callable


def load_json(root: str, rel: str) -> dict:
    with open(os.path.join(root, "evidence", rel), encoding="utf-8") as f:
        return json.load(f)


def floor_to(v: float, digits: int = 1) -> str:
    """v cut (never rounded up) to the given number of decimals."""
    import math
    q = 10 ** digits
    return f"{math.floor(v * q + 1e-9) / q:.{digits}f}"


def pct(x: float, digits: int = 1) -> str:
    return floor_to(100.0 * x, digits) + "%"


REGISTRY: dict[str, Callable[[str], str]] = {}


def claim(key: str):
    def wrap(fn: Callable[[str], str]) -> Callable[[str], str]:
        REGISTRY[key] = fn
        return fn
    return wrap


def num(n: float) -> str:
    """Integers with thousands separators, as the documents print them."""
    return f"{int(n):,}"


# ---------------------------------------------------------------- detection, held-out
HELDOUT_FEEDERS = ("ieee34", "ieee123")
METHODS = {"full": "full", "single": "single", "base_51": "base_51", "base_46bc": "base_46bc"}


def _heldout(root: str, feeder: str, method: str) -> dict:
    return load_json(root, "heldout/results.json")["summary"][f"{feeder}/{method}"]


def _register_heldout():
    for f in HELDOUT_FEEDERS:
        for m in METHODS:
            def g(field, fmt, f=f, m=m):
                return lambda root: fmt(_heldout(root, f, m)[field])
            claim(f"heldout.{f}.{m}.breaks")(g("breaks", num))
            claim(f"heldout.{f}.{m}.air")(g("air", num))
            claim(f"heldout.{f}.{m}.air_pct")(g("dead_before_ground_pct", lambda v: floor_to(v) + "%"))
            claim(f"heldout.{f}.{m}.ground")(g("ground", num))
            claim(f"heldout.{f}.{m}.missed")(g("missed", num))
            claim(f"heldout.{f}.{m}.nonbreak")(g("nonbreak", num))
            claim(f"heldout.{f}.{m}.false_trips")(g("false_trips", num))
            if m in ("full", "single"):
                claim(f"heldout.{f}.{m}.p50_ms")(g("decision_ms_p50", lambda v: f"{v:.1f} ms"))
                claim(f"heldout.{f}.{m}.max_ms")(g("decision_ms_max", lambda v: f"{v:.1f} ms"))
        claim(f"heldout.{f}.full.covered_breaks")(
            lambda root, f=f: num(_heldout(root, f, "full")["covered_breaks"]))
        claim(f"heldout.{f}.full.air_covered")(lambda root, f=f: num(_heldout(root, f, "full")["air_covered"]))
        claim(f"heldout.{f}.full.air_uncovered")(lambda root, f=f: num(_heldout(root, f, "full")["air_uncovered"]))


_register_heldout()


@claim("heldout.both.full.air_covered_pct")
def _both_covered(root: str) -> str:
    a = sum(_heldout(root, f, "full")["air_covered"] for f in HELDOUT_FEEDERS)
    b = sum(_heldout(root, f, "full")["covered_breaks"] for f in HELDOUT_FEEDERS)
    return pct(a / b)


@claim("heldout.both.full.covered_breaks")
def _both_covered_n(root: str) -> str:
    return num(sum(_heldout(root, f, "full")["covered_breaks"] for f in HELDOUT_FEEDERS))


@claim("heldout.both.full.false_trips")
def _both_false(root: str) -> str:
    return num(sum(_heldout(root, f, "full")["false_trips"] for f in HELDOUT_FEEDERS))


@claim("heldout.both.nonbreak")
def _both_nonbreak(root: str) -> str:
    return num(sum(_heldout(root, f, "full")["nonbreak"] for f in HELDOUT_FEEDERS))


@claim("heldout.both.breaks")
def _both_breaks(root: str) -> str:
    return num(sum(_heldout(root, f, "full")["breaks"] for f in HELDOUT_FEEDERS))


def _register_both():
    for m in METHODS:
        claim(f"heldout.both.{m}.air")(
            lambda root, m=m: num(sum(_heldout(root, f, m)["air"] for f in HELDOUT_FEEDERS)))
    claim("heldout.both.full.not_air")(lambda root: num(sum(
        _heldout(root, f, "full")["breaks"] - _heldout(root, f, "full")["air"] for f in HELDOUT_FEEDERS)))


_register_both()


# ---------------------------------------------------------------- coverage map
def _cov(root: str, feeder: str) -> dict:
    spans = load_json(root, "coverage/coverage.json")["feeders"][feeder]["spans"]
    return {"span_phases": len(spans), "covered": sum(s["covered"] for s in spans.values()),
            "blind_breaks": sum(s["breaks"] for s in spans.values() if not s["covered"]),
            "blind_air": sum(s["air"] for s in spans.values() if not s["covered"])}


for _f in HELDOUT_FEEDERS:
    for _k in ("span_phases", "covered", "blind_breaks", "blind_air"):
        claim(f"coverage.{_f}.{_k}")(lambda root, f=_f, k=_k: num(_cov(root, f)[k]))


# ---------------------------------------------------------------- storm-maker
@claim("storm.cases_found")
def _storm_found(root: str) -> str:
    return num(load_json(root, "storm/report.json")["fooling_cases_found"])


@claim("storm.fixed")
def _storm_fixed(root: str) -> str:
    return num(len(load_json(root, "storm/report.json")["fixed"]))


@claim("storm.still_failing")
def _storm_failing(root: str) -> str:
    return num(len(load_json(root, "storm/report.json")["still_failing"]))


@claim("storm.found_by_llm")
def _storm_llm(root: str) -> str:
    return num(load_json(root, "storm/report.json")["found_by"]["llm-proposed families"])


@claim("storm.found_by_hand")
def _storm_hand(root: str) -> str:
    return num(load_json(root, "storm/report.json")["found_by"]["hand-written families"])


@claim("storm.evaluations")
def _storm_evals(root: str) -> str:
    return num(load_json(root, "storm/report.json")["search"]["evaluations_all_runs"])


# ---------------------------------------------------------------- QNX 8.0 target (QEMU x86_64)
@claim("target.qemu.checks")
def _tq_checks(root: str) -> str:
    with open(os.path.join(root, "evidence", "target/qemu/target-test.txt"), encoding="utf-8") as f:
        ok, bad = re.search(r"^(\d+) passed, (\d+) failed$", f.read(), re.M).groups()
    return f"{ok}/{int(ok) + int(bad)}"


@claim("target.qemu.demo.dead_s")
def _tq_dead(root: str) -> str:
    slot = next(s for s in load_json(root, "target/qemu/demo.json")["slots"] if s["kind"] == "break")
    return floor_to(slot["dead_before_ground_s"], 1) + " s"


@claim("target.qemu.power_cut")
def _tq_cut(root: str) -> str:
    d = load_json(root, "target/qemu/power-cut.json")
    return "still locked" if d["pass"] and d["after"][0]["state"] == "locked" else "FAILED"


# ---------------------------------------------------------------- runs of the real processes (host)
@claim("lost.1f.sent")
def _l1s(root: str) -> str:
    return num(load_json(root, "lost/host_1f.json")["total_sent"])


@claim("lost.1f.lost")
def _l1l(root: str) -> str:
    return num(load_json(root, "lost/host_1f.json")["total_lost"])


@claim("lost.8f.sent")
def _l8s(root: str) -> str:
    return num(load_json(root, "lost/host_8f.json")["total_sent"])


@claim("lost.8f.lost")
def _l8l(root: str) -> str:
    return num(load_json(root, "lost/host_8f.json")["total_lost"])


def _checks(rel: str):
    return lambda root: f"{load_json(root, rel)['passed']}/{load_json(root, rel)['total']}"


claim("lockout.checks")(_checks("lockout/host_e2e.json"))
claim("pipeline.checks")(_checks("pipeline/host_break.json"))
claim("policy.checks")(_checks("policy/static_check.json"))


@claim("demo.host.dead_before_ground")
def _demo(root: str) -> str:
    s = next(x for x in load_json(root, "demo/host.json")["slots"] if x["kind"] == "break")
    return f"{s['dead_before_ground_s']:.3f} s"


def _demo_ms(field: str):
    def f(root: str) -> str:
        s = next(x for x in load_json(root, "demo/host.json")["slots"] if x["kind"] == "break")
        return f"{round((s[field] - s['t_break_s']) * 1000)} ms"
    return f


claim("demo.host.trip_ms")(_demo_ms("trip_rx_s"))
claim("demo.host.open_ms")(_demo_ms("open_s"))
claim("demo.host.land_ms")(_demo_ms("t_land_s"))


@claim("labeller.equivalence")
def _eq(root: str) -> str:
    d = load_json(root, "labeller/equivalence.json")["host_c_vs_numpy_reference"]
    n = load_json(root, "labeller/equivalence.json")["vectors"]
    return f"{num(min(d['logits_bit_identical'], d['lost_bit_identical']))} of {num(n)}"


@claim("labeller.wasm_equivalence")
def _lb_wasm(root: str) -> str:
    d = load_json(root, "wasm/parity.json")["labeller"]
    return f"{num(min(d['logits_bit_identical'], d['lost_bit_identical']))} of {num(d['vectors'])}"


@claim("wasm.runs_matched")
def _wasm_runs(root: str) -> str:
    d = load_json(root, "wasm/parity.json")
    return f"{num(d['matched'])} of {num(d['runs'])}"


def _lb_acc(feeder: str):
    return lambda root: pct(load_json(root, "labeller/heldout.json")["feeders"][feeder]["accuracy"], 0)


claim("labeller.heldout.ieee34.accuracy")(_lb_acc("ieee34"))
claim("labeller.heldout.ieee123.accuracy")(_lb_acc("ieee123"))


# ---------------------------------------------------------------- isolation A/B: fault campaign (host)
FAULTS = ("none", "hmi_crash", "recorder_stall", "labeller_spin", "feederd_kill", "samplerd_kill",
          "lockoutd_kill", "power_cut", "goose_flood", "farend_unplug")


def _fault(root: str, fault: str, build: str) -> dict:
    return load_json(root, "faults/summary.json")["summary"][fault][build]


def _register_faults():
    for f in FAULTS:
        for b in ("isolated", "monolith"):
            def dead(root, f=f, b=b):
                s = _fault(root, f, b)
                return f"{s['dead_before_ground']}/{s['trials'] - s['errors']}"
            claim(f"faults.{f}.{b}.dead")(dead)
            claim(f"faults.{f}.{b}.blind_max_ms")(
                lambda root, f=f, b=b: f"{_fault(root, f, b)['blind_ms_max']:.0f} ms")
            claim(f"faults.{f}.{b}.wrong_closes")(lambda root, f=f, b=b: num(_fault(root, f, b)["wrong_closes"]))
    for b in ("isolated", "monolith"):
        def held(root, b=b):
            s = _fault(root, "power_cut", b)
            return f"{s['lock_held']}/{s['trials'] - s['errors']}"
        claim(f"faults.power_cut.{b}.lock_held")(held)


_register_faults()


@claim("faults.per_fault")
def _per_fault(root: str) -> str:
    return num(load_json(root, "faults/summary.json")["per_fault"])


# ---------------------------------------------------------------- detector soak (host)
def _soak(root: str) -> dict:
    return load_json(root, "soak/summary.json")


@claim("soak.feeder_hours")
def _sfh(root: str) -> str:
    return num(_soak(root)["feeder_hours"])


@claim("soak.clips_played")
def _scp(root: str) -> str:
    return num(_soak(root)["clips_played"])


@claim("soak.false_trips")
def _sft(root: str) -> str:
    return num(_soak(root)["false_trips"])


@claim("soak.false_trips_break_detector")
def _sftb(root: str) -> str:
    return num(_soak(root)["false_trips_break_detector"])


@claim("heldout.both.full.covered_word")
def _covered_word(root: str) -> str:
    """'every' only while every covered break on both held-out feeders was dead before ground."""
    a = sum(_heldout(root, f, "full")["air_covered"] for f in HELDOUT_FEEDERS)
    b = sum(_heldout(root, f, "full")["covered_breaks"] for f in HELDOUT_FEEDERS)
    return "every" if a == b else f"{num(a)} of {num(b)}"


@claim("soak.overload_trips")
def _sot(root: str) -> str:
    return num(_soak(root)["overload_trips"])


@claim("soak.overload_clips")
def _soc(root: str) -> str:
    return num(len(_soak(root)["overload_clips"]))


@claim("soak.n_clips")
def _snc(root: str) -> str:
    return num(_soak(root)["n_clips"])
