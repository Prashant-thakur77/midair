"""The Python binding runs the relay's own C code: check its layout, its DSP
against numpy, and that the C replay tool and the binding agree exactly."""
import ctypes as C
import json
import os
import subprocess

import numpy as np
import pytest

from host import mdetect
from host.eval import runner, settings as st

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEV = os.path.join(ROOT, "data", "dev", "scenarios")
REPLAY = os.path.join(ROOT, "build", "host", "replay")

pytestmark = pytest.mark.skipif(not os.path.exists(os.path.join(ROOT, "build", "qnx", "libmdetect.so")),
                                reason="C library not built")


def test_settings_by_name():
    names = mdetect.setting_names()
    assert len(names) == len(set(names)) == 47
    s = mdetect.Settings({"mode": "single", "oc51_pickup_a": 123.0, "single_w2": -1.5})
    assert s["mode"] == 1 and s["oc51_pickup_a"] == 123.0 and s["single_w2"] == -1.5
    with pytest.raises(ValueError):
        s["deadline_ms"] = 1.5
    with pytest.raises(ValueError):
        s["no_such_setting"] = 1


def test_dft_matches_numpy():
    L = mdetect.lib()
    L.md_dft_init.argtypes = [C.c_void_p]
    L.md_dft_push.argtypes = [C.c_void_p, C.c_int32, C.c_uint64]
    L.md_dft_phasor.argtypes = [C.c_void_p, C.c_double]

    class Cplx(C.Structure):
        _fields_ = [("re", C.c_double), ("im", C.c_double)]
    L.md_dft_phasor.restype = Cplx
    buf = C.create_string_buffer(L.md_abi_size(6))
    L.md_dft_init(buf)
    rng = np.random.default_rng(3)
    x = rng.integers(-2_000_000, 2_000_000, 80 * 7 + 13)
    for n, v in enumerate(x):
        L.md_dft_push(buf, int(v), n)
    # window = last 80 samples, basis indexed by absolute sample number
    n0 = len(x) - 80
    w = x[n0:].astype(float)
    idx = np.arange(n0, len(x))
    ref = np.sqrt(2) / 80 * np.sum(w * np.exp(-2j * np.pi * idx / 80))
    p = L.md_dft_phasor(buf, 1.0)
    assert abs(complex(p.re, p.im) - ref) < 1e-6 * abs(ref) + 1e-3


def _scen(name):
    return os.path.join(DEV, name)


def test_replay_break_and_baseline():
    sc, out = runner.load_wave(_scen("dev-ieee13-brk-00000.json"))
    full = mdetect.replay(st.settings_for("ieee13", "full"), out["samples"], out["vpres"],
                          out["farend_phases"], out["farend_vthr"])
    assert full["trip"]["trip"] and full["trip"]["cause"] == "break_farend"
    t_dec = full["trip"]["sample_decision"] / 4000.0
    assert 0.0 < t_dec - out["truth"]["t_break"] < 0.06
    b51 = mdetect.replay(st.settings_for("ieee13", "base_51"), out["samples"], out["vpres"],
                         out["farend_phases"], out["farend_vthr"])
    assert not b51["trip"]["trip"] or b51["trip"]["sample_decision"] / 4000.0 > out["truth"]["t_land"]


def test_ground_truth_slots_ignored():
    sc, out = runner.load_wave(_scen("dev-ieee13-brk-00003.json"))
    s = st.settings_for("ieee13", "full")
    a = mdetect.replay(s, out["samples"], out["vpres"], out["farend_phases"], out["farend_vthr"])
    x = out["samples"].copy()
    x[:, 3] = 0
    x[:, 7] = 0
    b = mdetect.replay(s, x, out["vpres"], out["farend_phases"], out["farend_vthr"])
    assert a["trip"] == b["trip"]


@pytest.mark.skipif(not os.path.exists(REPLAY), reason="replay tool not built")
def test_replay_tool_agrees_with_binding(tmp_path):
    from host.sim import render
    names = ["dev-ieee13-brk-00010.json", "dev-ieee13-brk-00045.json"]
    results = []
    for nm in names:
        sc, out = runner.load_wave(_scen(nm))
        results.append(out)
    mdw = tmp_path / "two.mdw"
    render.write_mdw(str(mdw), results)
    conf = tmp_path / "relay.conf"
    s = st.settings_for("ieee13", "full")
    conf.write_text(st.to_conf(s, "test settings"))
    p = subprocess.run([REPLAY, "-c", str(conf), str(mdw)], capture_output=True, text=True, check=True)
    lines = [json.loads(ln) for ln in p.stdout.splitlines()]
    assert len(lines) == 2
    n = min(r["samples"].shape[0] for r in results)
    for k, out in enumerate(results):
        vp = [v for v in out["vpres"] if v[0] * 4000 < n]
        # the .mdw carries no presence thresholds, so compare with v_thr = 0
        b = mdetect.replay(s, out["samples"][:n], vp, out["farend_phases"], [0.0] * len(out["farend_phases"]))
        assert lines[k]["trip"]["trip"] == b["trip"]["trip"]
        assert lines[k]["trip"]["cause"] == b["trip"]["cause"]
        assert lines[k]["trip"]["sample_decision"] == b["trip"]["sample_decision"]


def test_path_bit_names_match_c():
    """event.json (C) and the evaluation rows (Python) name decision-path bits the same way."""
    import ctypes as C
    L = mdetect.lib()
    L.md_path_name.restype = C.c_char_p
    L.md_path_name.argtypes = [C.c_uint]
    assert [L.md_path_name(b).decode() for b in range(len(mdetect.PATH_BITS))] == mdetect.PATH_BITS
    assert L.md_path_name(len(mdetect.PATH_BITS)) is None
