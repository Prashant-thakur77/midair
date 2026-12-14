"""Scenario language: a JSON list of physical events on one feeder, with a seed.

Same scenario + same seed -> same samples, bit for bit. Every parameter has a
physical range; validate() rejects anything outside it or anything that does
not exist on the feeder (span, bus, phase). The storm-maker uses the same
validator.
"""
from __future__ import annotations

import copy
import json
import math

KINDS = ("break", "load_step", "motor_start", "cap_switch", "der_trip", "fuse_blow", "cold_load", "fault_main")

# Ground surfaces where a fallen conductor lands, with the assumed RMS arc
# current at 7.2 kV phase-to-neutral (model inputs, scaled with the feeder's
# voltage). Zero means the surface conducts too little to see from the station.
SURFACES = {
    "dry_asphalt": 0.0,
    "dry_concrete": 0.0,
    "dry_sand": 0.0,
    "wet_sand": 15.0,
    "dry_sod": 20.0,
    "dry_grass": 25.0,
    "wet_sod": 40.0,
    "wet_grass": 50.0,
    "reinforced_concrete": 75.0,
}

RANGES = {
    "duration_s": (1.0, 30.0),
    "load_scale": (0.2, 1.3),
    "f_hz": (49.9, 50.1),
    "t": (0.25, None),                    # upper bound: duration - 0.2
    "height_m": (6.0, 12.0),              # conductor height on a distribution pole
    "kw_frac": (0.002, 0.35),             # load step as a fraction of feeder load
    "pf": (0.7, 1.0),
    "hp": (2.0, 600.0),
    "lr_mult": (4.0, 8.0),                # locked-rotor current multiple
    "accel_s": (0.3, 4.0),
    "motor_pf_lr": (0.15, 0.45),
    "cap_kvar": (25.0, 1200.0),
    "der_kw_frac": (0.01, 0.4),
    "r_ohm": (0.05, 20.0),
    "clear_cycles": (0.5, 8.0),
    "cold_mult": (1.2, 4.0),
    "decay_s": (0.5, 10.0),
}


class ScenarioError(ValueError):
    pass


def _in(name: str, value: float, lo: float | None, hi: float | None):
    if not isinstance(value, (int, float)) or math.isnan(value):
        raise ScenarioError(f"{name}: not a number")
    if lo is not None and value < lo - 1e-12:
        raise ScenarioError(f"{name}={value} below {lo}")
    if hi is not None and value > hi + 1e-12:
        raise ScenarioError(f"{name}={value} above {hi}")


