"""Recompute functions for every published claim.

Each entry maps a claim key to a function taking the repository root and
returning the exact text the documents must show. Functions read only files
under evidence/, which scripts write; nothing here is typed by hand.
"""
from __future__ import annotations

import json
import os
from typing import Callable


def load_json(root: str, rel: str) -> dict:
    with open(os.path.join(root, "evidence", rel), encoding="utf-8") as f:
        return json.load(f)


def pct(x: float, digits: int = 1) -> str:
    return f"{100.0 * x:.{digits}f}%"


REGISTRY: dict[str, Callable[[str], str]] = {}


def claim(key: str):
    def wrap(fn: Callable[[str], str]) -> Callable[[str], str]:
        REGISTRY[key] = fn
        return fn
    return wrap
