"""The detector soak: clip chaining, the library format and the soak tool."""
import json
import math
import os
import subprocess

import numpy as np
import pytest

from host.eval import pipeline, settings, soak
from host.sim import synth

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SOAK = os.path.join(ROOT, "build", "host", "soak")
PHASES = [7, 6, 7, 7]
VTHR = [1441.0, 1441.0, 166.0, 1441.0]


def quiet_wave(seconds: float, amps: float, f_hz: float = 50.0, dead_node: int | None = None,
               dead_from: float = 0.0) -> dict:
    """A balanced load at constant current, with far-end messages every 4 ms per node."""
    n = int(seconds * synth.FS)
    t = np.arange(n) / synth.FS
    x = np.zeros((n, 8), dtype=np.int32)
    for p in range(3):
        ang = 2 * math.pi * f_hz * t - p * 2 * math.pi / 3
        x[:, p] = np.round(amps * 1000 * math.sqrt(2) * np.sin(ang - 0.3)).astype(np.int32)
        x[:, 4 + p] = np.round(2400 * 100 * math.sqrt(2) * np.sin(ang)).astype(np.int32)
    vp = []
    for k in range(int(seconds / 0.004)):
        ts = k * 0.004
        for node, ph in enumerate(PHASES):
            dead = dead_node == node and ts >= dead_from
            vp.append((ts + 0.0005 * node, node, 0 if dead else ph, [0, 0, 0] if dead else [2400000] * 3))
    return {"samples": x, "vpres": vp, "farend_phases": PHASES, "farend_vthr": VTHR, "truth": {}}


def clip(cid: str, kind: str, wave: dict, t_first: float = 0.8) -> dict:
    return soak.with_masks({"id": cid, "kind": kind, "wave": wave, "quiet": soak.quiet_len(wave, t_first)})


def conf(tmp_path) -> str:
    p = tmp_path / "s.conf"
    p.write_text(settings.to_conf(settings.settings_for("ieee13", "full"), "test"))
    return str(p)


def run_soak(lib: str, cfg: str, hours: float, seed: int = 1, gap: float = 2.0) -> subprocess.CompletedProcess:
    return subprocess.run([SOAK, lib, cfg, str(hours), str(seed), str(gap)], capture_output=True, text=True,
                          timeout=120)


def test_farend_mask_takes_the_last_message_of_each_node():
    vp = [(0.0, 0, 7, []), (0.1, 1, 6, []), (0.2, 0, 3, []), (0.5, 2, 7, [])]
    assert soak.farend_mask(vp, 0.0, 0.3) == [3, 6, 0, 0]
    assert soak.farend_mask(vp, 0.3, 1.0) == [0, 0, 7, 0]


def test_a_seam_may_restore_a_section_but_never_kill_one():
    normal, dead1 = [7, 6, 7, 7], [7, 0, 7, 7]
    assert soak.may_follow(normal, normal)
    assert soak.may_follow(dead1, normal)          # the section comes back: allowed
    assert soak.may_follow(dead1, dead1)
    assert not soak.may_follow(normal, dead1)      # a section lost at a seam looks like a break
    assert not soak.may_follow([7, 6, 7, 7], [7, 6, 3, 7])


def test_reachable_follows_the_far_end_picture():
    cs = [{"head": [7, 6, 7, 7], "tail": [7, 6, 7, 7]},      # normal switching
          {"head": [7, 6, 7, 7], "tail": [7, 0, 7, 7]},      # fuse blow kills node 1
          {"head": [7, 0, 7, 7], "tail": [7, 6, 7, 7]},      # cold load picks node 1 up
          {"head": [7, 6, 0, 7], "tail": [7, 6, 7, 7]}]      # nothing leaves node 2 dead
    assert soak.reachable(cs, [7, 6, 7, 7]) == {0, 1, 2}
    assert soak.reachable(cs[:1] + cs[2:], [7, 6, 7, 7]) == {0}


def test_quiet_head_is_whole_periods_and_loops_smoothly():
    w = quiet_wave(2.0, 300.0, f_hz=50.02)
    q = soak.quiet_len(w, 0.8)
    assert 0 < q <= int(0.7 * synth.FS)
    x = w["samples"].astype(np.int64)
    typical = np.abs(np.diff(x[:q], axis=0)).max()
    assert np.abs(x[q] - x[0]).max() <= typical        # sample q is what follows q-1: the loop has no step
    assert soak.quiet_len(w, 0.15) == 0                 # too little before the event


