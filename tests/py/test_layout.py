"""Repository layout checks that guard the project rules."""
import os
import subprocess

from conftest import ROOT


def test_licence_is_apache():
    with open(os.path.join(ROOT, "LICENSE")) as f:
        text = f.read()
    assert "Apache License" in text and "Version 2.0" in text


def test_local_notes_are_not_tracked():
    tracked = subprocess.run(["git", "ls-files"], cwd=ROOT, capture_output=True, text=True).stdout.split()
    for name in ("CLAUDE.md", "PLAN.md", "INSPIRATION.md"):
        assert name not in tracked


def test_every_third_party_dir_has_a_licence():
    tp = os.path.join(ROOT, "third_party")
    for entry in os.listdir(tp):
        path = os.path.join(tp, entry)
        if os.path.isdir(path):
            files = [f.lower() for f in os.listdir(path)]
            assert any(f.startswith("licen") or f.startswith("copying") for f in files), entry
