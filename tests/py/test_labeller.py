"""Labeller: C inference against an independent reference, the vectors file,
the span tables, the held-out guard on training, and no path to the breaker."""
import json
import os
import shutil
import struct
import subprocess
import sys

import numpy as np
import pytest

from conftest import ROOT
from host.ml import data, mlabel, spans

LABELLER = os.path.join(ROOT, "build", "qnx", "labeller")
VECTORS = os.path.join(ROOT, "evidence", "labeller", "vectors.bin")
EVID = os.path.join(ROOT, "evidence", "labeller")

pytestmark = pytest.mark.skipif(not os.path.exists(mlabel._lib_path()), reason="needs the host build")


def test_c_inference_matches_reference_bit_for_bit():
    W = mlabel.header_weights()
    rng = np.random.default_rng(11)
    for _ in range(300):
        x = (W["mean"] + W["std"] * rng.standard_normal(40).astype(np.float32) * np.float32(2)).astype(np.float32)
        o = mlabel.infer(x)
        z, r = mlabel.reference(x, W)
        assert o["logits"].tobytes() == z.tobytes()
        assert o["lost_raw"].tobytes() == r.tobytes()
        assert o["cls"] == int(np.argmax(z))
        assert abs(float(o["prob"].sum()) - 1.0) < 1e-5
        assert 0.0 <= o["lost_frac"] <= 1.0


def test_header_is_the_trained_model():
    W = mlabel.header_weights()
    with open(os.path.join(ROOT, "host", "ml", "model.json")) as fh:
        M = json.load(fh)
    assert M["classes"] == data.CLASSES == mlabel.classes()
    for k in ("mean", "std", "w1", "b1", "w2", "b2", "w3", "b3", "wr", "br"):
        assert np.array_equal(np.asarray(M[k], dtype=np.float32), W[k]), k


def test_evidence_is_for_this_model():
    mid = mlabel.model_id()
    eq = json.load(open(os.path.join(EVID, "equivalence.json")))
    held = json.load(open(os.path.join(EVID, "heldout.json")))
    assert eq["model"] == mid and held["model"] == mid
    assert eq["host_c_vs_numpy_reference"] == {"logits_bit_identical": eq["vectors"],
                                               "lost_bit_identical": eq["vectors"]}
    with open(VECTORS, "rb") as fh:
        hdr = fh.read(24)
    assert hdr[:4] == b"MLBV" and struct.unpack("<5I", hdr[4:]) == (1, eq["vectors"], 40, 7, int(mid, 16))
    assert eq["vectors"] >= 1000


@pytest.mark.skipif(not os.path.exists(LABELLER), reason="needs the labeller binary")
def test_labeller_process_rechecks_vectors(tmp_path):
    r = subprocess.run([LABELLER, "--vectors", VECTORS], capture_output=True, text=True)
    out = json.loads(r.stdout)
    assert r.returncode == 0 and out["pass"] and out["logits_bit_identical"] == out["vectors"]
    # one flipped bit in one stored logit is caught
    bad = tmp_path / "bad.bin"
    raw = bytearray(open(VECTORS, "rb").read())
    raw[24 + 40 * 4 + 2] ^= 0x01
    bad.write_bytes(bytes(raw))
    r = subprocess.run([LABELLER, "--vectors", str(bad)], capture_output=True, text=True)
    out = json.loads(r.stdout)
    assert r.returncode == 1 and not out["pass"] and out["logits_bit_identical"] == out["vectors"] - 1
    # a file for another model is refused, not compared
    raw = bytearray(open(VECTORS, "rb").read())
    raw[20] ^= 0xFF
    bad.write_bytes(bytes(raw))
    r = subprocess.run([LABELLER, "--vectors", str(bad)], capture_output=True, text=True)
    assert r.returncode == 2 and "made for model" in r.stdout


@pytest.mark.parametrize("name", ["ieee13", "ieee34", "ieee123"])
def test_span_tables(name):
    from host.sim.render import feeder
    rows = spans.load(os.path.join(ROOT, "qnx", "labeller", "spans", f"{name}.txt"))
    f = feeder(name)
    known = {(s.name, p) for s in f.spans for p in s.phases}
    assert rows and all((nm, ph) in known for nm, ph, _ in rows)
    assert all(0.0 <= lost <= 1.0 for _, _, lost in rows)
    assert len(rows) <= 512 and all(len(nm) < 24 for nm, _, _ in rows)     # LB_MAX_SPANS, name size in C
    for ph in (1, 2, 3):        # near the head, opening a phase removes almost all of its current
        assert max(lost for _, p, lost in rows if p == ph) > 0.95


def test_class_of_each_kind():
    ev = lambda k, t: {"kind": k, "t": t}
    assert data.label({"events": [ev("load_step", 1), ev("break", 2)]}) == 0
    assert data.label({"events": [ev("fuse_blow", 2), ev("motor_start", 1)]}) == data.CLASSES.index("motor_start")
    for kind, cls in [("load_step", "load_change"), ("fuse_blow", "fuse"), ("cap_switch", "capacitor"),
                      ("der_trip", "der_trip"), ("cold_load", "other"), ("fault_main", "other")]:
        assert data.CLASSES[data.label({"events": [ev(kind, 1)]})] == cls


@pytest.mark.skipif(not os.path.exists(LABELLER) or not shutil.which("nm"), reason="needs the labeller and nm")
def test_labeller_has_no_breaker_or_ipc_client():
    syms = subprocess.run(["nm", LABELLER], capture_output=True, text=True, check=True).stdout
    for name in ("bkr_open", "bkr_cmd", "bkr_close", "ipc_connect", "ipc_pulse", "ipc_server_open"):
        assert f" {name}\n" not in syms, name


HOOK = r"""
import sys, os
def hook(ev, args):
    if ev in ("open", "os.listdir", "os.scandir") and args and isinstance(args[0], (str, bytes, os.PathLike)):
        p = os.fsdecode(args[0])
        if "data/heldout" in os.path.abspath(p):
            os.write(2, ("HELDOUT-OPEN " + p + "\n").encode())
sys.addaudithook(hook)
sys.argv = ["host.ml.train", "--extra-nonbreak", "20", "--extra-break-reps", "1", "--epochs", "20",
            "--out-dir", OUT]
import runpy
runpy.run_module("host.ml.train", run_name="__main__")
"""


def test_training_never_reads_heldout(tmp_path):
    env = dict(os.environ, PYTHONPATH=ROOT)
    code = HOOK.replace("OUT]", repr(str(tmp_path)) + "]")
    before = open(os.path.join(ROOT, "qnx", "labeller", "labeller_weights.h")).read()
    r = subprocess.run([sys.executable, "-c", code], cwd=ROOT, env=env, capture_output=True, text=True, timeout=900)
    assert r.returncode == 0, r.stderr[-2000:]
    assert "HELDOUT-OPEN" not in r.stderr
    assert (tmp_path / "labeller_weights.h").exists() and (tmp_path / "train.json").exists()
    assert open(os.path.join(ROOT, "qnx", "labeller", "labeller_weights.h")).read() == before
    st = json.load(open(tmp_path / "train.json"))
    assert "held-out guard installed" in st["split"]