@pytest.mark.skipif(not os.path.exists(SOAK), reason="host build missing")
def test_soak_runs_quiet_clips_without_a_trip_and_without_growing(tmp_path):
    cs = [clip("a", "load_step", quiet_wave(2.0, 300.0, 50.01)),
          clip("b", "cap_switch", quiet_wave(1.5, 250.0, 49.98))]
    lib = str(tmp_path / "lib.msk")
    info = soak.write_library(lib, cs, soak.start_state(cs))
    assert info["kinds"] == ["cap_switch", "load_step"]
    r = run_soak(lib, conf(tmp_path), 0.02)
    assert r.returncode == 0, r.stderr
    out = json.loads(r.stdout)
    assert out["samples"] == round(0.02 * 3600 * synth.FS)
    assert out["trips"] == 0 and out["trip_list"] == []
    assert out["seams"] > 5 and out["restorations"] == 0
    assert sum(v["played"] for v in out["clips"].values()) == out["seams"]
    assert out["rss_kb_after"] - out["rss_kb_before"] < 1024
    # the same seed gives the same stream
    again = json.loads(run_soak(lib, conf(tmp_path), 0.02).stdout)
    assert {k: again[k] for k in ("samples", "seams", "events", "trips")} == \
           {k: out[k] for k in ("samples", "seams", "events", "trips")}


@pytest.mark.skipif(not os.path.exists(SOAK), reason="host build missing")
def test_soak_chains_a_dead_section_only_after_a_clip_that_leaves_it_dead(tmp_path):
    normal = clip("n", "load_step", quiet_wave(2.0, 300.0))
    fuse = clip("f", "fuse_blow", quiet_wave(2.0, 300.0, dead_node=1, dead_from=1.5))
    cold = clip("c", "cold_load", quiet_wave(2.0, 300.0, dead_node=1, dead_from=0.0))
    assert fuse["tail"] == [7, 0, 7, 7] and cold["head"] == [7, 0, 7, 7]
    cold["tail"] = [7, 6, 7, 7]                     # the pickup brings the section back
    lib = str(tmp_path / "lib.msk")
    soak.write_library(lib, [normal, fuse, cold], [7, 6, 7, 7])
    out = json.loads(run_soak(lib, conf(tmp_path), 0.05, seed=3).stdout)
    played = {k: v["played"] for k, v in out["clips"].items()}
    assert played["fuse_blow"] > 0
    assert played["cold_load"] <= played["fuse_blow"]   # only ever right after a fuse blow


@pytest.mark.skipif(not os.path.exists(SOAK), reason="host build missing")
def test_soak_refuses_a_bad_library_and_a_dead_end(tmp_path):
    cs = [clip("a", "load_step", quiet_wave(2.0, 300.0))]
    lib = str(tmp_path / "lib.msk")
    soak.write_library(lib, cs, soak.start_state(cs))
    data = open(lib, "rb").read()
    bad = tmp_path / "bad.msk"
    bad.write_bytes(data[:-10])
    r = run_soak(str(bad), conf(tmp_path), 0.001)
    assert r.returncode == 1 and "bad library" in r.stderr
    bad.write_bytes(b"XXXX" + data[4:])
    assert run_soak(str(bad), conf(tmp_path), 0.001).returncode == 1
    # a start state no clip may follow: refused, not looped forever
    soak.write_library(lib, cs, [7, 7, 7, 7])
    r = run_soak(lib, conf(tmp_path), 0.001)
    assert r.returncode == 1 and "no clip can follow" in r.stderr
    assert run_soak(lib, str(tmp_path / "missing.conf"), 0.001).returncode == 1


def test_overload_trips_are_counted_apart():
    from host.eval import soak
    pu = {"heavy": (1.05, 0.8), "light": (0.95, 0.5), "residual": (0.9, 1.2)}
    trips = [{"clip": "heavy", "cause": "oc51", "near_seam": 0, "in_quiet": 1},
             {"clip": "heavy", "cause": "oc51n", "near_seam": 0, "in_quiet": 1},     # 51N under its pickup: false
             {"clip": "light", "cause": "oc51", "near_seam": 0, "in_quiet": 1},      # under pickup: false
             {"clip": "residual", "cause": "oc51n", "near_seam": 0, "in_quiet": 1},
             {"clip": "heavy", "cause": "break_far", "near_seam": 1, "in_quiet": 0}]  # never an overload trip
    for t in trips:
        t["kind"] = "k"
    run = {"hours": 1.0, "samples": 1, "seams": 1, "restorations": 0, "events": 5, "trips": len(trips),
           "trip_list": trips, "rss_kb_after": 0, "rss_kb_before": 0, "engine_ns_per_sample": 1.0,
           "engine_worst_ms_per_signal_second": 0.1, "clips": {}}
    s = soak.summarise([run], 1.0, pu)
    assert s["trips"] == 5 and s["overload_trips"] == 2 and s["false_trips"] == 3
    assert s["false_trips_by_cause"] == {"break_far": 1, "oc51": 1, "oc51n": 1}
    assert s["false_trips_break_detector"] == 1 and s["overload_clips"] == ["heavy", "residual"]
