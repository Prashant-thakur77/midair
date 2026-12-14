"""Build the scenario datasets and their hashes.

  dev/      IEEE 13 only. Thresholds, the storm-maker and the labeller are tuned here.
  heldout/  IEEE 34 and IEEE 123, never seen while tuning. Generated once,
            hashed into evidence/HELDOUT.sha256; tuning code refuses to read it
            (host/sim/guard.py).

Usage: python -m host.sim.dataset build [dev|heldout|all]
       python -m host.sim.dataset verify
Scenarios are JSON files; samples are re-synthesised from each scenario's seed.
"""
from __future__ import annotations

import hashlib
import json
import os
import sys

import numpy as np

from . import scenario as scn
from .feeders import Feeder, free_fall_s

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DATA = os.path.join(ROOT, "data")
EVIDENCE = os.path.join(ROOT, "evidence")

SPLITS = {
    "dev": {"feeders": {"ieee13": {"break_reps": 3, "nonbreak": 360}}, "seed": 1_000_000},
    "heldout": {"feeders": {"ieee34": {"break_reps": 3, "nonbreak": 300},
                            "ieee123": {"break_reps": 1, "nonbreak": 300}}, "seed": 2_000_000},
}

NONBREAK_MIX = [("load_step", 0.35), ("motor_start", 0.15), ("cap_switch", 0.15), ("der_trip", 0.10),
                ("fuse_blow", 0.10), ("cold_load", 0.10), ("fault_main", 0.05)]
GROUND_STAGE_S = 3.0


def _main_path_spans(f: Feeder) -> set[str]:
    """Spans on the path from the relay to the far-end node with the most downstream length."""
    out = set()
    for fe in f.farends[:1]:
        path = set(f.path_to_source(fe.bus))
        for s in f.spans:
            if s.bus1 in path and s.bus2 in path:
                out.add(s.name)
    return out


def break_scenarios(f: Feeder, reps: int, rng: np.random.Generator, prefix: str) -> list[dict]:
    out = []
    k = 0
    surfaces = list(scn.SURFACES)
    for sp in f.spans:
        for ph in sp.phases:
            for r in range(reps):
                load = [0.35, 0.7, 1.0][r % 3] if reps >= 3 else float(rng.choice([0.35, 0.7, 1.0]))
                h = float(rng.uniform(6.0, 12.0))
                t0 = float(rng.uniform(0.5, 1.0))
                dur = round(t0 + free_fall_s(h) + GROUND_STAGE_S, 3)
                out.append({
                    "id": f"{prefix}-brk-{k:05d}", "feeder": f.name, "seed": int(rng.integers(0, 2**31)),
                    "duration_s": dur, "load_scale": load, "f_hz": round(float(rng.uniform(49.95, 50.05)), 4),
                    "events": [{"t": round(t0, 4), "kind": "break", "span": sp.name, "phase": ph,
                                "height_m": round(h, 3), "fall": "free", "surface": surfaces[int(rng.integers(len(surfaces)))]}],
                })
                k += 1
    return out


