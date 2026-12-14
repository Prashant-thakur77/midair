"""Real 22 kV vegetation high-impedance fault recordings for the ground stage.

Input: the compiled HDF5 of the Victorian vegetation conduction ignition tests
(hif_vegetation_dataset.h5, layout: test/<id>/{current_lf, voltage_lf, ...},
low-frequency channels at 100 kSa/s, attribute 'report_validity' per test).
Set MIDAIR_VEG_H5 to its path. A break event whose surface is
"recorded:<test id>" then lands on the recorded fault current instead of the
two-diode model: the current is resampled to 4 kHz and scaled from 22 kV to the
feeder's phase voltage, the same voltage scaling the model uses.

The recordings are held-out data: only heldout scenarios may use them.
"""
from __future__ import annotations

import math
import os

import numpy as np
from scipy.signal import resample_poly

FS_IN = 100_000
FS_OUT = 4000
V_LN_TEST = 22_000 / math.sqrt(3)


def h5_path() -> str | None:
    p = os.environ.get("MIDAIR_VEG_H5")
    return p if p and os.path.exists(p) else None


def list_tests(path: str) -> list[str]:
    import h5py
    with h5py.File(path, "r") as h:
        out = []
        for tid in sorted(h["test"].keys()):
            g = h["test"][tid]
            valid = g.attrs.get("report_validity", 1)
            if "current_lf" in g and bool(valid):
                out.append(tid)
        return out


def load_current(path: str, test_id: str) -> np.ndarray:
    import h5py
    with h5py.File(path, "r") as h:
        g = h["test"][test_id]
        return np.asarray(g["current_lf"][...], dtype=float).ravel()


def overlay(path: str, test_id: str, v_ln_target: float, n_out: int) -> np.ndarray:
    """Recorded fault current at 4 kHz, scaled to the target voltage, length n_out
    (repeated if the recording is shorter, truncated if longer)."""
    i = load_current(path, test_id)
    i = i - np.mean(i[: max(1, len(i) // 50)])        # remove the recorder's offset
    i4 = resample_poly(i, 1, FS_IN // FS_OUT)
    i4 *= v_ln_target / V_LN_TEST
    if len(i4) == 0:
        return np.zeros(n_out)
    reps = int(math.ceil(n_out / len(i4)))
    return np.tile(i4, reps)[:n_out]
