"""Write the SLM configuration for a MIDAIR target.

One component per process, each with its own uid and security type
(qnx/image/secpol/midair.policy), restarted by SLM when it dies. lockoutd is
the first component: it holds every hardwired trip line asserted until it has
read the lock file, and every other component waits for /dev/breaker/F1. On
the Pi 5 the network stack (io-sock) is started by SLM after lockoutd, so a
feeder is never energised by a network that came up before the lock was read.
One feederd component per feeder.

Also writes slm-<target>-mono.xml: the monolith comparison build (ARCHITECTURE §4) for an evaluation image.

Usage: python3 qnx/image/gen_slm.py            (rewrites qnx/image/slm-{rpi5,qemu}[-mono].xml)
       python3 qnx/image/gen_slm.py --check    (exit 1 if a file is out of date)
"""
from __future__ import annotations

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GID = 2000
UID = {"lockoutd": 2001, "samplerd": 2002, "feederd": 2003, "edged": 2004, "linecheck": 2005,
       "recorder": 2006, "crewd": 2007, "labeller": 2008}
TYPE = {"lockoutd": "midair_lockout_t", "samplerd": "midair_sampler_t", "feederd": "midair_feeder_t",
        "edged": "midair_edge_t", "linecheck": "midair_linecheck_t", "recorder": "midair_recorder_t",
        "crewd": "midair_crew_t", "labeller": "midair_ml_t"}
ROLE_NUM = {"feeder": 1, "crew": 2, "linecheck": 3}

TARGETS = {
    # Pi 5: GEM Ethernet through io-sock, the hardwired trip line on GPIO17 (hardware/WIRING.md)
    "rpi5": {"iface": "cgem0", "feeders": 3, "gpio": "17,-1,-1",
             "io_sock": "/proc/boot/io-sock -m phy -m fdt -d cgem"},
    # QEMU x86_64 reviewer image: mkqnximage starts io-sock before SLM; no GPIO
    "qemu": {"iface": "vtnet0", "feeders": 3, "gpio": None, "io_sock": None},
}

BIN = "/data/midair/bin"
ETC = "/data/midair/etc"
DATA = "/data/midair"


def component(name: str, cmd: str, args: str, *, user: str, typ: str | None, depends=(), waitfor=None,
              log: str | None = None, priority: str | None = None) -> str:
    out = [f'  <SLM:component name="{name}">']
    for d in depends:
        out.append(f"    <SLM:depend>{d}</SLM:depend>")
    out.append(f"    <SLM:command>{cmd}</SLM:command>")
    if args:
        out.append(f"    <SLM:args>{args}</SLM:args>")
    if priority:
        out.append(f"    <SLM:priority>{priority}</SLM:priority>")
    out.append(f"    <SLM:user>{user}</SLM:user>")
    if typ:
        out.append(f"    <SLM:type>{typ}</SLM:type>")
    if log:
        out.append(f'    <SLM:stdout iomode="a">{DATA}/log/{log}.log</SLM:stdout>')
        out.append(f'    <SLM:stderr iomode="a">{DATA}/log/{log}.log</SLM:stderr>')
    if waitfor:
        out.append(f'    <SLM:waitfor wait="pathname" polltime="20:10000">{waitfor}</SLM:waitfor>')
    out.append("    <SLM:repair>restart</SLM:repair>")
    out.append("  </SLM:component>")
    return "\n".join(out)


def user(p: str) -> str:
    return f"{UID[p]}:{GID}"


def module_args(target: str, roles: str) -> list[tuple[str, str, str]]:
    """(component, module, arguments) for every MIDAIR module on a target, in start order."""
    t = TARGETS[target]
    n = t["feeders"]
    lk_args = (f"--if {t['iface']} --feeders {n} --lock {DATA}/lock/lock.bin --crew {ETC}/crew.txt "
               f"--status {DATA}/run/lockoutd.json {roles}")
    if t["gpio"]:
        lk_args += f" --gpio {t['gpio']}"
    spans = "".join(f" --spans {k}:{ETC}/spans_F{k}.txt" for k in range(1, n + 1))
    out = [("lockoutd", "lockoutd", lk_args),
           ("samplerd", "samplerd", f"--if {t['iface']} --feeders {n}"),
           ("edged", "edged", f"--conf {ETC}/farend.conf")]
    out += [(f"feederd_F{k}", "feederd", f"--feeder {k} --conf {ETC}/feeders.conf") for k in range(1, n + 1)]
    out += [("linecheck", "linecheck", f"--conf {ETC}/farend.conf"),
            ("recorder", "recorder", f"--feeders {n} --out {DATA}/events"),
            ("crewd", "crewd", f"--feeders {n} --www {DATA}/www --port 8080 --events {DATA}/events "
                               f"--labels {DATA}/run/labels.json --site {ETC}/site.json --evidence {DATA}/evidence"),
            ("labeller", "labeller", f"--feeders {n} --out {DATA}/run/labels.json{spans}")]
    return out


