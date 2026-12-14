"""Scenario families: a scenario template plus continuous parameters to search.

A family is what the proposer (an LLM or a person) writes: a physical story
("motors on the lateral back-feed the open phase"), a base scenario in the
scenario language (host/sim/scenario.py) and up to eight parameters, each a
field of the base scenario with a range. The optimiser moves the parameters
inside their ranges; decode() turns a point of [0, 1]^d into a concrete
scenario.

The physics validator (validate_family) rejects a family when:
  * its feeder is not a dev feeder (the storm-maker never touches held-out feeders);
  * a parameter's range leaves the physical range the scenario language allows;
  * the base scenario or any of a fixed set of probe points fails the scenario
    validator (unknown span, bus or phase, times outside the record, ...);
  * the family's stated expectation disagrees with the scenario language's.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import re

import numpy as np

from host.sim import scenario as scn

DEV_FEEDERS = ("ieee13",)
MAX_PARAMS = 8
EXPECTS = ("none", "break")

# event field -> scenario.RANGES key, per event kind (None: any kind)
_EVENT_RANGE = {
    ("load_step", "kw_frac"): "kw_frac", ("der_trip", "kw_frac"): "der_kw_frac",
    (None, "pf"): "pf", (None, "hp"): "hp", (None, "lr_mult"): "lr_mult", (None, "accel_s"): "accel_s",
    (None, "pf_lr"): "motor_pf_lr", (None, "kvar"): "cap_kvar", (None, "r_ohm"): "r_ohm",
    (None, "clear_cycles"): "clear_cycles", (None, "mult"): "cold_mult", (None, "decay_s"): "decay_s",
    (None, "height_m"): "height_m",
}
_TOP_RANGE = {"load_scale": "load_scale", "f_hz": "f_hz", "duration_s": "duration_s"}
T_OFFSET_MAX = 5.0       # an event time given relative to another event: |offset| <= 5 s
AFTER_LAND_S = 1.0       # a break's record runs at least this long after the wire lands


def admissible(sc: dict) -> str | None:
    """None if the record is long enough to judge it, else why not. A break
    whose record ends before the wire lands plus a second would count as
    missed only because the record stopped."""
    from host.sim.feeders import free_fall_s
    for ev in sc["events"]:
        if ev.get("kind") == "break":
            need = ev["t"] + free_fall_s(ev.get("height_m", 9.0)) + AFTER_LAND_S
            if sc.get("duration_s", 6.0) < need:
                return f"record ends at {sc.get('duration_s', 6.0)} s, before {need:.2f} s (landing + {AFTER_LAND_S} s)"
    return None


class FamilyError(ValueError):
    pass


def _field_range(base: dict, path: list) -> tuple[float, float]:
    if len(path) == 1:
        key = _TOP_RANGE.get(path[0])
        if key is None:
            raise FamilyError(f"parameter {path[0]!r} cannot be searched")
        return scn.RANGES[key]
    if len(path) == 3 and path[0] == "events":
        i, field = path[1], path[2]
        if not isinstance(i, int) or not 0 <= i < len(base["events"]):
            raise FamilyError(f"no event {i}")
        if field == "t":
            return (scn.RANGES["t"][0], base.get("duration_s", 6.0) - 0.2)
        kind = base["events"][i].get("kind")
        key = _EVENT_RANGE.get((kind, field)) or _EVENT_RANGE.get((None, field))
        if key is None:
            raise FamilyError(f"event field {field!r} of a {kind} cannot be searched")
        return scn.RANGES[key]
    raise FamilyError(f"bad parameter path {path!r}")


def _parse_path(at: str) -> list:
    out = []
    for part in at.split("."):
        out.append(int(part) if part.isdigit() else part)
    return out


def _set(d: dict, path: list, v):
    cur = d
    for k in path[:-1]:
        cur = cur[k]
    cur[path[-1]] = v


def _get(d: dict, path: list):
    cur = d
    for k in path:
        cur = cur[k]
    return cur


def _probe_points(d: int) -> list[np.ndarray]:
    """Fixed points every family must decode to a valid scenario: centre,
    every corner of the box (up to 64 of them in a fixed order) and 16 points
    from a fixed generator."""
    pts = [np.full(d, 0.5)]
    for k in range(min(2 ** d, 64)):
        pts.append(np.array([(k >> j) & 1 for j in range(d)], dtype=float))
    rng = np.random.default_rng(12345)
    pts.extend(rng.random(d) for _ in range(16))
    return pts


def validate_family(fam: dict, feeder) -> dict:
    """Return a normalised copy of fam or raise FamilyError."""
    if not isinstance(fam, dict):
        raise FamilyError("a family is a JSON object")
    fam = copy.deepcopy(fam)
    for k in ("name", "reason", "expect", "base", "params"):
        if k not in fam:
            raise FamilyError(f"missing {k}")
    if not re.fullmatch(r"[a-z0-9_]{3,48}", str(fam["name"])):
        raise FamilyError("name: 3-48 characters of a-z, 0-9 and _")
    if not isinstance(fam["reason"], str) or len(fam["reason"].split()) < 6:
        raise FamilyError("reason: say in a sentence why this could fool the relay")
    if fam["expect"] not in EXPECTS:
        raise FamilyError(f"expect must be one of {EXPECTS}")
    base = fam["base"]
    if not isinstance(base, dict) or not isinstance(base.get("events"), list) or not base["events"]:
        raise FamilyError("base: a scenario with at least one event")
    if base.get("feeder") not in DEV_FEEDERS:
        raise FamilyError(f"feeder {base.get('feeder')!r} is not a dev feeder: the storm-maker uses {DEV_FEEDERS} only")
    if base["feeder"] != feeder.name:
        raise FamilyError("feeder mismatch")
    base.setdefault("seed", int(fam.get("seed", 1)))
    base["id"] = f"storm-{fam['name']}"
    params = fam["params"]
    if not isinstance(params, list) or not 1 <= len(params) <= MAX_PARAMS:
        raise FamilyError(f"params: 1 to {MAX_PARAMS} parameters")
    seen = set()
    for p in params:
        if not isinstance(p, dict) or "at" not in p or "lo" not in p or "hi" not in p:
            raise FamilyError("each parameter needs at, lo and hi")
        path = _parse_path(str(p["at"]))
        if p["at"] in seen:
            raise FamilyError(f"parameter {p['at']} given twice")
        seen.add(p["at"])
        lo, hi = p["lo"], p["hi"]
        if not all(isinstance(v, (int, float)) and math.isfinite(v) for v in (lo, hi)) or not lo < hi:
            raise FamilyError(f"{p['at']}: need finite lo < hi")
        after = p.get("after")
        if after is not None:
            if path[-1] != "t" or not isinstance(after, int) or not 0 <= after < len(base["events"]) \
                    or after == path[1]:
                raise FamilyError(f"{p['at']}: 'after' names another event's index and only applies to t")
            if lo < -T_OFFSET_MAX or hi > T_OFFSET_MAX:
                raise FamilyError(f"{p['at']}: offset outside +-{T_OFFSET_MAX} s")
        else:
            rlo, rhi = _field_range(base, path)
            if (rlo is not None and lo < rlo - 1e-12) or (rhi is not None and hi > rhi + 1e-12):
                raise FamilyError(f"{p['at']}: range [{lo}, {hi}] outside the physical range [{rlo}, {rhi}]")
        p.setdefault("log", False)
        p.setdefault("int", False)
        if p["log"] and lo <= 0:
            raise FamilyError(f"{p['at']}: a log range needs lo > 0")
    try:
        exp = scn.expected(scn.validate(base, feeder))
    except scn.ScenarioError as e:
        raise FamilyError(f"base scenario: {e}") from None
    if exp != fam["expect"]:
        raise FamilyError(f"expect {fam['expect']!r} but the scenario language says {exp!r}")
    for ev in base["events"]:
        if ev.get("kind") == "break":
            sp = next(s for s in feeder.spans if s.name == ev["span"])
            if not feeder.covered(sp, ev["phase"]):
                raise FamilyError(f"break on {ev['span']} phase {ev['phase']} has no far-end node downstream: "
                                  "that is the published blind zone, not a case to search")
    fam["base"] = base
    for u in _probe_points(len(params)):
        sc = decode(fam, u)
        try:
            scn.validate(sc, feeder)
        except scn.ScenarioError as e:
            raise FamilyError(f"parameter point {np.round(u, 3).tolist()}: {e}") from None
        why = admissible(sc)
        if why:
            raise FamilyError(f"parameter point {np.round(u, 3).tolist()}: {why}")
        if scn.expected(sc) != fam["expect"]:
            raise FamilyError("a parameter point changes what the relay should do")
    return fam


def value(p: dict, u: float) -> float:
    u = min(1.0, max(0.0, float(u)))
    lo, hi = float(p["lo"]), float(p["hi"])
    v = math.exp(math.log(lo) + u * (math.log(hi) - math.log(lo))) if p.get("log") else lo + u * (hi - lo)
    if p.get("int"):
        v = int(round(v))
    return v


def decode(fam: dict, u) -> dict:
    """The scenario at point u of [0, 1]^d (d = number of parameters)."""
    sc = copy.deepcopy(fam["base"])
    rel = []
    for p, x in zip(fam["params"], u):
        path = _parse_path(str(p["at"]))
        v = value(p, x)
        if p.get("after") is not None:
            rel.append((path, p["after"], v))
        else:
            _set(sc, path, round(v, 6) if isinstance(v, float) else v)
    for path, after, dt in rel:
        _set(sc, path, round(sc["events"][after]["t"] + dt, 6))
    sc["id"] = f"storm-{fam['name']}-{point_key(sc)}"
    return sc


def point_key(sc: dict) -> str:
    body = {k: v for k, v in sc.items() if k != "id"}
    return hashlib.sha256(json.dumps(body, sort_keys=True).encode()).hexdigest()[:10]


def load_families(paths: list[str], feeder_of) -> tuple[list[dict], list[dict]]:
    """Load and validate family files (each a family or a list of them).
    Returns (valid families, rejections with reasons)."""
    good, bad = [], []
    for path in paths:
        with open(path, encoding="utf-8") as fh:
            data = json.load(fh)
        for fam in data if isinstance(data, list) else [data]:
            try:
                fd = fam.get("base", {}).get("feeder") if isinstance(fam, dict) else None
                if fd not in DEV_FEEDERS:
                    raise FamilyError(f"feeder {fd!r} is not a dev feeder")
                good.append(validate_family(fam, feeder_of(fd)))
            except FamilyError as e:
                bad.append({"file": path, "name": fam.get("name") if isinstance(fam, dict) else None,
                            "why": str(e)})
    return good, bad
