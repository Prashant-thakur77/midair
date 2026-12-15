"""Write docs/WHERE_QNX.md: every QNX API MIDAIR uses, with file:line and the C
function it is called from, found in the source (not typed by hand).

Usage: python tools/where_qnx.py [--check]   (--check: fail if the file is stale)
"""
from __future__ import annotations

import argparse
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
OUT = os.path.join(ROOT, "docs", "WHERE_QNX.md")
SRC = ["qnx"]
SKIP = ("qnx/tests/apicheck/include",)

# (API, what MIDAIR uses it for). Grouped as the README lists them.
APIS = [
    ("Security and the breaker", [
        ("secpol_resmgr_attach", "attach /dev/breaker/F1..F8 under the security policy, so only the types the policy names can open it"),
        ("ChannelCreate", "lockoutd's channel, created with _NTO_CHF_DISCONNECT and _NTO_CHF_UNBLOCK"),
        ("_NTO_CHF_DISCONNECT", "the kernel tells lockoutd when a feederd connection dies: the feeder goes BLIND"),
        ("io_close_ocb", "a closed feederd connection makes its feeder BLIND (and trips it in fire season)"),
        ("ConnectClientInfo", "the caller's credentials, checked against the role it claims"),
        ("iofunc_func_init", "resource-manager handlers for /dev/breaker"),
        ("devctl", "breaker commands from feederd, crewd and linecheck (status in ret_val)"),
        ("timer_create", "lockoutd's 1 ms pulse: GOOSE retransmission and breaker supervision"),
    ]),
    ("Messages between processes", [
        ("name_attach", "named channels: feederd (sample pulses), linecheck (close tests), lockoutd on the host build"),
        ("name_open", "clients connect by name"),
        ("MsgReceive", "the server side of every request"),
        ("MsgReply", "answers, with the status code"),
        ("MsgError", "refusals"),
        ("MsgSendPulse", "samplerd wakes feederd when new samples are in its ring; lockoutd asks linecheck for a close test"),
    ]),
    ("Raw Ethernet (/dev/bpf)", [
        ("BIOCSETIF", "bind to the process-bus interface"),
        ("BIOCSBLEN", "buffer size for a burst of 9-2LE frames"),
        ("BIOCIMMEDIATE", "deliver each frame as it arrives"),
        ("BIOCSETF", "kernel filter: only SV and GOOSE EtherTypes reach samplerd"),
    ]),
    ("Real time", [
        ("pthread_setschedparam", "SCHED_FIFO priorities per thread (ARCHITECTURE §1)"),
        ("ThreadCtl", "runmask: protection threads on their own cores, service processes on core 0"),
        ("mlockall", "no page faults after start-up"),
        ("ClockCycles", "receive stamps and decision times"),
        ("SYSPAGE_ENTRY", "cycles per second, to turn ClockCycles into time"),
        ("clock_nanosleep", "absolute-time periodic loops"),
        ("shm_open", "the sample rings and status blocks (seqlock, one writer each)"),
    ]),
    ("Logging", [
        ("slog2_register", "one slog2 buffer set per process"),
        ("slog2c", "log lines"),
    ]),
]

FILES = [
    ("qnx/image/slm-rpi5.xml", "SLM: start order, dependencies and restart of every process on the Pi 5"),
    ("qnx/image/slm-qemu.xml", "SLM: the same for the QEMU image"),
    ("qnx/image/slm-rpi5-mono.xml", "SLM: the monolith build (isolation A/B, ARCHITECTURE §4)"),
    ("qnx/image/gen_slm.py", "writes the SLM files from one table"),
    ("qnx/image/secpol/midair.policy", "security policy: which type may open /dev/breaker and /dev/bpf"),
    ("qnx/image/rpi5/midair-start.build", "Pi 5 image additions"),
    ("scripts/build-qemu-image.sh", "QEMU x86_64 image build"),
    ("scripts/make-policy.sh", "compiles the security policy"),
]

FUNC_RE = re.compile(r"^(?:static\s+|inline\s+|extern\s+)*[A-Za-z_][\w\s\*]*?\b([A-Za-z_]\w*)\s*\([^;]*$")


def sources() -> list[str]:
    out = []
    for top in SRC:
        for d, _, fs in os.walk(os.path.join(ROOT, top)):
            rel = os.path.relpath(d, ROOT)
            if rel.startswith(SKIP):
                continue
            out += [os.path.join(d, f) for f in fs if f.endswith((".c", ".inc", ".h"))]
    return sorted(out)


