"""Storm-maker: physics validator, decoding, shrinker determinism, regression
suite, COMTRADE records, proposer plumbing, and the held-out guard."""
import copy
import json
import os
import subprocess
import sys

import pytest

from host.sim.render import feeder
from host.storm import family as fm
from host.storm import propose, regress, shrink

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BUILTIN = os.path.join(ROOT, "host", "storm", "families", "builtin.json")


def builtin():
    with open(BUILTIN) as fh:
        return json.load(fh)


def test_builtin_families_valid():
    good, bad = fm.load_families([BUILTIN], feeder)
    assert bad == [] and len(good) >= 10
    assert {f["expect"] for f in good} == {"break", "none"}


def _fam(name):
    return copy.deepcopy(next(f for f in builtin() if f["name"] == name))


@pytest.mark.parametrize("mutate,why", [
    (lambda f: f["base"].__setitem__("feeder", "ieee34"), "not a dev feeder"),
    (lambda f: f["base"].__setitem__("feeder", "ieee123"), "not a dev feeder"),
    (lambda f: f["params"][0].__setitem__("hi", 5000.0), "outside the physical range"),
    (lambda f: f["base"]["events"][1].__setitem__("span", "nowhere"), "unknown span"),
    (lambda f: f["base"]["events"][1].__setitem__("span", "684652"), "unknown span|blind zone|not on span"),
    (lambda f: f.__setitem__("expect", "none"), "scenario language says"),
    (lambda f: f["base"].__setitem__("duration_s", 4.0), "before"),
    (lambda f: f.__setitem__("reason", "because"), "reason"),
    (lambda f: f["params"].append({"at": "events.0.bus", "lo": 0, "hi": 1}), "cannot be searched"),
])
def test_validator_rejects(mutate, why):
    import re
    f = _fam("motor_backfeeds_open_phase")
    mutate(f)
    with pytest.raises(fm.FamilyError) as e:
        fm.validate_family(f, feeder("ieee13"))
    assert re.search(why, str(e.value)), str(e.value)


def test_uncovered_break_rejected():
    f = _fam("light_load_break")
    f["base"]["events"][0].update(span="684652", phase=1)
    with pytest.raises(fm.FamilyError, match="blind zone"):
        fm.validate_family(f, feeder("ieee13"))


def test_decode_ranges_and_offsets():
    f = fm.validate_family(_fam("break_inside_motor_inrush"), feeder("ieee13"))
    lo = fm.decode(f, [0.0] * 4)
    hi = fm.decode(f, [1.0] * 4)
    assert lo["events"][1]["t"] == pytest.approx(1.0 - 0.3) and hi["events"][1]["t"] == pytest.approx(1.3)
    assert lo["events"][1]["hp"] == pytest.approx(20.0) and hi["events"][1]["hp"] == pytest.approx(600.0)
    mid = fm.decode(f, [0.5] * 4)
    assert mid["events"][1]["hp"] == pytest.approx((20.0 * 600.0) ** 0.5, rel=1e-5)    # log scale
    assert fm.decode(f, [0.5] * 4) == mid and mid["id"].startswith("storm-break_inside_motor_inrush-")


def _toy_pred(sc):
    # "fools" when a motor of more than 100 hp is present and load is above 0.9
    return sc["load_scale"] > 0.9 and any(e["kind"] == "motor_start" and e["hp"] > 100 for e in sc["events"])


def test_shrinker_deterministic_and_minimal():
    sc = {"id": "x", "feeder": "ieee13", "seed": 77, "duration_s": 6.7, "load_scale": 1.23, "f_hz": 50.03,
          "events": [{"t": 0.61, "kind": "load_step", "bus": "675", "phases": [1], "kw_frac": 0.0731, "pf": 0.83, "on": False},
                     {"t": 1.37, "kind": "motor_start", "bus": "671", "phases": [1, 2, 3], "hp": 433.7,
                      "lr_mult": 6.81, "accel_s": 2.2, "pf_lr": 0.27}]}
    a, sa = shrink.shrink(sc, _toy_pred)
    b, sb = shrink.shrink(copy.deepcopy(sc), _toy_pred)
    assert a == b and sa == sb
    assert _toy_pred(a)
    assert len(a["events"]) == 1 and a["events"][0]["kind"] == "motor_start"
    assert a["f_hz"] == 50.0 and a["seed"] == 0 and a["duration_s"] == 2.0
    assert a["events"][0]["lr_mult"] == 6.0 and a["events"][0]["hp"] == 400.0   # no plain hp: rounded to one figure
    assert a["load_scale"] <= 1.0          # moved toward 1.0 as far as the predicate allows (> 0.9)


