"""Record a real terminal run with the time of every output line, for the site's run player.

  python3 tools/record_cast.py <name> "<title>" -- <command ...>

Runs the command from the repo root (stdout and stderr merged, Python unbuffered), stamps each line
with the seconds since start, and writes evidence/casts/<name>.json: the command, the commit, the
start time, the exit status, the wall time and the lines. Nothing is edited afterwards: the site
plays the file as it was recorded. Development host, not real time: the times are functional.
"""
from __future__ import annotations

import json
import os
import platform
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))


def main(argv: list[str]) -> int:
    if len(argv) < 4 or "--" not in argv:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    name, title = argv[0], argv[1]
    cmd = argv[argv.index("--") + 1:]
    commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True,
                            text=True).stdout.strip()
    dirty = bool(subprocess.run(["git", "status", "--porcelain", "--untracked-files=no"], cwd=ROOT,
                                capture_output=True, text=True).stdout.strip())
    env = dict(os.environ, PYTHONUNBUFFERED="1")
    started = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
    t0 = time.monotonic()
    p = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, bufsize=1)
    lines = []
    assert p.stdout is not None
    for line in p.stdout:
        t = round(time.monotonic() - t0, 3)
        text = line.rstrip("\n").replace(ROOT, "<clone>")
        lines.append([t, text])
        print(f"{t:8.3f}  {text}", flush=True)
    code = p.wait()
    wall = round(time.monotonic() - t0, 3)
    out = {
        "name": name,
        "title": title,
        "command": " ".join(cmd),
        "commit": commit + ("+local changes" if dirty else ""),
        "started_utc": started,
        "host": f"{platform.system()} {platform.machine()} development machine (not real time)",
        "exit": code,
        "wall_s": wall,
        "lines": lines,
    }
    os.makedirs(os.path.join(ROOT, "evidence", "casts"), exist_ok=True)
    path = os.path.join(ROOT, "evidence", "casts", f"{name}.json")
    with open(path, "w") as f:
        json.dump(out, f, indent=1)
        f.write("\n")
    print(f"wrote {os.path.relpath(path, ROOT)}: {len(lines)} lines, exit {code}, {wall} s", file=sys.stderr)
    return code


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
