"""Simulator: validation, determinism and physical sanity."""
import math

import numpy as np
import pytest

from host.sim import render, scenario as scn, solve, synth
from host.sim.feeders import Feeder, free_fall_s


@pytest.fixture(scope="module")
def f13():
    return render.feeder("ieee13")


def brk(seed=1, **kw):
    ev = {"t": 0.8, "kind": "break", "span": "632670", "phase": 2, "height_m": 9.0, "surface": "wet_grass"}
    ev.update(kw)
    return {"id": "x", "feeder": "ieee13", "seed": seed, "duration_s": 3.0, "load_scale": 1.0, "events": [ev]}


def test_feeder_topology(f13):
    s = f13.summary()
    assert s["relay_line"] == "line.650632"
    assert s["spans"] == 11 and s["span_phases"] == 26
    assert len(s["farends"]) == 4


def test_validator_rejects(f13):
    bad = [
        {**brk(), "load_scale": 5.0},
        {**brk(), "events": [{"t": 0.8, "kind": "break", "span": "nope", "phase": 1}]},
        {**brk(), "events": [{"t": 0.8, "kind": "break", "span": "684611", "phase": 1}]},  # 611 is phase C only
        {**brk(), "events": [{"t": 2.95, "kind": "break", "span": "632670", "phase": 1}]},
        {**brk(), "events": [{"t": 0.8, "kind": "break", "span": "632670", "phase": 1, "height_m": 40}]},
        {**brk(), "events": [{"t": 0.8, "kind": "load_step", "bus": "632", "kw_frac": 0.9}]},
        {**brk(), "events": [{"t": 0.8, "kind": "teleport"}]},
        {**brk(), "seed": -1},
    ]
    for sc in bad:
        with pytest.raises(scn.ScenarioError):
            scn.validate(sc, f13)


def test_same_seed_same_samples(f13):
    _, a = render.run(brk(seed=7))
    _, b = render.run(brk(seed=7))
    _, c = render.run(brk(seed=8))
    assert np.array_equal(a["samples"], b["samples"])
    assert a["vpres"] == b["vpres"]
    assert not np.array_equal(a["samples"], c["samples"])


def rms_a(s, t0, t1, ch):
    seg = s[int(t0 * 4000):int(t1 * 4000), ch].astype(float) / 1000.0
    return math.sqrt(np.mean(seg ** 2))


def test_break_physics(f13):
    sc, out = render.run(brk(seed=3))
    s, tr = out["samples"], out["truth"]
    assert tr["kind"] == "break" and tr["covered"]
    assert tr["t_interrupt"] >= tr["t_break"]
    assert tr["t_interrupt"] - tr["t_break"] < 0.015 + 0.0101       # arc <= 15 ms then the next current zero
    assert abs(tr["t_land"] - tr["t_break"] - free_fall_s(9.0)) < 1e-9
    assert rms_a(s, 1.0, 1.5, 1) < 0.6 * rms_a(s, 0.2, 0.7, 1)         # phase B current falls
    assert abs(rms_a(s, 1.0, 1.5, 0) / rms_a(s, 0.2, 0.7, 0) - 1) < 0.15  # phase A barely moves
    # ground truth slots
    assert np.all(s[: int(0.8 * 4000), 7] == 0) and np.all(s[int(0.8 * 4000) + 1:, 7] == 1)
    assert rms_a(s, 2.5, 3.0, 3) > 1.0                                  # arc current after landing on wet grass
    # far end: node 0 (bus 680) loses phase B within 30 ms of the interruption
    lost = [m for m in out["vpres"] if m[1] == 0 and not (m[2] & 2) and m[0] > tr["t_break"]]
    assert lost and lost[0][0] - tr["t_interrupt"] < 0.030
    pres = [m for m in out["vpres"] if m[1] == 0 and m[0] < tr["t_break"]]
    assert all(m[2] == 7 for m in pres)


def test_dry_asphalt_no_ground_current(f13):
    _, out = render.run(brk(seed=4, surface="dry_asphalt"))
    assert np.all(out["samples"][:, 3] == 0)


def test_hinged_fall_matches_rigid_rod():
    # L = h: the tip swings through 90 degrees; t = sqrt(L/3g) * integral(0..pi/2) dtheta/sqrt(sin theta)
    from scipy.integrate import quad
    L = 9.0
    exact = math.sqrt(L / (3 * 9.81)) * quad(lambda th: 1 / math.sqrt(math.sin(th)), 0, math.pi / 2)[0]
    assert abs(solve.hinged_fall_s(9.0, 9.0 + 1e-9) - exact) < 0.01
    assert solve.hinged_fall_s(9.0, 9.0 + 1e-9) > free_fall_s(9.0)
    assert solve.hinged_fall_s(9.0, 60.0) < free_fall_s(9.0)


@pytest.mark.parametrize("ev", [
    {"t": 0.6, "kind": "load_step", "bus": "675", "kw_frac": 0.1, "on": True},
    {"t": 0.6, "kind": "load_step", "bus": "675", "kw_frac": 0.1, "on": False},
    {"t": 0.6, "kind": "motor_start", "bus": "675", "hp": 200},
    {"t": 0.6, "kind": "cap_switch", "bus": "675", "kvar": 300, "on": True},
    {"t": 0.6, "kind": "der_trip", "bus": "680", "kw_frac": 0.2},
    {"t": 0.6, "kind": "fuse_blow", "span": "684611", "phase": 3},
    {"t": 0.6, "kind": "cold_load", "span": "671684"},
    {"t": 0.6, "kind": "fault_main", "bus": "671", "phases": [1], "r_ohm": 0.5},
])
def test_every_event_kind_renders(f13, ev):
    sc = {"id": "k", "feeder": "ieee13", "seed": 11, "duration_s": 2.5, "events": [ev]}
    sc2, out = render.run(sc)
    assert out["samples"].shape == (10000, 8)
    assert scn.expected(sc2) in ("none", "oc")
    before = rms_a(out["samples"], 0.1, 0.5, 0) + rms_a(out["samples"], 0.1, 0.5, 2)
    after = rms_a(out["samples"], 2.0, 2.5, 0) + rms_a(out["samples"], 2.0, 2.5, 2)
    if ev["kind"] == "fault_main":
        assert rms_a(out["samples"], 1.0, 1.5, 0) > 3 * rms_a(out["samples"], 0.1, 0.5, 0)
    else:
        assert after > 0.3 * before


def test_mdw_roundtrip(tmp_path, f13):
    import struct
    _, out = render.run(brk(seed=5))
    p = tmp_path / "x.mdw"
    render.write_mdw(str(p), [out])
    b = p.read_bytes()
    assert b[:4] == b"MDW1"
    ver, nf, ns, fs = struct.unpack("<IIII", b[4:20])
    assert (ver, nf, ns, fs) == (1, 1, 12000, 4000)
    hdr = struct.unpack("<B4B4BB2xd", b[20:40])
    assert hdr[0] == 4 and hdr[9] == 2 and hdr[10] == 0.8
    s = np.frombuffer(b[40:40 + ns * 8 * 4], dtype="<i4").reshape(ns, 8)
    assert np.array_equal(s, out["samples"])
