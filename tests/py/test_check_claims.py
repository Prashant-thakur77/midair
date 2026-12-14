"""check_claims must accept matching claims and reject mismatches and unknown keys."""
import json
import os
import subprocess
import sys

from conftest import ROOT

TOOLS = os.path.join(ROOT, "tools")
sys.path.insert(0, TOOLS)
import check_claims  # noqa: E402
import claims_registry  # noqa: E402


def test_claim_markers_parse(tmp_path):
    doc = tmp_path / "doc.md"
    doc.write_text("a <!--claim:x.y-->12.5%<!--/claim--> b\n<!--claim:z-->3<!--/claim-->")
    found = check_claims.find_claims(str(doc))
    assert [(k, v) for k, v, _ in found] == [("x.y", "12.5%"), ("z", "3")]


def test_match_mismatch_unknown(tmp_path, monkeypatch):
    ev = tmp_path / "evidence"
    ev.mkdir()
    (ev / "t.json").write_text(json.dumps({"rate": 0.125}))
    monkeypatch.setattr(check_claims, "ROOT", str(tmp_path))
    monkeypatch.setitem(claims_registry.REGISTRY, "test.rate",
                        lambda root: claims_registry.pct(claims_registry.load_json(root, "t.json")["rate"]))
    good = tmp_path / "good.md"
    good.write_text("<!--claim:test.rate-->12.5%<!--/claim-->")
    bad = tmp_path / "bad.md"
    bad.write_text("<!--claim:test.rate-->13%<!--/claim-->")
    unknown = tmp_path / "unknown.md"
    unknown.write_text("<!--claim:nope-->1<!--/claim-->")
    assert check_claims.main(["x", str(good)]) == 0
    assert check_claims.main(["x", str(bad)]) == 1
    assert check_claims.main(["x", str(unknown)]) == 1


def test_repository_claims_are_green():
    r = subprocess.run([sys.executable, os.path.join(TOOLS, "check_claims.py")], cwd=ROOT,
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stdout + r.stderr
