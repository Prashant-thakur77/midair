"""IEEE test feeders through OpenDSS: topology, spans, far-end placement and
steady-state phasors at the relay and at each far-end node.

The relay sits at the head of the feeder (first line after the substation
regulators). A "span" is any line downstream of the relay. Breaking phase p of
span k is modelled by opening that conductor at the span's far terminal.
"""
from __future__ import annotations

import math
import os
from dataclasses import dataclass, field

import numpy as np
import opendssdirect as dss

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
FEEDER_DIR = os.path.join(ROOT, "third_party", "opendss-ieee-feeders")

FEEDERS = {
    "ieee13": {"file": "13Bus/IEEE13Nodeckt.dss", "relay_line": "650632"},
    "ieee34": {"file": "34Bus/ieee34Mod1.dss", "relay_line": "l1"},
    "ieee123": {"file": "123Bus/IEEE123Master.dss", "relay_line": "sw1"},
}

MAX_FAREND = 4
FT_PER_UNIT = {0: 1.0, 1: 1609.344, 2: 304.8, 3: 1000.0, 4: 1.0, 5: 0.3048, 6: 0.0254, 7: 0.01}


def _bus(name: str) -> str:
    return name.split(".")[0].lower()


def _nodes(name: str, nphases: int) -> list[int]:
    parts = name.split(".")[1:]
    nodes = [int(p) for p in parts if p and int(p) in (1, 2, 3)]
    return nodes if nodes else [1, 2, 3][:nphases]


@dataclass
class Span:
    name: str
    bus1: str
    bus2: str
    phases: list[int]          # 1=A 2=B 3=C, in conductor order
    length_m: float


@dataclass
class FarEnd:
    bus: str
    phases: list[int]
    v_ln_nom: float = 0.0      # phase-to-neutral base voltage at this bus


@dataclass
class Stage:
    """Steady-state phasors for one circuit state (complex, RMS, A and V)."""
    i_relay: np.ndarray        # (3,) phase currents into the relay line
    v_relay: np.ndarray        # (3,) phase-to-neutral voltages at the relay bus
    v_far: np.ndarray          # (n_nodes, 3) far-end phase voltages (0 where a phase does not exist)
    v_bus: dict = field(default_factory=dict)   # extra buses requested: name -> (3,) voltages


