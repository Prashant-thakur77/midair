"""Coverage map and the HMI's feeder drawings."""
import json
import os

import pytest

from host.eval import coverage
from host.hmi import topology

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


@pytest.mark.parametrize("name", ["ieee13", "ieee34", "ieee123"])
def test_drawing_matches_export_and_places_every_bus(name):
    committed = json.load(open(os.path.join(ROOT, "hmi", "public", "feeders", f"{name}.json")))
    assert json.loads(json.dumps(topology.export(name))) == committed
    for e in committed["edges"]:
        assert e["bus1"] in committed["buses"] and e["bus2"] in committed["buses"], e
    assert committed["relay_bus"] in committed["buses"]
    spans = {f"{e['name']}:{p}" for e in committed["edges"] if e["span"] for p in e["phases"]}
    assert set(committed["covered"]) == spans


def test_aggregate_counts_full_mode_breaks_only():
    topo = {"covered": {"s1:1": True, "s2:1": False}}
    rows = [
        {"mode": "full", "kind": "break", "span": "s1", "phase": 1, "outcome": "air"},
        {"mode": "full", "kind": "break", "span": "s1", "phase": 1, "outcome": "ground"},
        {"mode": "full", "kind": "break", "span": "s2", "phase": 1, "outcome": "missed"},
        {"mode": "baseline_51", "kind": "break", "span": "s1", "phase": 1, "outcome": "air"},
        {"mode": "full", "kind": "load_change", "span": "s1", "phase": 1, "outcome": "air"},
    ]
    r = coverage.aggregate(rows, topo)
    assert r["spans"]["s1:1"]["breaks"] == 2 and r["spans"]["s1:1"]["air_rate"] == 0.5
    assert r["covered"] == {"span_phases": 1, "tested_span_phases": 1, "breaks": 2, "air": 1, "air_rate": 0.5}
    assert r["blind_zone"]["breaks"] == 1 and r["blind_zone"]["air"] == 0
    assert r["covered_share_of_span_phases"] == 0.5


def test_committed_coverage_is_what_the_script_writes(tmp_path, monkeypatch):
    if not os.path.exists(os.path.join(ROOT, "evidence", "heldout", "rows.jsonl")):
        pytest.skip("held-out rows not built")
    monkeypatch.setattr(coverage, "OUT", str(tmp_path))
    assert coverage.main([]) == 0
    for f in ("coverage.json", "COVERAGE.md", "ieee34.svg", "ieee123.svg"):
        assert (tmp_path / f).read_text() == open(os.path.join(ROOT, "evidence", "coverage", f)).read(), f
