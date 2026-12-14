"""The far-end firmware's presence rule (firmware/farend/fe_logic.c) gives the
same present bits as the simulator's far-end model (host/sim/synth.py) on
random three-phase voltages: dips, dead phases, back-fed phases, noise."""
import ctypes
import math
import os

import numpy as np
import pytest

from conftest import ROOT
from host.sim import synth

LIB = os.path.join(ROOT, "build", "libmdfw.so")
HALF = 40


class FeCfg(ctypes.Structure):
    _fields_ = [("phases", ctypes.c_uint8), ("v_ln_nom_mv", ctypes.c_int32), ("pu_thr_milli", ctypes.c_uint16)]


class FeState(ctypes.Structure):
    _fields_ = [("c", FeCfg), ("thr_ln_sq", ctypes.c_int64), ("thr_ll_sq", ctypes.c_int64),
                ("sq", ctypes.c_int64 * 3), ("ll", ctypes.c_int64 * 3), ("n", ctypes.c_uint),
                ("since_send", ctypes.c_uint), ("evaluated", ctypes.c_bool), ("present", ctypes.c_uint8),
                ("rms_mv", ctypes.c_int32 * 3), ("evals", ctypes.c_uint32), ("changes", ctypes.c_uint32)]


def sim_rule(fw: np.ndarray, mask: int, v_nom: float) -> np.ndarray:
    """The simulator's rule, written out as in synth.py (half-cycle windows from sample 0)."""
    n = fw.shape[0]
    evals = np.arange(HALF, n + 1, HALF)
    sq = fw ** 2
    cs = np.vstack([np.zeros((1, 3)), np.cumsum(sq, axis=0)])
    rms = np.sqrt(np.maximum(cs[evals] - cs[evals - HALF], 0.0) / HALF)
    cfg = [p for p in range(3) if mask >> p & 1]
    mag = {p: rms[:, p] > synth.PRESENT_PU * v_nom for p in cfg}
    ok = dict(mag)
    for a in cfg:
        for b in cfg:
            if b <= a:
                continue
            d = (fw[:, a] - fw[:, b]) ** 2
            cd = np.concatenate([[0.0], np.cumsum(d)])
            ll = np.sqrt(np.maximum(cd[evals] - cd[evals - HALF], 0.0) / HALF)
            bad = mag[a] & mag[b] & ~(ll > synth.PRESENT_PU * math.sqrt(3) * v_nom)
            ok[a] = ok[a] & ~bad
            ok[b] = ok[b] & ~bad
    out = np.zeros(len(evals), int)
    for p in cfg:
        out |= ok[p].astype(int) << p
    return out, rms


@pytest.mark.skipif(not os.path.exists(LIB), reason="needs the host build")
def test_firmware_matches_simulator():
    lib = ctypes.CDLL(LIB)
    lib.fe_init.argtypes = [ctypes.POINTER(FeState), ctypes.POINTER(FeCfg)]
    lib.fe_sample.argtypes = [ctypes.POINTER(FeState), ctypes.POINTER(ctypes.c_int32 * 3)]
    lib.fe_sample.restype = ctypes.c_uint
    rng = np.random.default_rng(20261215)
    compared = differ = near = 0
    for case in range(300):
        v_nom = float(rng.choice([7200.0, 2400.0, 277.0, 8.5]))      # volts, phase to neutral
        mask = int(rng.choice([7, 7, 7, 3, 5, 6, 1, 2, 4]))
        n = HALF * 30
        t = np.arange(n) / 4000.0
        f = rng.uniform(49.8, 50.2)
        amp = rng.uniform(0.3, 1.1, 3)
        ang = np.array([0.0, -2 * np.pi / 3, 2 * np.pi / 3]) + rng.normal(0, 0.05, 3)
        kind = rng.integers(0, 4)
        if kind == 1:                       # one phase dead from a random point
            k = rng.integers(0, 3)
            amp_t = np.tile(amp, (n, 1))
            amp_t[rng.integers(0, n):, k] = rng.uniform(0, 0.05)
        elif kind == 2:                     # one phase back-fed in phase with a neighbour
            k = rng.integers(0, 3)
            ang[k] = ang[(k + 1) % 3] + rng.normal(0, 0.1)
            amp_t = np.tile(amp, (n, 1))
        else:
            amp_t = np.tile(amp, (n, 1))
        fw = np.sqrt(2) * v_nom * amp_t * np.sin(2 * np.pi * f * t[:, None] + ang[None, :])
        fw += rng.normal(0, 0.002 * v_nom, fw.shape)
        fw_mv = np.round(fw * 1000.0)
        want, rms = sim_rule(fw_mv / 1000.0, mask, v_nom)
        st = FeState()
        cfg = FeCfg(mask, int(round(v_nom * 1000)), 600)
        lib.fe_init(ctypes.byref(st), ctypes.byref(cfg))
        got = []
        buf = (ctypes.c_int32 * 3)()
        for i in range(n):
            buf[0], buf[1], buf[2] = (int(x) for x in fw_mv[i])
            lib.fe_sample(ctypes.byref(st), ctypes.byref(buf))
            if (i + 1) % HALF == 0:
                got.append(st.present)
        got = np.array(got)
        # windows within 0.2 % of a threshold may round either way (integer mV vs float)
        thr = synth.PRESENT_PU * v_nom
        edge = np.any(np.abs(rms - thr) < 0.002 * thr, axis=1)
        compared += int((~edge).sum())
        near += int(edge.sum())
        differ += int(((got != want) & ~edge).sum())
    assert compared > 8000
    assert differ == 0, f"{differ} of {compared} half cycles differ"
