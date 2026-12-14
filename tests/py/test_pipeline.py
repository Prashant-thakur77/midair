"""svpub -> veth -> samplerd -> rings -> feederd, two feeders, every sample arrives."""
import os
import shutil
import subprocess

import pytest

from conftest import ROOT
from host.eval import lostrun


def ready():
    need = [os.path.join(ROOT, "build", "host", "svpub"), os.path.join(ROOT, "build", "qnx", "samplerd"),
            os.path.join(ROOT, "build", "qnx", "feederd")]
    if not all(os.path.exists(p) for p in need) or not shutil.which("unshare"):
        return False
    return subprocess.run(["unshare", "-rn", "true"], capture_output=True).returncode == 0


@pytest.mark.skipif(not ready(), reason="needs a host build and unshare -rn")
def test_two_feeders_no_lost_samples(tmp_path):
    r = lostrun.run(2, 3.0, str(tmp_path))
    assert r["total_sent"] == 2 * 12000
    assert r["total_lost"] == 0
    for row in r["per_feeder"]:
        assert row["received"] == row["sent"]
        assert row["smpcnt_gaps"] == 0
        assert row["feederd_samples"] == row["received"]
