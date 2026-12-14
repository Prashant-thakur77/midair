"""Converter for the recorded vegetation faults, checked on a file with the documented layout."""
import math

import h5py
import numpy as np
import pytest

from host.sim import render, scenario as scn, vegetation


@pytest.fixture
def h5(tmp_path, monkeypatch):
    p = tmp_path / "veg.h5"
    t = np.arange(200_000) / 100_000.0           # 2 s at 100 kSa/s
    i = 2.0 * np.sin(2 * np.pi * 50 * t) + 0.3   # 2 A peak arc current plus recorder offset
    i[:2000] = 0.3
    with h5py.File(p, "w") as h:
        g = h.create_group("test").create_group("014")
        g.create_dataset("current_lf", data=i)
        g.attrs["report_validity"] = 1
        bad = h["test"].create_group("015")
        bad.create_dataset("current_lf", data=i)
        bad.attrs["report_validity"] = 0
    monkeypatch.setenv("MIDAIR_VEG_H5", str(p))
    return str(p)


def test_list_and_scale(h5):
    assert vegetation.list_tests(h5) == ["014"]
    o = vegetation.overlay(h5, "014", vegetation.V_LN_TEST / 2, 12000)
    assert o.shape == (12000,)
    peak = np.max(np.abs(o[4000:8000]))
    assert abs(peak - 1.0) < 0.05                  # half the voltage -> half the current


def test_recorded_surface_heldout_only(h5):
    f = render.feeder("ieee13")
    ev = {"t": 0.5, "kind": "break", "span": "632670", "phase": 2, "surface": "recorded:014"}
    with pytest.raises(scn.ScenarioError):
        scn.validate({"id": "dev-x", "feeder": "ieee13", "seed": 1, "duration_s": 3.0, "events": [ev]}, f)
    sc = scn.validate({"id": "heldout-x", "feeder": "ieee13", "seed": 1, "duration_s": 3.0, "events": [ev]}, f)
    _, out = render.run(sc)
    land = int(math.ceil(out["truth"]["t_land"] * 4000))
    assert np.max(np.abs(out["samples"][land + 400:, 3])) > 100   # mA of recorded arc current in the truth slot