class Feeder:
    def __init__(self, name: str):
        if name not in FEEDERS:
            raise ValueError(f"unknown feeder {name}")
        self.name = name
        self.cfg = FEEDERS[name]
        self._compile()
        self._topology()
        self.farends = self._place_farends()
        for fe in self.farends:
            dss.Circuit.SetActiveBus(fe.bus)
            fe.v_ln_nom = dss.Bus.kVBase() * 1000.0
        self.base_kw = self.total_load_kw()

    # ---------------- OpenDSS session ----------------
    def _compile(self):
        dss.Basic.ClearAll()
        cwd = os.getcwd()
        try:
            dss.Text.Command(f'compile "{os.path.join(FEEDER_DIR, self.cfg["file"])}"')
        finally:
            os.chdir(cwd)   # OpenDSS changes directory on compile; relative paths of callers must keep working
        dss.Text.Command("Set Maxcontroliter=100")
        dss.Solution.Solve()
        if not dss.Solution.Converged():
            raise RuntimeError(f"{self.name}: base case did not converge")
        # Freeze regulator taps and capacitor controls: they act over tens of
        # seconds, far slower than anything the relay decides on.
        dss.Text.Command("Set Controlmode=OFF")
        self.relay_line = "line." + self.cfg["relay_line"].lower()
        dss.Circuit.SetActiveElement(self.relay_line)
        self.relay_bus = _bus(dss.CktElement.BusNames()[0])
        dss.Circuit.SetActiveBus(self.relay_bus)
        self.v_ln_nom = dss.Bus.kVBase() * 1000.0

    def reset(self):
        """Recompile and freeze controls: the base circuit again."""
        self._compile()

    # ---------------- topology ----------------
    def _topology(self):
        edges = []  # (bus1, bus2, element)
        for nm in dss.Lines.AllNames():
            dss.Lines.Name(nm)
            dss.Circuit.SetActiveElement("line." + nm)
            if not dss.CktElement.Enabled():
                continue
            if dss.CktElement.IsOpen(1, 0) or dss.CktElement.IsOpen(2, 0):
                continue
            edges.append((_bus(dss.Lines.Bus1()), _bus(dss.Lines.Bus2()), "line." + nm))
        for nm in dss.Transformers.AllNames():
            dss.Transformers.Name(nm)
            dss.Circuit.SetActiveElement("transformer." + nm)
            b = [_bus(x) for x in dss.CktElement.BusNames()]
            for other in b[1:]:
                edges.append((b[0], other, "transformer." + nm))
        adj: dict[str, list[tuple[str, str]]] = {}
        for a, b, e in edges:
            adj.setdefault(a, []).append((b, e))
            adj.setdefault(b, []).append((a, e))
        dss.Vsources.First()
        dss.Circuit.SetActiveElement("vsource." + dss.Vsources.Name())
        src = _bus(dss.CktElement.BusNames()[0])
        parent: dict[str, tuple[str | None, str | None]] = {src: (None, None)}
        order = [src]
        q = [src]
        while q:
            u = q.pop(0)
            for v, e in adj.get(u, []):
                if v not in parent:
                    parent[v] = (u, e)
                    order.append(v)
                    q.append(v)
        self.parent = parent
        self.children: dict[str, list[str]] = {}
        for b, (p, _) in parent.items():
            if p is not None:
                self.children.setdefault(p, []).append(b)
        # Protected zone: everything below the relay line's bus2.
        dss.Circuit.SetActiveElement(self.relay_line)
        head = _bus(dss.CktElement.BusNames()[1])
        self.head_bus = head
        zone = set()
        st = [head]
        while st:
            u = st.pop()
            zone.add(u)
            st.extend(self.children.get(u, []))
        self.zone = zone
        # Spans: lines inside the zone (plus the relay's own line), not switches.
        spans = []
        for nm in dss.Lines.AllNames():
            dss.Lines.Name(nm)
            b1, b2 = _bus(dss.Lines.Bus1()), _bus(dss.Lines.Bus2())
            elem = "line." + nm
            if elem != self.relay_line and not (b1 in zone and b2 in zone):
                continue
            if dss.Lines.IsSwitch():
                continue
            length_m = dss.Lines.Length() * FT_PER_UNIT.get(int(dss.Lines.Units()), 1.0)
            if length_m < 1.0:
                continue
            dss.Circuit.SetActiveElement(elem)
            if not dss.CktElement.Enabled() or dss.CktElement.IsOpen(1, 0) or dss.CktElement.IsOpen(2, 0):
                continue
            # orient bus1 -> bus2 away from the source
            if parent.get(b1, (None,))[0] == b2:
                b1, b2 = b2, b1
            spans.append(Span(nm, b1, b2, _nodes(dss.Lines.Bus1(), dss.Lines.Phases()), length_m))
        self.spans = spans
        # loads with their bus and phases
        loads = []
        dss.Loads.First()
        while True:
            nm = dss.Loads.Name()
            dss.Circuit.SetActiveElement("load." + nm)
            bn = dss.CktElement.BusNames()[0]
            loads.append({"name": nm, "bus": _bus(bn), "phases": _nodes(bn, dss.CktElement.NumPhases()),
                          "kw": dss.Loads.kW(), "kvar": dss.Loads.kvar(), "kv": dss.Loads.kV(),
                          "conn_delta": dss.Loads.IsDelta()})
            if not dss.Loads.Next():
                break
        self.loads = loads

    def bus_phases(self, bus: str) -> list[int]:
        dss.Circuit.SetActiveBus(bus)
        return [n for n in dss.Bus.Nodes() if n in (1, 2, 3)]

    def downstream(self, bus: str) -> set[str]:
        out = set()
        st = [bus]
        while st:
            u = st.pop()
            out.add(u)
            st.extend(self.children.get(u, []))
        return out

    def path_to_source(self, bus: str) -> list[str]:
        out = []
        while bus is not None:
            out.append(bus)
            bus = self.parent.get(bus, (None, None))[0]
        return out

    def total_load_kw(self) -> float:
        return sum(ld["kw"] for ld in self.loads)

    # ---------------- far-end placement ----------------
    def covered(self, span: Span, phase: int, farends: list[FarEnd] | None = None) -> bool:
        farends = self.farends if farends is None else farends
        below = self.downstream(span.bus2)
        return any(fe.bus in below and phase in fe.phases for fe in farends)

    def _place_farends(self) -> list[FarEnd]:
        """Greedy, deterministic placement used for every feeder (never tuned):
        up to MAX_FAREND nodes at leaf buses, each time choosing the bus that adds
        the most length-weighted (span, phase) coverage."""
        leaves = [b for b in self.zone if not self.children.get(b)]
        cands = []
        for b in sorted(leaves):
            ph = self.bus_phases(b)
            if ph:
                cands.append(FarEnd(b, ph))
        chosen: list[FarEnd] = []
        sp_ph = [(s, p) for s in self.spans for p in s.phases]
        for _ in range(MAX_FAREND):
            best, best_gain = None, 0.0
            for c in cands:
                if any(c.bus == x.bus for x in chosen):
                    continue
                gain = 0.0
                for s, p in sp_ph:
                    if not self.covered(s, p, chosen) and self.covered(s, p, chosen + [c]):
                        gain += s.length_m
                if gain > best_gain + 1e-9:
                    best, best_gain = c, gain
            if best is None:
                break
            chosen.append(best)
        return chosen

    # ---------------- circuit edits ----------------
    def cmd(self, c: str):
        dss.Text.Command(c)

    def open_phase(self, span_name: str, phase: int):
        dss.Circuit.SetActiveElement("line." + span_name)
        nodes = _nodes(dss.CktElement.BusNames()[0], dss.CktElement.NumPhases())
        cond = nodes.index(phase) + 1
        dss.CktElement.Open(2, cond)

    def close_phase(self, span_name: str, phase: int):
        dss.Circuit.SetActiveElement("line." + span_name)
        nodes = _nodes(dss.CktElement.BusNames()[0], dss.CktElement.NumPhases())
        cond = nodes.index(phase) + 1
        dss.CktElement.Close(2, cond)

    def solve(self, extra_buses: tuple[str, ...] = ()) -> Stage:
        dss.Solution.Solve()
        if not dss.Solution.Converged():
            raise RuntimeError(f"{self.name}: solve did not converge")
        dss.Circuit.SetActiveElement(self.relay_line)
        c = np.nan_to_num(np.array(dss.CktElement.Currents()), nan=0.0)
        nodes = _nodes(dss.CktElement.BusNames()[0], dss.CktElement.NumPhases())
        i_relay = np.zeros(3, complex)
        for k, n in enumerate(nodes):
            i_relay[n - 1] = complex(c[2 * k], c[2 * k + 1])
        v_relay = self._bus_v(self.relay_bus)
        v_far = np.array([self._bus_v(fe.bus) for fe in self.farends]).reshape(len(self.farends), 3)
        v_bus = {b: self._bus_v(b) for b in extra_buses}
        return Stage(i_relay, v_relay, v_far, v_bus)

    def _bus_v(self, bus: str) -> np.ndarray:
        dss.Circuit.SetActiveBus(bus)
        v = np.nan_to_num(np.array(dss.Bus.Voltages()), nan=0.0)  # an isolated node solves to NaN: it is dead
        out = np.zeros(3, complex)
        for k, n in enumerate(dss.Bus.Nodes()):
            if n in (1, 2, 3):
                out[n - 1] = complex(v[2 * k], v[2 * k + 1])
        return out

    def summary(self) -> dict:
        return {
            "name": self.name,
            "relay_line": self.relay_line,
            "relay_bus": self.relay_bus,
            "v_ln_nom": round(self.v_ln_nom, 3),
            "spans": len(self.spans),
            "span_phases": sum(len(s.phases) for s in self.spans),
            "loads": len(self.loads),
            "load_kw": round(self.base_kw, 1),
            "farends": [{"bus": f.bus, "phases": f.phases, "v_ln_nom": round(f.v_ln_nom, 3)} for f in self.farends],
            "covered_span_phases": sum(1 for s in self.spans for p in s.phases if self.covered(s, p)),
        }


def free_fall_s(h_m: float, g: float = 9.81) -> float:
    return math.sqrt(2.0 * h_m / g)
