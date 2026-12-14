"""Stage the control-room HMI for a unit: the built app (hmi/dist) as www/
and the evidence files it links to as evidence/.

    python3 -m host.hmi.stage --out build-image/stage

The HMI must be built first (cd hmi && npm ci && npm run build)."""
import argparse
import json
import os
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def evidence_files() -> list:
    with open(os.path.join(ROOT, "hmi", "src", "evidence-files.json")) as f:
        spec = json.load(f)
    return [e["path"] for e in spec["files"]] + list(spec.get("also", []))


def stage(out: str) -> dict:
    dist = os.path.join(ROOT, "hmi", "dist")
    if not os.path.isfile(os.path.join(dist, "index.html")):
        raise SystemExit("stage: hmi/dist is missing; build it with: cd hmi && npm ci && npm run build")
    www = os.path.join(out, "www")
    shutil.rmtree(www, ignore_errors=True)
    shutil.copytree(dist, www)
    ev = os.path.join(out, "evidence")
    shutil.rmtree(ev, ignore_errors=True)
    copied, missing = [], []
    for rel in evidence_files():
        src = os.path.join(ROOT, "evidence", rel)
        if not os.path.isfile(src):
            missing.append(rel)
            continue
        dst = os.path.join(ev, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        copied.append(rel)
    return {"www": www, "evidence": ev, "copied": copied, "missing": missing}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    r = stage(a.out)
    for m in r["missing"]:
        print(f"stage: evidence/{m} not built yet; the HMI shows it as missing", file=sys.stderr)
    print(f"stage: {r['www']} and {len(r['copied'])} evidence files in {r['evidence']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
