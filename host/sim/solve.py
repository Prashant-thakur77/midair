"""Turn a validated scenario into a timeline of solved circuit states.

Each state is an OpenDSS snapshot solve. Between states the waveform
synthesiser applies a transition (zero-crossing interruption for a broken
conductor, inductive continuity for switching, or a linear ramp). Overlays
(arc at the break, capacitor inrush, the conductor arcing on the ground) are
listed here and drawn in synth.py.
"""
from __future__ import annotations

import math

import numpy as np

from .feeders import Feeder, free_fall_s
from .scenario import SURFACES


def hinged_fall_s(h_m: float, span_m: float, g: float = 9.81) -> float:
    """Time for the free end of a span hinged at one pole to drop h_m.
    Rigid-rod pendulum from horizontal: theta'' = (3g / 2L) cos(theta).
    On a long span the tip falls faster than free fall; on a span about as
    long as the pole is high it takes longer. A span shorter than the height
    ends up hanging; it is treated as free fall."""
    L = span_m
    if L <= h_m:
        return free_fall_s(h_m, g)
    theta, w, t, dt = 0.0, 0.0, 0.0, 1e-4
    while L * math.sin(theta) < h_m:
        w += 1.5 * g / L * math.cos(theta) * dt
        theta += w * dt
        t += dt
        if theta >= math.pi / 2:
            break
    return t


def _stage_dict(st, t: float, transition: str, phase: int = 0, ramp_s: float = 0.0) -> dict:
    return {
        "t": t,
        "transition": transition,     # "start" | "zero_cross" | "inductive" | "ramp"
        "phase": phase,               # for zero_cross: the interrupted phase (1..3)
        "ramp_s": ramp_s,
        "i_relay": st.i_relay,
        "v_relay": st.v_relay,
        "v_far": st.v_far,
        "v_bus": st.v_bus,
    }