def nonbreak_scenarios(f: Feeder, n: int, rng: np.random.Generator, prefix: str) -> list[dict]:
    kinds = [k for k, _ in NONBREAK_MIX]
    p = np.array([w for _, w in NONBREAK_MIX])
    p = p / p.sum()
    buses = sorted(b for b in f.zone if f.bus_phases(b))
    load_buses = sorted({ld["bus"] for ld in f.loads if ld["bus"] in f.zone})
    main = _main_path_spans(f)
    laterals = [s for s in f.spans if s.name not in main]
    out = []
    for k in range(n):
        kind = kinds[int(rng.choice(len(kinds), p=p))]
        t0 = round(float(rng.uniform(0.5, 1.0)), 4)
        load = round(float(rng.uniform(0.3, 1.1)), 3)
        dur = 3.5
        if kind == "load_step":
            bus = load_buses[int(rng.integers(len(load_buses)))]
            bph = f.bus_phases(bus)
            phases = bph if (len(bph) == 3 and rng.random() < 0.5) else [bph[int(rng.integers(len(bph)))]]
            ev = {"kind": kind, "bus": bus, "phases": phases, "kw_frac": round(float(rng.uniform(0.005, 0.25)), 4),
                  "pf": round(float(rng.uniform(0.75, 1.0)), 3), "on": bool(rng.random() < 0.5)}
        elif kind == "motor_start":
            bus = load_buses[int(rng.integers(len(load_buses)))]
            bph = f.bus_phases(bus)
            three = len(bph) == 3 and rng.random() < 0.7
            phases = bph if three else [bph[int(rng.integers(len(bph)))]]
            hp = float(rng.uniform(20, 500)) if three else float(rng.uniform(3, 50))
            accel = float(rng.uniform(0.5, 3.5))
            dur = round(t0 + accel + 1.5, 3)
            ev = {"kind": kind, "bus": bus, "phases": phases, "hp": round(hp, 1), "lr_mult": round(float(rng.uniform(5, 7.5)), 2),
                  "accel_s": round(accel, 3), "pf_lr": round(float(rng.uniform(0.2, 0.4)), 3)}
        elif kind == "cap_switch":
            bus = buses[int(rng.integers(len(buses)))]
            bph = f.bus_phases(bus)
            ev = {"kind": kind, "bus": bus, "phases": bph, "kvar": round(float(rng.uniform(50, 900)) * len(bph) / 3, 1),
                  "on": bool(rng.random() < 0.5)}
            ev["kvar"] = max(ev["kvar"], 25.0)
        elif kind == "der_trip":
            bus = load_buses[int(rng.integers(len(load_buses)))]
            bph = f.bus_phases(bus)
            ev = {"kind": kind, "bus": bus, "phases": bph, "kw_frac": round(float(rng.uniform(0.02, 0.3)), 4)}
        elif kind == "fuse_blow":
            sp = laterals[int(rng.integers(len(laterals)))]
            ev = {"kind": kind, "span": sp.name, "phase": int(sp.phases[int(rng.integers(len(sp.phases)))]),
                  "r_ohm": round(float(rng.uniform(0.1, 5.0)), 3), "clear_cycles": round(float(rng.uniform(1.0, 6.0)), 2)}
        elif kind == "cold_load":
            sp = laterals[int(rng.integers(len(laterals)))]
            decay = float(rng.uniform(1.0, 5.0))
            dur = round(min(12.0, t0 + 1.5 * decay + 1.5), 3)
            ev = {"kind": kind, "span": sp.name, "mult": round(float(rng.uniform(1.5, 3.0)), 3), "decay_s": round(decay, 3)}
        else:  # fault_main
            path = sorted(_main_path_spans(f))
            pick = path[int(rng.integers(len(path)))]
            sp = next(s for s in f.spans if s.name == pick)
            bph = f.bus_phases(sp.bus2)
            nph = int(rng.choice([1, 2, 3], p=[0.6, 0.2, 0.2]))
            phases = sorted(rng.choice(bph, size=min(nph, len(bph)), replace=False).tolist())
            dur = 2.5
            ev = {"kind": kind, "bus": sp.bus2, "phases": [int(x) for x in phases], "r_ohm": round(float(rng.uniform(0.1, 3.0)), 3)}
        ev["t"] = t0
        out.append({"id": f"{prefix}-{kind}-{k:05d}", "feeder": f.name, "seed": int(rng.integers(0, 2**31)),
                    "duration_s": dur, "load_scale": load, "f_hz": round(float(rng.uniform(49.95, 50.05)), 4),
                    "events": [ev]})
    return out


def split_dir(split: str) -> str:
    return os.path.join(DATA, split, "scenarios")


def build(split: str) -> int:
    cfg = SPLITS[split]
    d = split_dir(split)
    os.makedirs(d, exist_ok=True)
    for old in os.listdir(d):
        os.remove(os.path.join(d, old))
    rng = np.random.default_rng(cfg["seed"])
    n = 0
    for fname, fc in cfg["feeders"].items():
        f = Feeder(fname)
        scs = break_scenarios(f, fc["break_reps"], rng, f"{split}-{fname}")
        scs += nonbreak_scenarios(f, fc["nonbreak"], rng, f"{split}-{fname}")
        for sc in scs:
            sc = scn.validate(sc, f)
            scn.dump(sc, os.path.join(d, sc["id"] + ".json"))
            n += 1
    write_hash(split)
    return n


def digest(split: str) -> tuple[str, int]:
    d = split_dir(split)
    h = hashlib.sha256()
    names = sorted(os.listdir(d))
    for nm in names:
        h.update(nm.encode())
        with open(os.path.join(d, nm), "rb") as fh:
            h.update(hashlib.sha256(fh.read()).digest())
    return h.hexdigest(), len(names)


def hash_path(split: str) -> str:
    return os.path.join(EVIDENCE, f"{split.upper()}.sha256")


def write_hash(split: str):
    hx, n = digest(split)
    os.makedirs(EVIDENCE, exist_ok=True)
    with open(hash_path(split), "w") as fo:
        fo.write(f"{hx}  data/{split}/scenarios ({n} files)\n")


def verify() -> bool:
    ok = True
    for split in SPLITS:
        hx, n = digest(split)
        with open(hash_path(split)) as fh:
            want = fh.read().split()[0]
        print(f"{split}: {n} scenarios, sha256 {hx} {'ok' if hx == want else 'MISMATCH'}")
        ok &= hx == want
    return ok


def load_split(split: str, guard_caller: str | None = None) -> list[dict]:
    if split == "heldout" and guard_caller is not None:
        from .guard import refuse_heldout
        refuse_heldout(guard_caller)
    d = split_dir(split)
    out = []
    for nm in sorted(os.listdir(d)):
        with open(os.path.join(d, nm)) as fh:
            out.append(json.load(fh))
    return out


def main(argv: list[str]) -> int:
    if len(argv) >= 2 and argv[1] == "build":
        which = argv[2] if len(argv) > 2 else "all"
        for split in (SPLITS if which == "all" else [which]):
            print(f"{split}: {build(split)} scenarios")
        return 0
    if len(argv) >= 2 and argv[1] == "verify":
        return 0 if verify() else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
