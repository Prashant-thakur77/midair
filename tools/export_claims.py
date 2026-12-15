#!/usr/bin/env python3
"""Write every claim value, recomputed from evidence/, to one JSON file.

The site reads this file at build time so that no number on it is typed by hand.
Each value is the exact text tools/check_claims.py would put inside a claim tag.

Usage: python tools/export_claims.py [OUT]   (default: site/src/data/claims.json)
"""
from __future__ import annotations

import json
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import claims_registry  # noqa: E402


def main(argv: list[str]) -> int:
    out = argv[1] if len(argv) > 1 else os.path.join(ROOT, "site", "src", "data", "claims.json")
    values, failed = {}, []
    for key in sorted(claims_registry.REGISTRY):
        try:
            values[key] = str(claims_registry.REGISTRY[key](ROOT))
        except Exception as e:  # a missing evidence file must not be papered over
            failed.append(f"{key}: {e}")
    if failed:
        print("could not compute:\n  " + "\n  ".join(failed), file=sys.stderr)
        return 1
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        json.dump(values, f, indent=1, sort_keys=True)
        f.write("\n")
    print(f"{len(values)} claims -> {os.path.relpath(out, ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
