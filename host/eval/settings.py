"""Relay settings per feeder.

Two parts:
  * a setting study from the feeder model alone (peak load current, residual
    unbalance, nominal voltage, largest single-phase load), the way a
    protection engineer sets a relay; it uses no scenario and no result;
  * detector parameters tuned on the dev split only (host/eval/tuned.json),
    stored relative to the feeder's peak load current where they are amps.
"""
from __future__ import annotations

import json
import math
import os

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
TUNED_PATH = os.path.join(ROOT, "host", "eval", "tuned.json")
PEAK_LOAD_SCALE = 1.1      # top of the simulated load range
# tuned amps parameters stored per unit of the feeder's peak load current
PU_KEYS = {"ev_di_min_pu": "ev_di_min_a", "drop_min_pu": "drop_min_a", "fd_min_pu": "fd_min_a",
           "hif_i3_min_pu": "hif_i3_min_a", "bc46_i1_min_pu": "bc46_i1_min_a",
           "fault_rise_pu": "fault_rise_a"}

_study_cache: dict[str, dict] = {}


def study(feeder_name: str) -> dict:
    """Setting study from the feeder model at peak load."""
    if feeder_name in _study_cache:
        return _study_cache[feeder_name]
    from host.sim.render import feeder as get_feeder
    f = get_feeder(feeder_name)
    f.reset()
    f.cmd(f"Set LoadMult={PEAK_LOAD_SCALE}")
    st = f.solve()
    i_peak = float(np.max(np.abs(st.i_relay)))
    i_res = float(abs(np.sum(st.i_relay)))
    v_ln = f.v_ln_nom
    sp_max = [0.0, 0.0, 0.0]
    for ld in f.loads:
        if ld["bus"] not in f.zone or len(ld["phases"]) != 1:
            continue
        kva = math.hypot(ld["kw"], ld["kvar"]) * PEAK_LOAD_SCALE
        amps = kva * 1000.0 / v_ln          # reflected to the relay's phase voltage
        p = ld["phases"][0] - 1
        sp_max[p] = max(sp_max[p], amps)
    f.reset()
    out = {"feeder": feeder_name, "i_peak_a": i_peak, "i_res_peak_a": i_res, "v_ln_nom": v_ln,
           "single_phase_max_a": sp_max,
           "oc51_pickup_a": 1.2 * i_peak,
           "oc51n_pickup_a": max(1.5 * i_res, 0.5 * 1.2 * i_peak)}
    _study_cache[feeder_name] = out
    return out


def load_tuned(path: str = TUNED_PATH) -> dict:
    if not os.path.exists(path):
        return {"common": {}, "full": {}, "single": {}, "base_51": {}, "base_46bc": {}}
    with open(path) as fh:
        return json.load(fh)


def settings_for(feeder_name: str, mode: str, tuned: dict | None = None, extra: dict | None = None) -> dict:
    """md_settings values by name for one feeder and mode."""
    st = study(feeder_name)
    tuned = load_tuned() if tuned is None else tuned
    s = {"mode": mode, "nominal_v_ln": st["v_ln_nom"],
         "oc51_pickup_a": st["oc51_pickup_a"], "oc51_tms": 0.1,
         "oc51n_pickup_a": st["oc51n_pickup_a"], "oc51n_tms": 0.1}
    for p in range(3):
        s[f"single_phase_max_a{p}"] = st["single_phase_max_a"][p]
    merged = dict(tuned.get("common", {}))
    merged.update(tuned.get(mode, {}))
    merged.update(extra or {})
    for k, v in merged.items():
        if k in PU_KEYS:
            s[PU_KEYS[k]] = v * st["i_peak_a"]
        elif not k.startswith("_"):
            s[k] = v
    return s


def to_conf(values: dict, header: str = "") -> str:
    """md_settings_parse text: one "name value" line per setting."""
    lines = [f"# {ln}" for ln in header.splitlines()] if header else []
    for k, v in values.items():
        if k == "mode":
            lines.append(f"mode {v}")
        elif isinstance(v, bool):
            lines.append(f"{k} {int(v)}")
        elif isinstance(v, int):
            lines.append(f"{k} {v}")
        else:
            lines.append(f"{k} {float(v)!r}")
    return "\n".join(lines) + "\n"