def solve_scenario(sc: dict, feeder: Feeder) -> dict:
    """Return {"stages": [...], "overlays": [...], "truth": {...}} for a validated scenario."""
    feeder.reset()
    f = feeder
    f.cmd(f"Set LoadMult={sc['load_scale']}")
    events = sc["events"]
    v_kv_ll = f.v_ln_nom * math.sqrt(3) / 1000.0
    n_new = 0

    def new_name(prefix: str) -> str:
        nonlocal n_new
        n_new += 1
        return f"midair_{prefix}{n_new}"

    def bus_spec(bus: str, phases: list[int]) -> str:
        return bus + "".join(f".{p}" for p in phases)

    def phase_kv(bus: str, nph: int) -> float:
        from opendssdirect import Bus, Circuit
        Circuit.SetActiveBus(bus)
        base_ln = Bus.kVBase()
        return base_ln * math.sqrt(3) if nph > 1 else base_ln

    # --- initial conditions that exist before t=0 ---
    der_names: dict[int, str] = {}
    cap_names: dict[int, str] = {}
    off_names: dict[int, str] = {}
    for i, ev in enumerate(events):
        if ev["kind"] == "load_step" and not ev["on"]:
            nm = new_name("step")
            nph = len(ev["phases"])
            kw = ev["kw_frac"] * f.base_kw * sc["load_scale"]
            kvar = kw * math.tan(math.acos(ev["pf"]))
            f.cmd(f"New Load.{nm} bus1={bus_spec(ev['bus'], ev['phases'])} phases={nph} "
                  f"kV={phase_kv(ev['bus'], nph):.4f} kW={kw:.3f} kvar={kvar:.3f} model=1")
            off_names[i] = nm
        if ev["kind"] == "der_trip":
            nm = new_name("der")
            kw = ev["kw_frac"] * f.base_kw * sc["load_scale"]
            nph = len(ev["phases"])
            f.cmd(f"New Generator.{nm} bus1={bus_spec(ev['bus'], ev['phases'])} phases={nph} "
                  f"kV={phase_kv(ev['bus'], nph):.4f} kW={kw:.3f} pf=1 model=1")
            der_names[i] = nm
        if ev["kind"] == "cap_switch" and not ev["on"]:
            nm = new_name("cap")
            nph = len(ev["phases"])
            f.cmd(f"New Capacitor.{nm} bus1={bus_spec(ev['bus'], ev['phases'])} phases={nph} "
                  f"kV={phase_kv(ev['bus'], nph):.4f} kvar={ev['kvar']:.3f}")
            cap_names[i] = nm
        if ev["kind"] == "cold_load":
            sp = next(s for s in f.spans if s.name == ev["span"])
            for p in sp.phases:
                f.open_phase(sp.name, p)

    extra = set()
    for ev in events:
        if ev["kind"] == "break":
            sp = next(s for s in f.spans if s.name == ev["span"])
            extra.add(sp.bus1)
    extra = tuple(sorted(extra))

    stages = [_stage_dict(f.solve(extra), 0.0, "start")]
    overlays = []
    truth = {"kind": "none", "events": [e["kind"] for e in events]}

    # Changes are applied in time order; some events schedule a later change.
    pending: list[tuple[float, int, str, dict]] = []
    for i, ev in enumerate(events):
        pending.append((ev["t"], i, "main", ev))
    pending.sort(key=lambda x: (x[0], x[1]))

    while pending:
        t, i, what, ev = pending.pop(0)
        kind = ev["kind"]
        if kind == "break" and what == "main":
            sp = next(s for s in f.spans if s.name == ev["span"])
            before = stages[-1]["i_relay"].copy()
            f.open_phase(sp.name, ev["phase"])
            st = f.solve(extra)
            stages.append(_stage_dict(st, t, "zero_cross", phase=ev["phase"]))
            fall = free_fall_s(ev["height_m"]) if ev["fall"] == "free" else hinged_fall_s(ev["height_m"], sp.length_m)
            t_land = t + fall
            ph = ev["phase"] - 1
            v_contact = st.v_bus[sp.bus1][ph]
            recorded = str(ev["surface"]).startswith("recorded:")
            i_target = -1.0 if recorded else SURFACES[ev["surface"]] * (abs(v_contact) / 7200.0)
            overlays.append({"kind": "arc_break", "t": t, "phase": ev["phase"]})
            overlays.append({"kind": "hif", "t": t_land, "phase": ev["phase"], "v_contact": v_contact,
                             "i_target": i_target, "surface": ev["surface"]})
            truth.update({
                "kind": "break", "t_break": t, "t_land": t_land, "fall_s": fall, "span": sp.name,
                "phase": ev["phase"], "height_m": ev["height_m"], "surface": ev["surface"],
                "covered": f.covered(sp, ev["phase"]),
                "i_drop_a": float(abs(before[ph]) - abs(st.i_relay[ph])),
                "i_pre_a": float(abs(before[ph])),
                "i_hif_target_a": float(i_target),
                "probe_missing": [int(ev["phase"] in fe.phases and fe.bus in f.downstream(sp.bus2))
                                  for fe in f.farends],
            })
        elif kind == "load_step":
            nph = len(ev["phases"])
            kw = ev["kw_frac"] * f.base_kw * sc["load_scale"]
            kvar = kw * math.tan(math.acos(ev["pf"]))
            if ev["on"]:
                nm = new_name("step")
                f.cmd(f"New Load.{nm} bus1={bus_spec(ev['bus'], ev['phases'])} phases={nph} "
                      f"kV={phase_kv(ev['bus'], nph):.4f} kW={kw:.3f} kvar={kvar:.3f} model=1")
                stages.append(_stage_dict(f.solve(extra), t, "inductive"))
            else:
                f.cmd(f"Load.{off_names[i]}.enabled=no")
                stages.append(_stage_dict(f.solve(extra), t, "zero_cross_all"))
                overlays.append({"kind": "arc_switch", "t": t, "phases": ev["phases"]})
        elif kind == "motor_start":
            nph = len(ev["phases"])
            kva_run = ev["hp"] * 0.746 / 0.85 / 0.92
            kva_lr = kva_run * ev["lr_mult"]
            pf = ev["pf_lr"]
            if what == "main":
                nm = new_name("mot")
                ev["_name"] = nm
                f.cmd(f"New Load.{nm} bus1={bus_spec(ev['bus'], ev['phases'])} phases={nph} "
                      f"kV={phase_kv(ev['bus'], nph):.4f} kW={kva_lr * pf:.3f} "
                      f"kvar={kva_lr * math.sqrt(1 - pf * pf):.3f} model=2")
                stages.append(_stage_dict(f.solve(extra), t, "inductive"))
                pending.append((t + ev["accel_s"], i, "run", ev))
                pending.sort(key=lambda x: (x[0], x[1]))
            else:
                nm = ev["_name"]
                f.cmd(f"Edit Load.{nm} model=1 kW={kva_run * 0.85:.3f} kvar={kva_run * math.sqrt(1 - 0.85 ** 2):.3f}")
                stages.append(_stage_dict(f.solve(extra), t, "ramp", ramp_s=0.15))
        elif kind == "cap_switch":
            if ev["on"]:
                nm = new_name("cap")
                nph = len(ev["phases"])
                f.cmd(f"New Capacitor.{nm} bus1={bus_spec(ev['bus'], ev['phases'])} phases={nph} "
                      f"kV={phase_kv(ev['bus'], nph):.4f} kvar={ev['kvar']:.3f}")
            else:
                f.cmd(f"Capacitor.{cap_names[i]}.enabled=no")
            stages.append(_stage_dict(f.solve(extra), t, "inductive"))
            overlays.append({"kind": "cap_inrush", "t": t, "phases": ev["phases"], "on": ev["on"],
                             "kvar": ev["kvar"], "v_kv_ll": v_kv_ll})
        elif kind == "der_trip":
            f.cmd(f"Generator.{der_names[i]}.enabled=no")
            stages.append(_stage_dict(f.solve(extra), t, "inductive"))
        elif kind == "fuse_blow":
            sp = next(s for s in f.spans if s.name == ev["span"])
            if what == "main":
                nm = new_name("flt")
                ev["_name"] = nm
                f.cmd(f"New Fault.{nm} bus1={sp.bus2}.{ev['phase']} phases=1 r={ev['r_ohm']:.4f}")
                stages.append(_stage_dict(f.solve(extra), t, "inductive"))
                pending.append((t + ev["clear_cycles"] / 50.0, i, "clear", ev))
                pending.sort(key=lambda x: (x[0], x[1]))
            else:
                f.cmd(f"Fault.{ev['_name']}.enabled=no")
                f.open_phase(sp.name, ev["phase"])
                stages.append(_stage_dict(f.solve(extra), t, "zero_cross", phase=ev["phase"]))
        elif kind == "fault_main":
            nm = new_name("flt")
            ph = ev["phases"]
            if len(ph) == 1:
                f.cmd(f"New Fault.{nm} bus1={ev['bus']}.{ph[0]} phases=1 r={ev['r_ohm']:.4f}")
            else:
                f.cmd(f"New Fault.{nm} bus1={bus_spec(ev['bus'], ph)} phases={len(ph)} r={ev['r_ohm']:.4f}")
            stages.append(_stage_dict(f.solve(extra), t, "inductive"))
        elif kind == "cold_load":
            # The decay is a series of solves, each scheduled at its own time so
            # that any event in between (a break, a switch) is in the circuit
            # for every later step.
            from opendssdirect import Loads
            n_pts = 6
            if what == "main":
                sp = next(s for s in f.spans if s.name == ev["span"])
                for p in sp.phases:
                    f.close_phase(sp.name, p)
                below = f.downstream(sp.bus2)
                names = [ld["name"] for ld in f.loads if ld["bus"] in below]
                base = {}
                for nm in names:
                    Loads.Name(nm)
                    base[nm] = (Loads.kW(), Loads.kvar())
                ev["_cold"] = (names, base)
                for k in range(1, n_pts):
                    pending.append((t + ev["decay_s"] * k / (n_pts - 1) * 1.5, i, f"decay{k}", ev))
                pending.sort(key=lambda x: (x[0], x[1]))
                k = 0
            else:
                k = int(what[len("decay"):])
            names, base = ev["_cold"]
            m = 1.0 + (ev["mult"] - 1.0) * math.exp(-1.5 * k / (n_pts - 1) * 1.5)
            for nm in names:
                Loads.Name(nm)
                Loads.kW(base[nm][0] * m)
                Loads.kvar(base[nm][1] * m)
            stages.append(_stage_dict(f.solve(extra), t, "inductive" if k == 0 else "ramp",
                                      ramp_s=0.0 if k == 0 else ev["decay_s"] * 1.5 / (n_pts - 1)))
    stages.sort(key=lambda s: s["t"])
    if truth["kind"] != "break":
        truth["kind"] = "oc" if "fault_main" in truth["events"] else "none"
    return {"stages": stages, "overlays": overlays, "truth": truth,
            "farends": [{"bus": fe.bus, "phases": fe.phases, "v_ln_nom": fe.v_ln_nom} for fe in f.farends],
            "v_ln_nom": f.v_ln_nom}


def to_jsonable(solved: dict) -> dict:
    def conv(x):
        if isinstance(x, np.ndarray):
            if np.iscomplexobj(x):
                return {"re": np.round(x.real, 6).tolist(), "im": np.round(x.imag, 6).tolist()}
            return np.round(x, 6).tolist()
        if isinstance(x, complex):
            return {"re": round(x.real, 6), "im": round(x.imag, 6)}
        if isinstance(x, dict):
            return {k: conv(v) for k, v in x.items()}
        if isinstance(x, list):
            return [conv(v) for v in x]
        if isinstance(x, (np.floating,)):
            return float(x)
        if isinstance(x, (np.integer,)):
            return int(x)
        return x
    return conv(solved)


def from_jsonable(d: dict) -> dict:
    def conv(x):
        if isinstance(x, dict):
            if set(x.keys()) == {"re", "im"}:
                re, im = x["re"], x["im"]
                if isinstance(re, list):
                    return np.array(re) + 1j * np.array(im)
                return complex(re, im)
            return {k: conv(v) for k, v in x.items()}
        if isinstance(x, list):
            return [conv(v) for v in x]
        return x
    return conv(d)
