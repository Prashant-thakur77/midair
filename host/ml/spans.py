"""Span tables for the labeller: the feeder's own load map.

For every span and phase of a feeder, open that conductor in the network model
at nominal load and record how much of the phase's station current goes away.
The labeller compares its predicted lost fraction with this table to list the
likely spans for the crew ticket. The table comes from the network model only
(no scenario, no recorded event), so it is the same thing a utility would
take from its planning model.

  python -m host.ml.spans [ieee13 ieee34 ieee123]

Writes qnx/labeller/spans/<feeder>.txt: "span phase lost_frac" per line.
"""
from __future__ import annotations

import os
import sys

from host.sim.feeders import FEEDERS, Feeder

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "qnx", "labeller", "spans")


def table(name: str) -> list[tuple[str, int, float]]:
    f = Feeder(name)
    base = abs(f.solve().i_relay)
    rows = []
    for sp in f.spans:
        for ph in sp.phases:
            f.open_phase(sp.name, ph)
            try:
                after = abs(f.solve().i_relay[ph - 1])
                lost = (base[ph - 1] - after) / base[ph - 1] if base[ph - 1] > 1e-6 else 0.0
                rows.append((sp.name, ph, max(0.0, min(1.0, float(lost)))))
            except RuntimeError:
                pass            # no power-flow solution with this conductor open: leave the span out
            f.close_phase(sp.name, ph)
    return rows


def write(name: str) -> str:
    rows = table(name)
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, f"{name}.txt")
    with open(path, "w") as fh:
        fh.write(f"# {name}: span, phase (1=A 2=B 3=C), fraction of the phase's station current lost when\n")
        fh.write("# that conductor opens, nominal load. Written by host/ml/spans.py from the network model.\n")
        for nm, ph, lost in rows:
            fh.write(f"{nm} {ph} {lost:.4f}\n")
    return path


def load(path: str) -> list[tuple[str, int, float]]:
    rows = []
    with open(path) as fh:
        for line in fh:
            if line.startswith("#") or not line.strip():
                continue
            nm, ph, lost = line.split()
            rows.append((nm, int(ph), float(lost)))
    return rows


def main(argv: list[str]) -> int:
    for name in argv or list(FEEDERS):
        print(write(name))
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
