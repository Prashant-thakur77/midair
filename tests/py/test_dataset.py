"""Dataset split, hashes and the held-out guard."""
import json
import os
import subprocess
import sys

from conftest import ROOT
from host.sim import dataset


def test_hashes_match():
    assert dataset.verify()


def test_splits_use_different_feeders():
    dev = {sc["feeder"] for sc in dataset.load_split("dev")}
    held = {sc["feeder"] for sc in dataset.load_split("heldout")}
    assert dev == {"ieee13"}
    assert held == {"ieee34", "ieee123"}


def test_every_span_phase_has_a_break():
    from host.sim.render import feeder
    for split, names in (("dev", ["ieee13"]), ("heldout", ["ieee34", "ieee123"])):
        scs = dataset.load_split(split)
        for nm in names:
            f = feeder(nm)
            have = {(e["span"], e["phase"]) for sc in scs if sc["feeder"] == nm
                    for e in sc["events"] if e["kind"] == "break"}
            want = {(s.name, p) for s in f.spans for p in s.phases}
            assert have == want


def _run(code):
    return subprocess.run([sys.executable, "-c", code], cwd=ROOT, capture_output=True, text=True)


def test_guard_blocks_heldout_reads_after_enter_tuning():
    any_file = sorted(os.listdir(dataset.split_dir("heldout")))[0]
    code = f"""
from host.sim import guard, dataset
guard.enter_tuning('test')
try:
    open('data/heldout/scenarios/{any_file}').read()
    print('READ')
except guard.HeldoutAccess:
    print('BLOCKED')
try:
    dataset.load_split('heldout')
    print('READ')
except guard.HeldoutAccess:
    print('BLOCKED')
dataset.load_split('dev')
print('DEV OK')
"""
    r = _run(code)
    assert r.stdout.split() == ["BLOCKED", "BLOCKED", "DEV", "OK"], r.stdout + r.stderr


def test_guard_inactive_by_default():
    r = _run("from host.sim import dataset; print(len(dataset.load_split('heldout')))")
    assert int(r.stdout) > 1000