def validate(sc: dict, feeder) -> dict:
    """Return a normalised copy of sc or raise ScenarioError. feeder: host.sim.feeders.Feeder."""
    sc = copy.deepcopy(sc)
    for k in ("id", "feeder", "seed", "events"):
        if k not in sc:
            raise ScenarioError(f"missing {k}")
    if sc["feeder"] != feeder.name:
        raise ScenarioError("feeder mismatch")
    if not isinstance(sc["seed"], int) or sc["seed"] < 0:
        raise ScenarioError("seed must be a non-negative integer")
    sc.setdefault("duration_s", 6.0)
    sc.setdefault("load_scale", 1.0)
    sc.setdefault("f_hz", 50.0)
    _in("duration_s", sc["duration_s"], *RANGES["duration_s"])
    _in("load_scale", sc["load_scale"], *RANGES["load_scale"])
    _in("f_hz", sc["f_hz"], *RANGES["f_hz"])
    spans = {s.name: s for s in feeder.spans}
    zone_buses = feeder.zone
    breaks = 0
    for i, ev in enumerate(sc["events"]):
        kind = ev.get("kind")
        if kind not in KINDS:
            raise ScenarioError(f"event {i}: unknown kind {kind!r}")
        _in(f"event {i} t", ev.get("t", -1), RANGES["t"][0], sc["duration_s"] - 0.2)
        if kind in ("break", "fuse_blow", "cold_load"):
            sp = spans.get(ev.get("span"))
            if sp is None:
                raise ScenarioError(f"event {i}: unknown span {ev.get('span')!r}")
            if kind != "cold_load" and ev.get("phase") not in sp.phases:
                raise ScenarioError(f"event {i}: phase {ev.get('phase')} not on span {sp.name}")
        if kind == "break":
            breaks += 1
            ev.setdefault("height_m", 9.0)
            ev.setdefault("fall", "free")
            ev.setdefault("surface", "dry_grass")
            _in(f"event {i} height_m", ev["height_m"], *RANGES["height_m"])
            if ev["fall"] not in ("free", "hinged"):
                raise ScenarioError(f"event {i}: fall must be free or hinged")
            if str(ev["surface"]).startswith("recorded:"):
                from .vegetation import h5_path
                if not sc["id"].startswith("heldout") or h5_path() is None:
                    raise ScenarioError(f"event {i}: recorded ground faults are held-out only and need MIDAIR_VEG_H5")
            elif ev["surface"] not in SURFACES:
                raise ScenarioError(f"event {i}: unknown surface")
        elif kind in ("load_step", "motor_start", "cap_switch", "der_trip", "fault_main"):
            bus = ev.get("bus")
            if bus not in zone_buses:
                raise ScenarioError(f"event {i}: bus {bus!r} not in the protected zone")
            bph = feeder.bus_phases(bus)
            ph = ev.setdefault("phases", bph)
            if not ph or any(p not in bph for p in ph) or len(set(ph)) != len(ph):
                raise ScenarioError(f"event {i}: phases {ph} not available at bus {bus}")
            if kind == "load_step":
                ev.setdefault("pf", 0.9)
                ev.setdefault("on", True)
                _in(f"event {i} kw_frac", ev.get("kw_frac", -1), *RANGES["kw_frac"])
                _in(f"event {i} pf", ev["pf"], *RANGES["pf"])
            elif kind == "motor_start":
                ev.setdefault("lr_mult", 6.0)
                ev.setdefault("accel_s", 1.5)
                ev.setdefault("pf_lr", 0.3)
                _in(f"event {i} hp", ev.get("hp", -1), *RANGES["hp"])
                _in(f"event {i} lr_mult", ev["lr_mult"], *RANGES["lr_mult"])
                _in(f"event {i} accel_s", ev["accel_s"], *RANGES["accel_s"])
                _in(f"event {i} pf_lr", ev["pf_lr"], *RANGES["motor_pf_lr"])
            elif kind == "cap_switch":
                ev.setdefault("on", True)
                _in(f"event {i} kvar", ev.get("kvar", -1), *RANGES["cap_kvar"])
            elif kind == "der_trip":
                _in(f"event {i} kw_frac", ev.get("kw_frac", -1), *RANGES["der_kw_frac"])
            elif kind == "fault_main":
                _in(f"event {i} r_ohm", ev.get("r_ohm", -1), *RANGES["r_ohm"])
        elif kind == "fuse_blow":
            ev.setdefault("r_ohm", 1.0)
            ev.setdefault("clear_cycles", 3.0)
            _in(f"event {i} r_ohm", ev["r_ohm"], *RANGES["r_ohm"])
            _in(f"event {i} clear_cycles", ev["clear_cycles"], *RANGES["clear_cycles"])
        elif kind == "cold_load":
            ev.setdefault("mult", 2.0)
            ev.setdefault("decay_s", 3.0)
            _in(f"event {i} mult", ev["mult"], *RANGES["cold_mult"])
            _in(f"event {i} decay_s", ev["decay_s"], *RANGES["decay_s"])
    if breaks > 1:
        raise ScenarioError("at most one break per scenario")
    sc["events"] = sorted(sc["events"], key=lambda e: e["t"])
    return sc


def expected(sc: dict) -> str:
    """What a correct relay does: 'break' (trip for the break), 'oc' (trip by
    overcurrent) or 'none' (no trip)."""
    kinds = [e["kind"] for e in sc["events"]]
    if "break" in kinds:
        return "break"
    if "fault_main" in kinds:
        return "oc"
    return "none"


def load(path: str) -> dict:
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def dump(sc: dict, path: str):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(sc, f, indent=1, sort_keys=True)
        f.write("\n")
