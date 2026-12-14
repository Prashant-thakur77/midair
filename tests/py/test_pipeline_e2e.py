"""A falling wire through every process: edged sees the far end, feederd trips
with the replay tool's cause, the breaker opens, the feeder locks, and the line
check (a real probe through svpub) passes before the break and fails after it,
naming the broken phase and the first node beyond the break."""
import os
import shutil
import subprocess

import pytest

from conftest import ROOT
from host.eval import pipeline


def ready():
    need = [os.path.join(ROOT, "build", "host", "svpub")] + [
        os.path.join(ROOT, "build", "qnx", b)
        for b in ("samplerd", "edged", "feederd", "lockoutd", "linecheck", "bkrctl", "mdstat", "labeller", "crewd")]
    if not all(os.path.exists(p) for p in need) or not shutil.which("unshare"):
        return False
    return subprocess.run(["unshare", "-rn", "true"], capture_output=True).returncode == 0


@pytest.mark.skipif(not ready(), reason="needs a host build and unshare -rn")
def test_break_through_the_pipeline(tmp_path):
    r = pipeline.run(2, str(tmp_path))
    failed = [c for c in r["cases"] for c in c["checks"] if not c["pass"]]
    assert not failed, failed
    assert r["total"] == 18
    for c in r["cases"]:
        assert c["pipeline"]["cause"] == c["replay"]["cause"]
        assert all(n["lost"] == 0 for n in c["edged"]["nodes"])
        assert c["label"]["label"] is not None