DEPENDS = {"samplerd": "net", "edged": ("lockoutd",), "feederd": ("lockoutd", "samplerd"),
           "linecheck": ("lockoutd", "samplerd"), "recorder": ("samplerd",), "crewd": "net",
           "labeller": ("lockoutd",)}


# slm starts a child at its own priority (10); a type whose policy caps it lower must say so or
# the start is refused (seen on the QEMU target: "Operation not permitted")
PRIORITY = {"labeller": "8f"}


def render(target: str) -> str:
    t = TARGETS[target]
    roles = " ".join(f"--role-uid {ROLE_NUM[r]}={UID[p]}"
                     for r, p in (("feeder", "feederd"), ("crew", "crewd"), ("linecheck", "linecheck")))
    mods = module_args(target, roles)
    parts = [
        "<!-- MIDAIR supervision for the " + target + " image. Generated by qnx/image/gen_slm.py: edit that,",
        "     not this file. Every process runs with its own uid and security type",
        "     (qnx/image/secpol/midair.policy) and is restarted when it dies. lockoutd comes first",
        "     and holds every hardwired trip line until it has read the lock file. -->",
        "<SLM:system>",
        component("lockoutd", f"{BIN}/lockoutd", mods[0][2], user=user("lockoutd"), typ=TYPE["lockoutd"],
                  waitfor="/dev/breaker/F1", log="lockoutd"),
    ]
    net_dep: tuple[str, ...] = ("lockoutd",)
    if t["io_sock"]:
        cmd, _, args = t["io_sock"].partition(" ")
        parts.append(component("io-sock", cmd, args, user="0:0", typ="io_sock_t", depends=("lockoutd",),
                               waitfor="/dev/socket/2"))
        net_dep = ("lockoutd", "io-sock")
    for comp, mod, args in mods[1:]:
        dep = DEPENDS[mod]
        parts.append(component(comp, f"{BIN}/{mod}", args, user=user(mod), typ=TYPE[mod],
                               depends=net_dep if dep == "net" else dep, log=comp,
                               priority=PRIORITY.get(mod)))
    parts.append("</SLM:system>")
    return "\n".join(parts) + "\n"


def render_mono(target: str) -> str:
    """The monolith comparison build (ARCHITECTURE §4) for an evaluation image: every module a thread of one
    process, one component, restarted whole. One process holds one uid and one security type, so the
    evaluation image runs it with the open policy and maps every lockoutd role to the same uid: that
    loss is part of what the comparison measures. The type is only a name (slm starts nothing without one)."""
    t = TARGETS[target]
    roles = " ".join(f"--role-uid {ROLE_NUM[r]}=0" for r in ("feeder", "crew", "linecheck"))
    mods = module_args(target, roles)
    args = " -- ".join(f"{mod} {a}" for _, mod, a in mods)
    parts = [
        "<!-- MIDAIR monolith comparison build for the " + target + " evaluation image. Generated by",
        "     qnx/image/gen_slm.py. Not for service: every module runs as a thread of one process",
        "     (midair_mono) with one uid, restarted whole when any part of it dies. -->",
        "<SLM:system>",
    ]
    deps: tuple[str, ...] = ()
    if t["io_sock"]:
        cmd, _, a = t["io_sock"].partition(" ")
        parts.append(component("io-sock", cmd, a, user="0:0", typ="io_sock_t", waitfor="/dev/socket/2"))
        deps = ("io-sock",)
    parts.append(component("midair_mono", f"{BIN}/midair_mono", args, user="0:0", typ="midair_mono_t", depends=deps,
                           log="midair_mono"))
    parts.append("</SLM:system>")
    return "\n".join(parts) + "\n"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args(argv)
    stale = []
    for target, suffix, fn in [(t, s, f) for t in TARGETS for s, f in (("", render), ("-mono", render_mono))]:
        path = os.path.join(HERE, f"slm-{target}{suffix}.xml")
        text = fn(target)
        if a.check:
            if not os.path.exists(path) or open(path).read() != text:
                stale.append(path)
        else:
            with open(path, "w") as fh:
                fh.write(text)
    for p in stale:
        print(f"out of date: {p} (run python3 qnx/image/gen_slm.py)")
    return 1 if stale else 0


if __name__ == "__main__":
    sys.exit(main())