def enclosing(lines: list[str], i: int) -> str:
    """The C function whose body holds line i: the nearest definition line above it at column 0."""
    for j in range(i, -1, -1):
        ln = lines[j]
        if ln[:1] in (" ", "\t", "#", "/", "*", "}", "{") or not ln.strip():
            continue
        m = FUNC_RE.match(ln)
        if m and m.group(1) not in ("if", "for", "while", "switch", "return", "sizeof"):
            return m.group(1)
        return "(file scope)"
    return "(file scope)"


def find(api: str, files: list[str]) -> list[tuple[str, int, str]]:
    pat = re.compile(r"\b" + re.escape(api) + r"\b")
    hits = []
    for f in files:
        lines = open(f, encoding="utf-8").read().split("\n")
        in_comment = False
        for i, ln in enumerate(lines):
            code = ln
            if in_comment:
                if "*/" not in code:
                    continue
                code, in_comment = code.split("*/", 1)[1], False
            code = re.sub(r"/\*.*?\*/", "", code)
            if "/*" in code:
                code, in_comment = code.split("/*", 1)[0], True
            code = code.split("//", 1)[0]
            code = re.sub(r'"(?:\\.|[^"\\])*"', '""', code)
            if code.lstrip().startswith("#include"):
                continue
            if pat.search(code):
                hits.append((os.path.relpath(f, ROOT), i + 1, enclosing(lines, i)))
    return hits


def render() -> str:
    files = sources()
    L = ["# Where the QNX code is", "",
         "Every QNX API MIDAIR calls, with the file, line and function it is called from. "
         "Written by `tools/where_qnx.py` from the source; `--check` fails when this file is stale. "
         "QNX-only code is compiled with `__QNX__`; the host build uses POSIX stand-ins for the same calls.", ""]
    missing = []
    for group, apis in APIS:
        L += [f"## {group}", "", "| API | used for | where (file:line, function) |", "|---|---|---|"]
        for api, why in apis:
            hits = find(api, files)
            if not hits:
                missing.append(api)
                continue
            where = "<br>".join(f"`{f}:{n}` {fn}()" for f, n, fn in hits[:6])
            if len(hits) > 6:
                where += f"<br>and {len(hits) - 6} more"
            L.append(f"| `{api}` | {why} | {where} |")
        L.append("")
    L += ["## Image, start-up and policy files", "", "| file | what it is |", "|---|---|"]
    for f, why in FILES:
        if os.path.exists(os.path.join(ROOT, f)):
            L.append(f"| `{f}` | {why} |")
        else:
            missing.append(f)
    L.append("")
    if missing:
        raise SystemExit(f"where_qnx: not found in the source: {', '.join(missing)}")
    return "\n".join(L)


README = os.path.join(ROOT, "README.md")
BEGIN, END = "<!--where-qnx-->", "<!--/where-qnx-->"


def readme_table() -> str:
    """The README's short form: one row per API group, first call site of each API."""
    files = sources()
    L = ["| QNX API | where (file:function) |", "|---|---|"]
    for group, apis in APIS:
        cells = []
        for api, _ in apis:
            hits = find(api, files)
            if hits:
                f, _, fn = hits[0]
                cells.append(f"`{api}` {f}:{fn}()")
        L.append(f"| {group} | " + "<br>".join(cells) + " |")
    return "\n".join(L)


def with_readme_table(cur: str) -> str | None:
    if BEGIN not in cur or END not in cur:
        return None
    head, rest = cur.split(BEGIN, 1)
    _, tail = rest.split(END, 1)
    return f"{head}{BEGIN}\n{readme_table()}\n{END}{tail}"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args(argv)
    text = render()
    rd = open(README, encoding="utf-8").read() if os.path.exists(README) else ""
    new_rd = with_readme_table(rd)
    if a.check:
        cur = open(OUT, encoding="utf-8").read() if os.path.exists(OUT) else ""
        if cur != text:
            print("docs/WHERE_QNX.md is stale: run python tools/where_qnx.py", file=sys.stderr)
            return 1
        if new_rd is not None and new_rd != rd:
            print("README.md's QNX table is stale: run python tools/where_qnx.py", file=sys.stderr)
            return 1
        return 0
    with open(OUT, "w", encoding="utf-8") as fh:
        fh.write(text)
    print(f"wrote {os.path.relpath(OUT, ROOT)}")
    if new_rd is not None and new_rd != rd:
        with open(README, "w", encoding="utf-8") as fh:
            fh.write(new_rd)
        print("updated the QNX table in README.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
