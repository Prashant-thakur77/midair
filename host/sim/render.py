"""Render scenarios to an .mdw wave file for svpub (one scenario per feeder slot).

Usage: python -m host.sim.render out.mdw scenario1.json [scenario2.json ...]
Feeder slot k (1-based) publishes the k-th scenario as APPID 0x4000+k.

File layout (little-endian):
  "MDW1" u32 version=1 u32 n_feeders u32 n_samples u32 fs
  per feeder: u8 n_nodes, u8 node_phases[4], u8 probe_missing[4], u8 break_phase (1..3, 0 none), u8 pad[2], f64 t_break (-1 if none)
  samples: n_samples x n_feeders x 8 int32
  u32 n_vpres, then per message: u64 t_ns, u8 feeder(1-based), u8 node, u8 present, u8 pad, i32 rms_mv[3]
"""
from __future__ import annotations

import struct
import sys

import numpy as np

from . import scenario as scn
from . import solve, synth
from .feeders import Feeder

_feeders: dict[str, Feeder] = {}


def feeder(name: str) -> Feeder:
    if name not in _feeders:
        _feeders[name] = Feeder(name)
    return _feeders[name]


def run(sc: dict) -> tuple[dict, dict]:
    f = feeder(sc["feeder"])
    sc = scn.validate(sc, f)
    solved = solve.solve_scenario(sc, f)
    return sc, synth.synthesize(sc, solved)


def write_mdw(path: str, results: list[dict]):
    n = min(r["samples"].shape[0] for r in results)
    with open(path, "wb") as fo:
        fo.write(b"MDW1")
        fo.write(struct.pack("<IIII", 1, len(results), n, synth.FS))
        for r in results:
            ph = list(r["farend_phases"])[:4] + [0] * (4 - min(4, len(r["farend_phases"])))
            pm = list(r["truth"].get("probe_missing", []))[:4]
            pm = pm + [0] * (4 - len(pm))
            bp = int(r["truth"].get("phase", 0)) if r["truth"].get("kind") == "break" else 0
            fo.write(struct.pack("<B4B4BB2xd", len(r["farend_phases"]), *ph, *pm, bp, r["truth"].get("t_break", -1.0)))
        stack = np.stack([r["samples"][:n] for r in results], axis=1).astype("<i4")
        fo.write(stack.tobytes())
        msgs = []
        for k, r in enumerate(results):
            for (ts, node, present, rms) in r["vpres"]:
                if ts * synth.FS < n:
                    msgs.append((int(round(ts * 1e9)), k + 1, node, present, rms))
        msgs.sort()
        fo.write(struct.pack("<I", len(msgs)))
        for ts, fd, node, present, rms in msgs:
            fo.write(struct.pack("<QBBBxiii", ts, fd, node, present, *rms))


def main(argv: list[str]) -> int:
    if len(argv) < 3:
        print(__doc__)
        return 2
    results = []
    for p in argv[2:]:
        _, out = run(scn.load(p))
        results.append(out)
    write_mdw(argv[1], results)
    print(f"wrote {argv[1]}: {len(results)} feeder(s)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
