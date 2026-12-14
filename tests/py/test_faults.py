"""The fault campaign's harness and the monolith build."""
import json
import os
import subprocess

import numpy as np
import pytest

from host.eval import faults, pipeline, runner
from host.sim import synth

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MONO = os.path.join(ROOT, "build", "qnx", "midair_mono")


def test_plan_is_paired_and_in_the_window():
    trials = faults.plan(3)
    assert len(trials) == 3 * len(faults.FAULTS) * 2
    keys = ("fault", "i", "scenario", "before_break_s", "power_cut_after_lock_s", "node_pick")
    iso = {tuple(t[k] for k in keys) for t in trials if t["build"] == "isolated"}
    mono = {tuple(t[k] for k in keys) for t in trials if t["build"] == "monolith"}
    assert iso == mono
    assert all(0.0 <= t["before_break_s"] <= faults.WINDOW_S for t in trials)
    assert faults.plan(3) == trials        # deterministic


def test_preroll_is_one_continuous_stream_with_the_break_moved():
    p = pipeline.pick(1)[0]
    _, w = runner.load_wave(p)
    tb = w["truth"]["t_break"]
    v, off = faults.with_preroll(w, tb)
    q = pipeline.quiet_part(w, tb)
    n = q["samples"].shape[0]
    assert off >= faults.PREROLL_S and abs(off * synth.FS / n - round(off * synth.FS / n)) < 1e-9
    assert v["samples"].shape[0] == round(off * synth.FS) + w["samples"].shape[0]
    assert np.array_equal(v["samples"][:n], q["samples"])
    assert np.array_equal(v["samples"][round(off * synth.FS):], w["samples"])
    assert v["truth"]["t_break"] == pytest.approx(tb + off)
    assert v["truth"]["t_land"] == pytest.approx(w["truth"]["t_land"] + off)
    ts = [x[0] for x in v["vpres"]]
    assert ts == sorted(ts)
    # the fault always lands inside the trial wave, never in the closing loop
    assert v["truth"]["t_break"] - faults.WINDOW_S > 0


def test_unplug_drops_one_node_from_the_moment_on():
    w = {"vpres": [(0.1, 0, 7, [1, 1, 1]), (0.5, 0, 7, [1, 1, 1]), (0.5, 1, 7, [1, 1, 1])]}
    assert faults.unplug(w, 0, 0.3)["vpres"] == [(0.1, 0, 7, [1, 1, 1]), (0.5, 1, 7, [1, 1, 1])]


def test_summary_counts_errors_and_lower_bounds():
    base = {"fault": "none", "build": "isolated", "i": 0, "scenario": "s", "opened": True,
            "dead_before_ground": True, "live_on_ground_s": 0.0, "blind_ms": 0.0, "wrong_closes": 0,
            "hmi_answers": True, "record_of_trip": True, "labelled_trip": True, "restarts": []}
    rows = [base, dict(base, i=1, opened=False, dead_before_ground=False, live_on_ground_s=3.0, blind_ms=1300.0),
            {"fault": "none", "build": "isolated", "i": 2, "scenario": "s", "error": "harness"}]
    s = faults.summarise(rows)["none"]["isolated"]
    assert s["trials"] == 3 and s["errors"] == 1 and s["dead_before_ground"] == 1 and s["never_opened"] == 1
    assert s["live_on_ground_s_total"] == 3.0 and s["blind_ms_max"] == 1300.0


def test_monolith_selftest_runs_every_module():
    r = subprocess.run([MONO, "--selftest"], capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, r.stdout + r.stderr
    for m in faults.MODULES:
        assert f"midair_mono: {m} selftest pass" in r.stdout


def test_monolith_refuses_unknown_modules():
    r = subprocess.run([MONO, "lockoutd", "--", "sh", "-c", "true"], capture_output=True, text=True, timeout=10)
    assert r.returncode == 2 and "unknown module 'sh'" in r.stderr


def test_one_trial_per_build_end_to_end(tmp_path):
    """Both builds close the feeder and trip the break; an HMI crash is contained only in the isolated build."""
    out = tmp_path / "f"
    r = subprocess.run(["python3", "-m", "host.eval.faults", "--per-fault", "1", "--faults", "none,hmi_crash",
                        "--workers", "4", "--out", str(out)], cwd=ROOT, capture_output=True, text=True, timeout=300)
    assert r.returncode == 0, r.stdout[-2000:] + r.stderr[-2000:]
    rows = {(x["fault"], x["build"]): x for x in map(json.loads, open(out / "trials.jsonl"))}
    for b in faults.BUILDS:
        assert rows[("none", b)]["dead_before_ground"], rows[("none", b)]
    iso = rows[("hmi_crash", "isolated")]
    assert iso["dead_before_ground"] and iso["blind_ms"] < 100 and [x["name"] for x in iso["restarts"]] == ["crewd"]
    mono = rows[("hmi_crash", "monolith")]
    assert [x["name"] for x in mono["restarts"]] == ["mono"]