def test_shrinker_keeps_the_break():
    sc = {"id": "x", "feeder": "ieee13", "seed": 3, "duration_s": 6.0, "load_scale": 0.7, "f_hz": 50.0,
          "events": [{"t": 1.0, "kind": "break", "span": "632670", "phase": 3, "height_m": 9.0, "surface": "dry_sod"},
                     {"t": 1.1, "kind": "motor_start", "bus": "671", "phases": [1, 2, 3], "hp": 200.0}]}
    out, _ = shrink.shrink(sc, lambda s: True)
    assert [e["kind"] for e in out["events"]] == ["break"]


def test_explanation_words():
    ev = {"t": 1.0, "kind": "fuse_blow", "span": "645646", "phase": 3, "r_ohm": 8.0, "clear_cycles": 0.7}
    assert "8 ohm fault on phase C of span 645646" in regress.describe_event(ev)


def test_regression_suite():
    rows = regress.run_suite()
    known = regress.known_failing()
    for r in rows:
        if r["id"] in known:
            assert not r["fixed"], f"{r['id']} is listed as still failing but passes now: update known_failing.json"
        else:
            assert r["fixed"], f"{r['id']} ({r['family']}) fools the relay again: {r['outcome_now']}"
    assert set(known) <= {r["id"] for r in rows}


def test_regression_records_complete():
    import comtrade
    recs = regress.existing()
    assert recs, "the storm-maker has saved no regressions"
    for r in recs:
        for k in ("explanation", "detector", "scenario", "expected", "outcome_when_found", "reason"):
            assert r.get(k), (r["id"], k)
        assert len(r["detector"]["sha256_16"]) == 16 and r["detector"]["git"]
        ct = comtrade.Comtrade()
        ct.load(os.path.join(regress.REG_DIR, r["comtrade"][0]), os.path.join(regress.REG_DIR, r["comtrade"][1]))
        assert ct.analog_count == 6 and ct.status_count == 1 and ct.frequency == 50
        w = r["comtrade_window_s"]
        assert ct.total_samples == int(round((w[1] - w[0]) * 4000))


def test_prompt_is_dev_only():
    p = propose.build_prompt(feeder("ieee13"), builtin(), 4)
    assert "ieee13" in p and "ieee34" not in p and "ieee123" not in p and "heldout" not in p.lower()
    assert propose.extract_json('text ```json\n[{"a": 1}]\n``` more') == [{"a": 1}]
    assert propose.extract_json('here: [{"a": [2]}] done') == [{"a": [2]}]


def test_saved_proposals_validated():
    """Every family an LLM proposed was either accepted by the validator or
    rejected with a reason, never run unchecked."""
    from host.storm.__main__ import _families
    import glob
    files = glob.glob(os.path.join(propose.PROP_DIR, "*.json"))
    raw = []
    for p in files:
        with open(p) as fh:
            raw.append((p, json.load(fh)["families"]))
    good, bad, origin = _families(raw)
    n_raw = sum(len(r) for _, r in raw)
    assert len([g for g in good if origin[g["name"]] != "hand-written"]) + \
        len([b for b in bad if b["file"] in dict(raw)]) == n_raw


HOOK = r"""
import sys, os
def hook(ev, args):
    if ev == "open" and args and isinstance(args[0], (str, bytes, os.PathLike)):
        p = os.fsdecode(args[0])
        if "data/heldout" in os.path.abspath(p):
            os.write(2, ("HELDOUT-OPEN " + p + "\n").encode())
sys.addaudithook(hook)
sys.argv = ["host.storm", "search", "--budget", "8", "--max-found", "1", "--shrink-budget", "20", "--dry-run"]
import runpy
from host.sim import guard
guard.HELDOUT  # imported
runpy.run_module("host.storm", run_name="__main__")
"""


def test_storm_maker_never_reads_heldout(tmp_path):
    env = dict(os.environ, PYTHONPATH=ROOT)
    r = subprocess.run([sys.executable, "-c", HOOK], cwd=ROOT, env=env, capture_output=True, text=True, timeout=600)
    assert r.returncode == 0, r.stderr[-2000:]
    assert "HELDOUT-OPEN" not in r.stderr
    # and the guard is live inside the storm-maker: an attempt is refused
    probe = ("from host.sim import guard\nguard.enter_tuning('host.storm')\n"
             "import os\ntry:\n    open(os.path.join(guard.HELDOUT, 'x'))\nexcept guard.HeldoutAccess:\n    print('refused')\n")
    r2 = subprocess.run([sys.executable, "-c", probe], cwd=ROOT, env=env, capture_output=True, text=True)
    assert r2.stdout.strip() == "refused"
