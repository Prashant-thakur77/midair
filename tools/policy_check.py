"""Static check of the MIDAIR security policy and SLM files, before any target.

Reads qnx/image/secpol/midair.policy and qnx/image/slm-*.xml and checks that
the rules give exactly the access ARCHITECTURE §5 asks for, and in particular that
nothing in them grants any of the four required refusals:

  1. midair_ml_t (labeller) cannot connect to lockoutd or open /dev/breaker
  2. midair_crew_t (crewd) cannot send TRIP and cannot open /dev/bpf
  3. only midair_sampler_t and midair_lockout_t may open /dev/bpf
  4. a root shell without a MIDAIR type cannot open /dev/breaker

Also: every SLM component runs with the uid and type the policy expects, each
process's priority ability matches its SCHED_FIFO priority in qnx/common/rt.h,
lockoutd pins each role to its process's uid. With --system FILE (a policy
generated on a target, joined with ours), refusal 4 is also checked against
the system's own rules for user_root_t.

This proves the files say the right thing; scripts/target-test.sh proves the
booted image enforces it.

Usage: python3 tools/policy_check.py [--system FILE] [--out evidence/policy/static_check.json]
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
POLICY = os.path.join(ROOT, "qnx", "image", "secpol", "midair.policy")
SLM = [os.path.join(ROOT, "qnx", "image", f"slm-{t}.xml") for t in ("rpi5", "qemu")]
RT_H = os.path.join(ROOT, "qnx", "common", "rt.h")

PROC_TYPE = {"lockoutd": "midair_lockout_t", "samplerd": "midair_sampler_t", "feederd": "midair_feeder_t",
             "edged": "midair_edge_t", "linecheck": "midair_linecheck_t", "recorder": "midair_recorder_t",
             "crewd": "midair_crew_t", "labeller": "midair_ml_t"}
RT_NAME = {"lockoutd": "LOCKOUTD", "samplerd": "SAMPLERD", "feederd": "FEEDERD", "edged": "EDGED",
           "linecheck": "LINECHECK", "recorder": "RECORDER", "crewd": "CREWD", "labeller": "LABELLER"}


def strip_comments(text: str) -> str:
    return "\n".join(ln.split("#", 1)[0] for ln in text.splitlines())


def parse_policy(text: str) -> dict:
    t = strip_comments(text)
    pol = {"types": set(re.findall(r"^\s*type\s+(\w+)\s*;", t, re.M)), "abilities": {}, "attach": {}, "mounts": []}
    for typ, body in re.findall(r"allow\s+(\w+)\s+self:ability\s*\{(.*?)\};", t, re.S):
        pol["abilities"].setdefault(typ, []).extend(body.split())
    for typ, body in re.findall(r"allow_attach\s+(\w+)\s*\{(.*?)\};", t, re.S):
        pol["attach"].setdefault(typ, []).extend(body.split())
    for owner, acl, path in re.findall(r"mount_point\s+(\d+:\d+)\s*\{(.*?)\}\s*(\S+?);", t, re.S):
        items = acl.split()
        users = {int(m.group(1)) for a in items for m in [re.match(r"u:(\d+):", a)] if m}
        pol["mounts"].append({"owner": int(owner.split(":")[0]), "mode": items[0], "acl_uids": users, "path": path})
    return pol


def connects(pol: dict, typ: str) -> set[str]:
    out: set[str] = set()
    for a in pol["abilities"].get(typ, []):
        if a.startswith("channel_connect:"):
            out |= set(a.split(":", 1)[1].split(","))
    return out


def priority_max(pol: dict, typ: str) -> int | None:
    for a in pol["abilities"].get(typ, []):
        m = re.match(r"priority:(\d+)-(\d+)$", a)
        if m:
            return int(m.group(2))
    return None


def parse_slm(path: str) -> list[dict]:
    text = open(path).read()
    comps = []
    for name, body in re.findall(r'<SLM:component name="([^"]+)">(.*?)</SLM:component>', text, re.S):
        def tag(t):
            m = re.search(rf"<SLM:{t}>(.*?)</SLM:{t}>", body, re.S)
            return m.group(1).strip() if m else None
        comps.append({"name": name, "command": tag("command"), "args": tag("args") or "", "user": tag("user"),
                      "type": tag("type"), "depends": re.findall(r"<SLM:depend>(.*?)</SLM:depend>", body),
                      "restart": "<SLM:repair>restart</SLM:repair>" in body})
    return comps


def rt_prios() -> dict[str, int]:
    return {m.group(1): int(m.group(2))
            for m in re.finditer(r"#define RT_PRIO_(\w+) (\d+)", open(RT_H).read())}


def run(system: str | None = None) -> dict:
    pol = parse_policy(open(POLICY).read())
    sys_pol = parse_policy(open(system).read()) if system else None
    checks: list[dict] = []

    def check(name: str, ok: bool, **seen):
        checks.append({"check": name, "pass": bool(ok), "seen": {k: sorted(v) if isinstance(v, set) else v
                                                                 for k, v in seen.items()}})

    slm = {os.path.basename(p): parse_slm(p) for p in SLM}
    uid_of: dict[str, int] = {}
    for comps in slm.values():
        for c in comps:
            base = c["name"].split("_F")[0]
            if base in PROC_TYPE:
                uid_of.setdefault(base, int(c["user"].split(":")[0]))
    breaker = [m for m in pol["mounts"] if m["path"].startswith("/dev/breaker/")]
    bpf = [m for m in pol["mounts"] if m["path"] == "/dev/bpf"]
    midair_uids = set(uid_of.values())

    # SLM files agree with the policy
    for fname, comps in slm.items():
        names = [c["name"] for c in comps]
        check(f"{fname}: lockoutd is the first component and every MIDAIR component depends on it, directly "
              "or through one that does", names and names[0] == "lockoutd" and all(
                  c["name"] == "lockoutd" or "lockoutd" in c["depends"] or
                  any("lockoutd" in d["depends"] for d in comps if d["name"] in c["depends"]) for c in comps),
              order=names)
        check(f"{fname}: every component restarts on death", all(c["restart"] for c in comps))
        n = int(re.search(r"--feeders (\d+)", next(c for c in comps if c["name"] == "lockoutd")["args"]).group(1))
        check(f"{fname}: one feederd component per feeder", sorted(c["name"] for c in comps
                                                                   if c["name"].startswith("feederd_F"))
              == sorted(f"feederd_F{k}" for k in range(1, n + 1)), feeders=n)
        bad = [c["name"] for c in comps if c["name"].split("_F")[0] in PROC_TYPE and
               (c["type"] != PROC_TYPE[c["name"].split("_F")[0]] or
                int(c["user"].split(":")[0]) != uid_of[c["name"].split("_F")[0]])]
        check(f"{fname}: each MIDAIR process runs with its own type and uid", not bad, wrong=bad)
        lk = next(c for c in comps if c["name"] == "lockoutd")["args"]
        pins = dict(re.findall(r"--role-uid (\d)=(\d+)", lk))
        check(f"{fname}: lockoutd pins the feeder, crew and line-check roles to their processes' uids",
              pins == {"1": str(uid_of["feederd"]), "2": str(uid_of["crewd"]), "3": str(uid_of["linecheck"])},
              pins=pins)
    check("each MIDAIR process has its own uid", len(midair_uids) == len(PROC_TYPE), uids=uid_of)
    check("every MIDAIR type used by SLM is declared in the policy", all(t in pol["types"]
                                                                         for t in PROC_TYPE.values()))

    # priorities
    prios = rt_prios()
    wrong = {p: (priority_max(pol, t), prios.get(RT_NAME[p])) for p, t in PROC_TYPE.items()
             if priority_max(pol, t) != prios.get(RT_NAME[p])}
    check("each type's priority ability tops out at its process's SCHED_FIFO priority (rt.h)", not wrong,
          mismatch=wrong)

    # who owns and may open the devices
    check("/dev/breaker/F1..F8 are attached by lockoutd only",
          sorted(pol["attach"].get("midair_lockout_t", [])) == sorted(f"/dev/breaker/F{k}" for k in range(1, 9))
          and not any(p.startswith("/dev/breaker") for t, ps in pol["attach"].items()
                      if t != "midair_lockout_t" for p in ps))
    br_acl = set.union(*(m["acl_uids"] for m in breaker)) if breaker else set()
    check("/dev/breaker: owner lockoutd; access list exactly feederd, linecheck, crewd",
          len(breaker) == 8 and all(m["owner"] == uid_of["lockoutd"] for m in breaker)
          and br_acl == {uid_of["feederd"], uid_of["linecheck"], uid_of["crewd"]}
          and all(m["mode"] == "rw-------" for m in breaker), acl=br_acl)
    to_lockout = {t for t in pol["abilities"] if "midair_lockout_t" in connects(pol, t)}
    check("channel to lockoutd: only feederd, linecheck, crewd (and slm to wait for it)",
          to_lockout == {"midair_feeder_t", "midair_linecheck_t", "midair_crew_t", "slm_t"}, types=to_lockout)

    # refusal 1
    check("refusal 1: labeller (midair_ml_t) has no channel to lockoutd and is not on /dev/breaker's list",
          "midair_lockout_t" not in connects(pol, "midair_ml_t") and uid_of["labeller"] not in br_acl,
          connects=connects(pol, "midair_ml_t"))
    # refusal 2
    bpf_acl = bpf[0]["acl_uids"] if bpf else set()
    check("refusal 2: crewd (midair_crew_t) is not on /dev/bpf's list and cannot speak as a feederd "
          "(the feeder role is pinned to another uid), so it can never send TRIP",
          uid_of["crewd"] not in bpf_acl and uid_of["crewd"] != uid_of["feederd"], bpf_acl=bpf_acl)
    # refusal 3
    check("refusal 3: of the MIDAIR users only lockoutd and samplerd are on /dev/bpf's list",
          len(bpf) == 1 and (bpf_acl & midair_uids) == {uid_of["lockoutd"], uid_of["samplerd"]}
          and bpf[0]["mode"] == "rw-------", bpf_acl=bpf_acl)
    net = {t for t in PROC_TYPE.values() if "io_sock_t" in connects(pol, t)}
    check("refusal 3: only lockoutd, samplerd and crewd (web sockets) reach io-sock at all",
          net == {"midair_lockout_t", "midair_sampler_t", "midair_crew_t"}, types=net)
    # refusal 4
    root_rules = pol["abilities"].get("user_root_t", []) + pol["attach"].get("user_root_t", [])
    ok4 = not root_rules and uid_of and 0 not in br_acl
    seen4 = {"midair_rules_for_user_root_t": root_rules}
    if sys_pol is not None:
        ok4 = ok4 and "midair_lockout_t" not in connects(sys_pol, "user_root_t")
        seen4["system_user_root_connects"] = sorted(connects(sys_pol, "user_root_t"))
    check("refusal 4: no rule gives a root shell (user_root_t) a channel to lockoutd"
          + ("" if sys_pol is not None else " (MIDAIR rules only: no system policy given)"), ok4, **seen4)

    res = {"policy": os.path.relpath(POLICY, ROOT), "slm": [os.path.relpath(p, ROOT) for p in SLM],
           "system_policy": system, "passed": sum(c["pass"] for c in checks), "total": len(checks),
           "checks": checks,
           "note": "Static check of the files. Enforcement on a booted image is scripts/target-test.sh."}
    return res


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--system")
    ap.add_argument("--out", default=os.path.join(ROOT, "evidence", "policy", "static_check.json"))
    a = ap.parse_args(argv)
    r = run(a.system)
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, "w") as fh:
        json.dump(r, fh, indent=1)
        fh.write("\n")
    for c in r["checks"]:
        print(("PASS " if c["pass"] else "FAIL ") + c["check"])
    print(f"{r['passed']}/{r['total']} checks passed")
    return 0 if r["passed"] == r["total"] else 1


if __name__ == "__main__":
    sys.exit(main())
