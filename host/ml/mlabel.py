"""The labeller's C inference on the host (ctypes to build/qnx/libmlabel.so,
the same object file the labeller process links) and an independent numpy
reference that reads the weights from labeller_weights.h and adds in the same
order. The two must agree bit for bit on the logits and the lost fraction.
"""
from __future__ import annotations

import ctypes
import os
import re

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
HEADER = os.path.join(ROOT, "qnx", "labeller", "labeller_weights.h")
NIN, NCLS = 40, 7


class LbOut(ctypes.Structure):
    _fields_ = [("logits", ctypes.c_float * NCLS), ("prob", ctypes.c_float * NCLS),
                ("lost_raw", ctypes.c_float), ("lost_frac", ctypes.c_float), ("cls", ctypes.c_int)]


def _lib_path() -> str:
    return os.environ.get("MIDAIR_MLABEL", os.path.join(ROOT, "build", "qnx", "libmlabel.so"))


_lib = None


def lib():
    global _lib
    if _lib is None:
        L = ctypes.CDLL(_lib_path())
        L.lb_infer.argtypes = [ctypes.POINTER(ctypes.c_float), ctypes.POINTER(LbOut)]
        L.lb_infer.restype = None
        L.lb_model_id.restype = ctypes.c_uint32
        L.lb_class_name.restype = ctypes.c_char_p
        L.lb_class_name.argtypes = [ctypes.c_int]
        assert L.lb_n_in() == NIN and L.lb_n_classes() == NCLS
        _lib = L
    return _lib


def model_id() -> str:
    return f"{lib().lb_model_id():08x}"


def classes() -> list[str]:
    return [lib().lb_class_name(k).decode() for k in range(NCLS)]


def infer(x) -> dict:
    """C inference of one 40-vector: logits, prob, lost_raw, lost_frac, cls."""
    xa = np.ascontiguousarray(x, dtype=np.float32)
    assert xa.shape == (NIN,)
    o = LbOut()
    lib().lb_infer(xa.ctypes.data_as(ctypes.POINTER(ctypes.c_float)), ctypes.byref(o))
    return {"logits": np.frombuffer(bytes(o.logits), dtype=np.float32).copy(),
            "prob": np.frombuffer(bytes(o.prob), dtype=np.float32).copy(),
            "lost_raw": np.float32(o.lost_raw), "lost_frac": float(o.lost_frac), "cls": int(o.cls)}


def infer_many(X) -> dict:
    rows = [infer(x) for x in np.asarray(X, dtype=np.float32)]
    return {"logits": np.stack([r["logits"] for r in rows]), "prob": np.stack([r["prob"] for r in rows]),
            "lost_raw": np.array([r["lost_raw"] for r in rows], dtype=np.float32),
            "lost_frac": np.array([r["lost_frac"] for r in rows]), "cls": np.array([r["cls"] for r in rows])}


# ---------------- reference from the header ----------------

def header_weights(path: str = HEADER) -> dict:
    text = open(path).read()
    out = {}
    for m in re.finditer(r"static const float (lb_\w+)((?:\[\d+\])+) = \{(.*?)\};", text, re.S):
        name, dims, body = m.group(1), m.group(2), m.group(3)
        shape = tuple(int(d) for d in re.findall(r"\[(\d+)\]", dims))
        vals = [float.fromhex(v.rstrip("f")) for v in re.findall(r"-?0x[0-9a-fA-Fp.+-]+f", body)]
        out[name[3:]] = np.array(vals, dtype=np.float32).reshape(shape)
    return out


def _layer(W, b, h, relu):
    acc = b.astype(np.float32).copy()
    for j in range(W.shape[1]):
        acc = (acc + (W[:, j] * h[j]).astype(np.float32)).astype(np.float32)
    return np.where(acc > 0, acc, np.float32(0)).astype(np.float32) if relu else acc


def reference(x, W: dict | None = None) -> tuple[np.ndarray, np.float32]:
    """Logits and raw lost fraction computed in the C order with float32."""
    W = W or header_weights()
    x = np.asarray(x, dtype=np.float32)
    xs = ((x - W["mean"]).astype(np.float32) / W["std"]).astype(np.float32)
    h1 = _layer(W["w1"], W["b1"], xs, True)
    h2 = _layer(W["w2"], W["b2"], h1, True)
    z = _layer(W["w3"], W["b3"], h2, False)
    r = _layer(W["wr"][None, :], W["br"], h2, False)
    return z, np.float32(r[0])
