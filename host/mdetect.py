"""Python binding for the detection library (build/qnx/libmdetect.so).

The shared library is built from the same object files as the static library
feederd links, so the host evaluation, the storm-maker and the labeller
features run the relay's own code, not a re-implementation.
"""
from __future__ import annotations

import ctypes as C
import os
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
NFEAT = 40
MAX_FAREND = 4

CAUSES = ["none", "break_farend", "break_single", "break_deadline", "hif_ground",
          "oc50", "oc51", "oc50n", "oc51n", "negseq_46bc"]
MODES = {"full": 0, "single": 1, "base_51": 2, "base_46bc": 3}
PATH_BITS = ["drop_a", "drop_b", "drop_c", "v_healthy", "oc_recent", "farend_lost", "farend_present",
             "farend_stale", "single_ended", "burst", "deadline", "hif", "farend_event", "v_dip",
             "three_phase", "no_drop", "fault_rise"]


class Decision(C.Structure):
    _fields_ = [("trip", C.c_bool), ("cause", C.c_int), ("phases", C.c_uint8),
                ("sample_event", C.c_uint64), ("sample_decision", C.c_uint64),
                ("margin", C.c_float), ("path", C.c_uint32)]

    def to_dict(self) -> dict:
        return {"trip": bool(self.trip), "cause": CAUSES[self.cause] if 0 <= self.cause < len(CAUSES) else "unknown",
                "phases": int(self.phases), "sample_event": int(self.sample_event),
                "sample_decision": int(self.sample_decision), "margin": float(self.margin),
                "path": [n for k, n in enumerate(PATH_BITS) if self.path >> k & 1]}


class ReplayResult(C.Structure):
    _fields_ = [("trip", Decision), ("first_event", Decision), ("n_events", C.c_uint32),
                ("feat_valid", C.c_bool), ("feat", C.c_float * NFEAT), ("samples", C.c_uint64),
                ("closest", Decision), ("n_closed", C.c_uint32)]


class VpresMsg(C.Structure):
    _fields_ = [("t_ns", C.c_uint64), ("node", C.c_uint8), ("present", C.c_uint8),
                ("rms_mv", C.c_int32 * 3)]


class FarendCfg(C.Structure):
    _fields_ = [("n_nodes", C.c_uint8), ("phases", C.c_uint8 * MAX_FAREND),
                ("v_thr", C.c_float * MAX_FAREND)]


def _lib_path() -> Path:
    env = os.environ.get("MIDAIR_LIBMDETECT")
    if env:
        return Path(env)
    return ROOT / "build" / "qnx" / "libmdetect.so"


_lib = None


def lib():
    global _lib
    if _lib is None:
        p = _lib_path()
        if not p.exists():
            raise FileNotFoundError(f"{p} not built: run 'make build'")
        L = C.CDLL(str(p))
        L.md_abi_size.restype = C.c_size_t
        L.md_abi_size.argtypes = [C.c_int]
        L.md_settings_default.argtypes = [C.c_void_p]
        L.md_settings_set.argtypes = [C.c_void_p, C.c_char_p, C.c_double]
        L.md_settings_get.argtypes = [C.c_void_p, C.c_char_p, C.POINTER(C.c_double)]
        L.md_settings_name.restype = C.c_char_p
        L.md_settings_name.argtypes = [C.c_uint]
        L.md_replay.argtypes = [C.c_void_p, C.POINTER(FarendCfg), C.c_void_p, C.c_uint64,
                                C.POINTER(VpresMsg), C.c_uint32, C.POINTER(ReplayResult)]
        for k, t in ((1, Decision), (2, ReplayResult), (3, VpresMsg), (4, FarendCfg)):
            if L.md_abi_size(k) != C.sizeof(t):
                raise RuntimeError(f"ABI mismatch for {t.__name__}: C {L.md_abi_size(k)} vs ctypes {C.sizeof(t)}")
        _lib = L
    return _lib


def setting_names() -> list[str]:
    L = lib()
    out, i = [], 0
    while True:
        n = L.md_settings_name(i)
        if not n:
            return out
        out.append(n.decode())
        i += 1


class Settings:
    """md_settings as an opaque C buffer, set by name."""

    def __init__(self, values: dict | None = None):
        L = lib()
        self.buf = C.create_string_buffer(L.md_abi_size(0))
        L.md_settings_default(self.buf)
        for k, v in (values or {}).items():
            self[k] = v

    def __setitem__(self, name: str, v):
        if name == "mode" and isinstance(v, str):
            v = MODES[v]
        if lib().md_settings_set(self.buf, name.encode(), float(v)) != 0:
            raise ValueError(f"setting {name}={v!r} refused")

    def __getitem__(self, name: str) -> float:
        out = C.c_double()
        if lib().md_settings_get(self.buf, name.encode(), C.byref(out)) != 0:
            raise KeyError(name)
        return out.value

    def to_dict(self) -> dict:
        return {n: self[n] for n in setting_names()}


def replay(settings: Settings | dict, samples: np.ndarray, vpres=(), farend_phases=(), farend_vthr=()) -> dict:
    """Run one feeder's samples (n, 8) int32 and far-end messages through the engine."""
    L = lib()
    st = settings if isinstance(settings, Settings) else Settings(settings)
    x = np.ascontiguousarray(samples, dtype=np.int32)
    if x.ndim != 2 or x.shape[1] != 8:
        raise ValueError("samples must be (n, 8) int32")
    cfg = FarendCfg()
    cfg.n_nodes = len(farend_phases)
    if cfg.n_nodes > MAX_FAREND:
        raise ValueError("at most 4 far-end nodes")
    for i, ph in enumerate(farend_phases):
        cfg.phases[i] = int(ph)
        cfg.v_thr[i] = float(farend_vthr[i]) if i < len(farend_vthr) else 0.0
    msgs = (VpresMsg * max(1, len(vpres)))()
    for i, (t_s, node, present, rms) in enumerate(vpres):
        m = msgs[i]
        m.t_ns = int(round(t_s * 1e9))
        m.node = int(node)
        m.present = int(present)
        for p in range(3):
            m.rms_mv[p] = int(rms[p])
    res = ReplayResult()
    rc = L.md_replay(st.buf, C.byref(cfg), x.ctypes.data, x.shape[0], msgs, len(vpres), C.byref(res))
    if rc != 0:
        raise ValueError("md_replay refused its arguments")
    return {"trip": res.trip.to_dict(), "first_event": res.first_event.to_dict(), "n_events": int(res.n_events),
            "features": list(res.feat) if res.feat_valid else None, "samples": int(res.samples),
            "closest": res.closest.to_dict() if res.n_closed else None, "n_closed": int(res.n_closed)}
