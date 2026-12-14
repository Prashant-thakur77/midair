#!/usr/bin/env python3
"""Recompute every published MIDAIR number from evidence/ and compare.

Published text marks each number with a claim tag:

    <!--claim:KEY-->VALUE<!--/claim-->

KEY names a function in tools/claims_registry.py that reads files under
evidence/ and returns the exact text that must appear as VALUE. The script
prints one line per claim (ok / MISMATCH / UNKNOWN) and exits non-zero on any
problem. It also fails if a claimed number appears in one document with a
different value in another.

Usage: python tools/check_claims.py [files...]
Default files: README.md, docs/DEVPOST.md, docs/CLAIMS.md (those that exist).
"""
from __future__ import annotations

import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import claims_registry  # noqa: E402

CLAIM_RE = re.compile(r"<!--claim:([a-z0-9_.]+)-->(.*?)<!--/claim-->", re.S)
DEFAULT_FILES = ["README.md", "docs/DEVPOST.md", "docs/CLAIMS.md"]


def find_claims(path: str) -> list[tuple[str, str, int]]:
    with open(path, encoding="utf-8") as f:
        text = f.read()
    out = []
    for m in CLAIM_RE.finditer(text):
        line = text.count("\n", 0, m.start()) + 1
        out.append((m.group(1), m.group(2).strip(), line))
    return out


def main(argv: list[str]) -> int:
    files = argv[1:] or [f for f in DEFAULT_FILES if os.path.exists(os.path.join(ROOT, f))]
    problems = 0
    seen: dict[str, tuple[str, str]] = {}
    total = 0
    for rel in files:
        path = os.path.join(ROOT, rel)
        for key, shown, line in find_claims(path):
            total += 1
            where = f"{rel}:{line}"
            fn = claims_registry.REGISTRY.get(key)
            if fn is None:
                print(f"UNKNOWN   {where} {key}: no recompute function")
                problems += 1
                continue
            try:
                expected = fn(ROOT)
            except Exception as exc:  # evidence missing or unreadable
                print(f"MISMATCH  {where} {key}: cannot recompute ({exc})")
                problems += 1
                continue
            if shown != expected:
                print(f"MISMATCH  {where} {key}: text says {shown!r}, evidence gives {expected!r}")
                problems += 1
            else:
                print(f"ok        {where} {key} = {shown}")
            if key in seen and seen[key][0] != shown:
                print(f"MISMATCH  {where} {key}: differs from {seen[key][1]} ({seen[key][0]!r})")
                problems += 1
            seen.setdefault(key, (shown, where))
    print(f"check_claims: {total} claims in {len(files)} files, {problems} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
