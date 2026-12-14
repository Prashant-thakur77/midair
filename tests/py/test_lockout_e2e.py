"""lockoutd with real processes: boot lock, crew close, refusals, a fault trip
through GOOSE to the breaker IED, BLIND, crash/restart, corrupt lock file,
fire season. Every check must pass."""
import os
import shutil
import subprocess

import pytest

from conftest import ROOT
from host.eval import lockrun


def ready():
    need = [os.path.join(ROOT, "build", "host", "svpub")] + [
        os.path.join(ROOT, "build", "qnx", b) for b in ("samplerd", "feederd", "lockoutd", "bkrctl")]
    if not all(os.path.exists(p) for p in need) or not shutil.which("unshare"):
        return False
    return subprocess.run(["unshare", "-rn", "true"], capture_output=True).returncode == 0


@pytest.mark.skipif(not ready(), reason="needs a host build and unshare -rn")
def test_lockout_end_to_end(tmp_path):
    r = lockrun.run(str(tmp_path))
    failed = [c for c in r["checks"] if not c["pass"]]
    assert not failed, failed
    assert r["total"] >= 25
