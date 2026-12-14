"""The control-room HMI: type check, unit tests, and a production build."""
import os
import shutil
import subprocess

import pytest

HMI = os.path.join(os.path.dirname(__file__), "..", "..", "hmi")

pytestmark = pytest.mark.skipif(
    not os.path.isdir(os.path.join(HMI, "node_modules")) or shutil.which("npm") is None,
    reason="hmi dependencies not installed (cd hmi && npm ci)")


def run(*cmd):
    r = subprocess.run(cmd, cwd=HMI, capture_output=True, text=True, timeout=300)
    assert r.returncode == 0, r.stdout[-3000:] + r.stderr[-3000:]
    return r.stdout


def test_typecheck():
    run("npx", "tsc", "--noEmit")


def test_unit_tests():
    out = run("npm", "test", "--silent")
    assert "failed" not in out


def test_build_has_site_and_topologies(tmp_path):
    run("npx", "vite", "build", "--outDir", str(tmp_path), "--emptyOutDir")
    assert (tmp_path / "index.html").exists()
    assert (tmp_path / "site.json").exists()
    for name in ("ieee13", "ieee34", "ieee123"):
        assert (tmp_path / "feeders" / f"{name}.json").exists()
