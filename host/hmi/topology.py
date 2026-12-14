"""Feeder drawings for the HMI: buses with coordinates, every line and
transformer, which lines are protected spans, where the relay and the far-end
nodes are. From the OpenDSS models and the coordinate files that ship with
them; a bus without coordinates is placed between its neighbours.

  python -m host.hmi.topology           writes hmi/public/feeders/<feeder>.json
"""
from __future__ import annotations

import csv
import json
import os
import re

import opendssdirect as dss

from host.sim.feeders import FEEDER_DIR, FEEDERS, Feeder

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "hmi", "public", "feeders")
COORDS = {"ieee13": "13Bus/IEEE13Node_BusXY.csv", "ieee34": "34Bus/IEEE34_BusXY.csv",
          "ieee123": "123Bus/BusCoords.dat"}


def _bus(name: str) -> str:
    return name.split(".")[0].lower()


def read_coords(name: str) -> dict[str, tuple[float, float]]:
    path = os.path.join(FEEDER_DIR, COORDS[name])
    out = {}
    with open(path) as fh:
        for row in fh:
            parts = [p for p in re.split(r"[,\s]+", row.strip()) if p]
            if len(parts) < 3:
                continue
            try:
                out[parts[0].lower()] = (float(parts[1]), float(parts[2]))
            except ValueError:
                continue
    return out


def export(name: str) -> dict:
    f = Feeder(name)
    span_names = {s.name for s in f.spans}
    edges = []
    for ln in dss.Lines.AllNames():
        dss.Lines.Name(ln)
        b1, b2 = _bus(dss.Lines.Bus1()), _bus(dss.Lines.Bus2())
        nodes = [int(x) for x in dss.Lines.Bus1().split(".")[1:] if x.isdigit() and int(x) in (1, 2, 3)] or [1, 2, 3]
        dss.Circuit.SetActiveElement("line." + ln)
        is_switch = bool(dss.Lines.IsSwitch()) if hasattr(dss.Lines, "IsSwitch") else ln.startswith("sw")
        edges.append({"name": ln, "bus1": b1, "bus2": b2, "phases": nodes,
                      "kind": "switch" if is_switch else "line", "span": ln in span_names})
    for tr in dss.Transformers.AllNames():
        dss.Circuit.SetActiveElement("transformer." + tr)
        bs = [_bus(b) for b in dss.CktElement.BusNames()]
        if len(bs) >= 2 and bs[0] != bs[1]:
            edges.append({"name": tr, "bus1": bs[0], "bus2": bs[1], "phases": [1, 2, 3],
                          "kind": "regulator" if tr.startswith("reg") else "transformer", "span": False})
    buses = [b.lower() for b in dss.Circuit.AllBusNames()]
    xy = read_coords(name)
    pos = {b: xy[b] for b in buses if b in xy}
    # place buses without coordinates (regulator taps, switch ends) among their placed neighbours
    for _ in range(10):
        missing = [b for b in buses if b not in pos]
        if not missing:
            break
        for b in missing:
            nb = [pos[e["bus2"] if e["bus1"] == b else e["bus1"]] for e in edges
                  if b in (e["bus1"], e["bus2"]) and (e["bus2"] if e["bus1"] == b else e["bus1"]) in pos]
            if nb:
                x = sum(p[0] for p in nb) / len(nb)
                y = sum(p[1] for p in nb) / len(nb)
                k = sum(1 for p in pos.values() if abs(p[0] - x) < 1e-9 and abs(p[1] - y) < 1e-9)
                pos[b] = (x + 12.0 * k, y + 12.0 * k)    # nudge off a bus already there
    loads = {}
    for ld in dss.Loads.AllNames():
        dss.Loads.Name(ld)
        dss.Circuit.SetActiveElement("load." + ld)
        b = _bus(dss.CktElement.BusNames()[0])
        loads[b] = round(loads.get(b, 0.0) + dss.Loads.kW(), 1)
    xs = [p[0] for p in pos.values()]
    ys = [p[1] for p in pos.values()]
    relay_bus2 = None
    for e in edges:
        if "line." + e["name"] == f.relay_line:
            relay_bus2 = e["bus2"]
    return {"name": name, "relay_line": f.relay_line.split(".", 1)[1], "relay_bus": f.relay_bus,
            "relay_bus2": relay_bus2,
            "bounds": [min(xs), min(ys), max(xs), max(ys)],
            "buses": {b: [round(p[0], 2), round(p[1], 2)] for b, p in sorted(pos.items())},
            "edges": edges, "farends": [{"bus": fe.bus, "phases": fe.phases} for fe in f.farends],
            "loads_kw": loads,
            "covered": {f"{s.name}:{p}": f.covered(s, p) for s in f.spans for p in s.phases}}


def main() -> int:
    os.makedirs(OUT, exist_ok=True)
    for name in FEEDERS:
        t = export(name)
        unplaced = [b for e in t["edges"] for b in (e["bus1"], e["bus2"]) if b not in t["buses"]]
        path = os.path.join(OUT, f"{name}.json")
        with open(path, "w") as fh:
            json.dump(t, fh, separators=(",", ":"))
            fh.write("\n")
        print(path, len(t["buses"]), "buses", len(t["edges"]), "edges", "unplaced", sorted(set(unplaced)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
