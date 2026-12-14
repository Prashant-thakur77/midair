#!/usr/bin/env python3
"""Recompute every published MIDAIR number from evidence/ and compare.

Published text marks each number with a claim tag:

    <!--claim:KEY-->VALUE<!--/claim-->

KEY names a function in tools/claims_registry.py that reads files under
evidence/ and returns the exact text that must appear as VALUE. The script
prints one line per claim (ok / MISMATCH / UNKNOWN) and exits non-zero on any
problem. It also fails if a claimed number appears in one document with a
different value in another.

Usage: python tools/check_claims.py [--write] [files...]
       python tools/check_claims.py --plain FILE   (the text with the markers removed, to paste)
Default files: README.md, docs/DEVPOST.md, docs/CLAIMS.md, video/SCRIPT.md (those that exist);
with the default files, every key used in docs/DEVPOST.md or video/SCRIPT.md must also be in README.md.
--write fills every VALUE from its recompute function (so no number is typed
by hand), then checks as usual. A key with no function is left as it is.
"""
from __future__ import annotations

import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import claims_registry  # noqa: E402

CLAIM_RE = re.compile(r"<!--claim:([a-z0-9_.]+)-->(.*?)<!--/claim-->", re.S)
DEFAULT_FILES = ["README.md", "docs/DEVPOST.md", "docs/CLAIMS.md", "video/SCRIPT.md"]
# every number on the Devpost page and in the video must also be in the README
MUST_BE_IN_README = ["docs/DEVPOST.md", "video/SCRIPT.md"]


def find_claims(path: str) -> list[tuple[str, str, int]]:
    with open(path, encoding="utf-8") as f:
        text = f.read()
    out = []
    for m in CLAIM_RE.finditer(text):
        line = text.count("\n", 0, m.start()) + 1
        out.append((m.group(1), m.group(2).strip(), line))
    return out


def fill(path: str) -> int:
    """Rewrite every claim VALUE in the file from the registry. Returns how many changed."""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    changed = 0

    def sub(m):
        nonlocal changed
        fn = claims_registry.REGISTRY.get(m.group(1))
        if fn is None:
            return m.group(0)
        try:
            v = fn(ROOT)
        except Exception:  # evidence not there yet: leave the text, the check reports it
            return m.group(0)
        if v != m.group(2).strip():
            changed += 1
        return f"<!--claim:{m.group(1)}-->{v}<!--/claim-->"
    new = CLAIM_RE.sub(sub, text)
    if new != text:
        with open(path, "w", encoding="utf-8") as f:
            f.write(new)
    return changed


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args[:1] == ["--plain"] and len(args) == 2:
        with open(os.path.join(ROOT, args[1]) if not os.path.isabs(args[1]) else args[1], encoding="utf-8") as f:
            print(CLAIM_RE.sub(lambda m: m.group(2).strip(), f.read()), end="")
        return 0
    write = "--write" in args
    args = [a for a in args if a != "--write"]
    files = args or [f for f in DEFAULT_FILES if os.path.exists(os.path.join(ROOT, f))]
    if write:
        for rel in files:
            n = fill(os.path.join(ROOT, rel))
            if n:
                print(f"filled    {rel}: {n} values")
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
    readme = os.path.join(ROOT, "README.md")
    if not args and os.path.exists(readme):
        in_readme = {k for k, _, _ in find_claims(readme)}
        for rel in MUST_BE_IN_README:
            if not os.path.exists(os.path.join(ROOT, rel)):
                continue
            for key, _, line in find_claims(os.path.join(ROOT, rel)):
                if key not in in_readme:
                    print(f"NOT IN README  {rel}:{line} {key}")
                    problems += 1
    print(f"check_claims: {total} claims in {len(files)} files, {problems} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
