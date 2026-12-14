"""Held-out guard: code that tunes anything must never read data/heldout.

Tuning entry points (storm-maker, threshold tuning, labeller training) call
enter_tuning() once. From then on any attempt in the same process to open a
file under data/heldout raises HeldoutAccess, and load_split("heldout", ...)
refuses with the caller's name.
"""
from __future__ import annotations

import builtins
import os

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
HELDOUT = os.path.join(ROOT, "data", "heldout")


class HeldoutAccess(PermissionError):
    pass


_tuning = None
_real_open = builtins.open


def refuse_heldout(caller: str):
    raise HeldoutAccess(f"{caller}: tuning code may not read data/heldout")


def _guarded_open(file, *args, **kwargs):
    try:
        path = os.path.abspath(os.fspath(file))
    except TypeError:
        return _real_open(file, *args, **kwargs)
    if path.startswith(HELDOUT + os.sep) or path == HELDOUT:
        refuse_heldout(_tuning or "tuning")
    return _real_open(file, *args, **kwargs)


def enter_tuning(caller: str):
    """Install the guard for the rest of this process."""
    global _tuning
    _tuning = caller
    builtins.open = _guarded_open
    _real_listdir = os.listdir

    def guarded_listdir(path="."):
        p = os.path.abspath(os.fspath(path))
        if p.startswith(HELDOUT):
            refuse_heldout(caller)
        return _real_listdir(path)

    os.listdir = guarded_listdir


def tuning_active() -> str | None:
    return _tuning
