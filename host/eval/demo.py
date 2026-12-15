"""The demo: a conductor breaks and falls, and the relay opens the feeder before it lands.

Plays the demo feeder set (host/eval/target_conf.py: F1 a broken conductor,
F2 a main-line fault, F3 a load step) toward a running MIDAIR relay:

  1. the feeders' quiet stretch loops while the breakers are open;
  2. two crew confirm a close of every feeder on the control-room socket
     (crewd, as the HMI sends it); lockoutd runs the line check; the breaker
     IED closes the breakers;
  3. the scenarios play once with the feeders in service;
  4. from the breaker IED's own log, on the wave's sample clock: when the wire
     parted, when the trip arrived, when the breaker opened, and when the wire
     would have reached the ground.

Targets:
  --local                    the host build of every process, in an unprivileged
                             network namespace (no QNX needed)
  --target IP --if IFACE     a booted MIDAIR image (QEMU or Pi 5) whose station
                             bus is the host's IFACE; svpub needs raw sockets
                             there (run as root or under sudo)

Writes the result to --out (default build/demo/demo.json) and prints the timeline.
Dev scenarios only. The host is not a real-time system: its milliseconds are
functional, not a timing claim.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

from host.eval import target_conf
from host.eval.lockrun import BIN_HOST, BIN_QNX, ROOT, Run
from host.eval.pipeline import hmi_root, loop_len, PERIOD
from host.eval import runner
from host.sim import render, synth
from host.wsclient import WS

FS = synth.FS


# ---------------------------------------------------------------- the waves

def quiet_set(out_dir: str, meta: dict) -> str:
    """demo-quiet.mdw: every slot's stretch before its first event, one length, the seam smooth on F1."""
    parts, firsts = [], []
    for s in meta["slots"]:
        sc, wave = runner.load_wave(_path(s["scenario"]))
        t0 = min([e["t"] for e in sc.get("events", [])] or [sc["duration_s"]])
        parts.append(wave)
        firsts.append(t0)
    n0 = int((min(firsts) - 0.1) * FS) // PERIOD * PERIOD
    n = loop_len(parts[0]["samples"], n0)
    quiet = [{"samples": w["samples"][:n], "vpres": [v for v in w["vpres"] if v[0] * FS < n],
              "farend_phases": w["farend_phases"], "truth": {}} for w in parts]
    path = os.path.join(out_dir, "demo-quiet.mdw")
    render.write_mdw(path, quiet)
    return path


def _path(sid: str) -> str:
    for p in runner.split_paths("dev"):
        if os.path.basename(p)[:-5] == sid:
            return p
    raise SystemExit(f"demo: dev scenario {sid} not found")


def prepare(out_dir: str) -> dict:
    meta = target_conf.write(out_dir)
    meta["quiet_mdw"] = quiet_set(out_dir, meta)
    for s in meta["slots"]:
        _, wave = runner.load_wave(_path(s["scenario"]))
        s["t_land"] = wave["truth"].get("t_land")
    return meta


# ---------------------------------------------------------------- the target

class Target:
    """Where the relay runs: its control-room address and the host interface on its station bus."""

    def __init__(self, ip: str, port: int, iface: str, sudo: bool):
        self.ip, self.port, self.iface, self.sudo = ip, port, iface, sudo

    def state(self) -> dict | None:
        try:
            with urllib.request.urlopen(f"http://{self.ip}:{self.port}/api/state", timeout=2) as r:
                return json.loads(r.read())
        except (OSError, ValueError):
            return None

    def locks(self) -> list[dict]:
        st = self.state() or {}
        return [f.get("lock") or {} for f in st.get("feeders", [])]

    def svpub(self, mdw: str, log: str, *extra: str) -> list[str]:
        argv = [f"{BIN_HOST}/svpub", self.iface, mdw, "--log", log, *extra]
        return (["sudo", "-n"] if self.sudo else []) + argv


def wait_for(cond, timeout: float) -> bool:
    t_end = time.monotonic() + timeout
    while time.monotonic() < t_end:
        if cond():
            return True
        time.sleep(0.05)
    return False


def svlog(path: str) -> list[dict]:
    try:
        return [json.loads(ln) for ln in open(path) if ln.startswith("{")]
    except OSError:
        return []


def drive(T: Target, meta: dict, work: str, say=print) -> dict:
    n = len(meta["slots"])
    say(f"relay at http://{T.ip}:{T.port}/  station bus {T.iface}  feeders {n}")
    if not wait_for(lambda: T.state() is not None, 60):
        raise SystemExit("demo: the relay's control-room server (crewd) does not answer")
    qlog = os.path.join(work, "quiet.jsonl")
    q = subprocess.Popen(T.svpub(meta["quiet_mdw"], qlog, "--loop", "--duration", "120"),
                         stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    try:
        if not wait_for(lambda: all(lk.get("breaker_healthy") for lk in T.locks()) and len(T.locks()) == n, 30):
            raise SystemExit("demo: the relay does not hear the breaker IED (check the interface); "
                             f"the control room shows {json.dumps(T.locks())}")
        say("breaker IED heard; feeders open. Two crew confirm a close of every feeder:")
        for s in meta["slots"]:      # one control-room screen per feeder: crewd limits requests per screen
            ws = WS(T.ip, T.port)
            for c in meta["crew"]:
                ws.send_json({"type": "close", "feeder": s["feeder"], "crew": c["id"], "pin": c["pin"]})
                r = ws.recv_json("close_result")
                say(f"  F{s['feeder']} crew {c['id']}: {r.get('result')} ({r.get('state', '')})")
            ws.close()
        if not wait_for(lambda: all(lk.get("state") == "closed" for lk in T.locks()), 10):
            raise SystemExit(f"demo: not every feeder closed: {T.locks()}")
        wait_for(lambda: sum(e["ev"] == "breaker_close" for e in svlog(qlog)) >= n, 3)
        say("line check passed on every feeder; breakers closed. Feeders in service.")
        time.sleep(2.5)       # in service long enough for the recorder's 2 s before the event
    finally:
        q.send_signal(signal.SIGTERM)
        q.wait(timeout=10)
    dlog = os.path.join(work, "demo.jsonl")
    say("playing the scenarios once...")
    subprocess.run(T.svpub(os.path.join(os.path.dirname(meta["quiet_mdw"]), "demo.mdw"), dlog, "--start-closed"),
                   stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT, check=True, timeout=120)
    time.sleep(1.0)
    ev = svlog(dlog)
    locks = T.locks()
    rows = []
    for s in meta["slots"]:
        k = s["feeder"]
        rx = next((e for e in ev if e["ev"] == "trip_rx" and e["feeder"] == k), None)
        op = next((e for e in ev if e["ev"] == "breaker_open" and e["feeder"] == k), None)
        lk = locks[k - 1] if k - 1 < len(locks) else {}
        row = {"feeder": k, "kind": s["kind"], "scenario": s["scenario"], "t_break_s": s.get("t_break"),
               "t_land_s": s.get("t_land"), "trip_rx_s": rx["t_s"] if rx else None,
               "open_s": op["t_s"] if op else None, "state_after": lk.get("state"), "trips": lk.get("trips")}
        if s["kind"] == "break" and op and s.get("t_land") is not None:
            row["dead_before_ground_s"] = round(s["t_land"] - op["t_s"], 3)
        rows.append(row)
    res = {"slots": rows, "note": __doc__.split("\n\n")[-1].replace("\n", " ").strip()}
    say("")
    for r in rows:
        say(timeline(r))
    return res


def timeline(r: dict) -> str:
    k = f"F{r['feeder']} {r['kind']:<5} {r['scenario']}"
    if r["kind"] == "break":
        if r["open_s"] is None:
            return f"{k}: wire parted at {r['t_break_s']:.3f} s; the breaker did NOT open"
        return (f"{k}: wire parted at {r['t_break_s']:.3f} s, trip at the breaker {r['trip_rx_s']:.3f} s, breaker open "
                f"{r['open_s']:.3f} s, wire reaches the ground at {r['t_land_s']:.3f} s: dead "
                f"{r['dead_before_ground_s']:.3f} s before it lands. Feeder {r['state_after']}.")
    if r["kind"] == "fault":
        return (f"{k}: " + (f"tripped, breaker open {r['open_s']:.3f} s" if r["open_s"] is not None
                            else "no trip") + f". Feeder {r['state_after']}.")
    return f"{k}: " + ("no trip (correct)" if r["open_s"] is None else f"TRIPPED at {r['open_s']:.3f} s") + \
        f". Feeder {r['state_after']}."


# ---------------------------------------------------------------- local stack

def local_stack(R: Run, etc: str, meta: dict, port: int) -> None:
    n = str(len(meta["slots"]))
    R.start("lockoutd", [f"{BIN_QNX}/lockoutd", "--if", "v1", "--feeders", n, "--lock", R.lock, "--crew",
                         os.path.join(etc, "crew.txt"), "--status", os.path.join(R.tmp, "lk_status.json")],
            "lockoutd.log")
    R.wait_for(lambda: R.status(quiet=True) is not None, 5, "lockoutd up")
    fe = os.path.join(etc, "farend.conf")
    events, labels = os.path.join(R.tmp, "events"), os.path.join(R.tmp, "labels.json")
    spans = []
    for s in meta["slots"]:
        spans += ["--spans", f"{s['feeder']}:{os.path.join(etc, 'spans_F%d.txt' % s['feeder'])}"]
    R.start("samplerd", [f"{BIN_QNX}/samplerd", "--if", "v1", "--feeders", n], "samplerd.log")
    R.start("edged", [f"{BIN_QNX}/edged", "--conf", fe], "edged.log")
    R.start("linecheck", [f"{BIN_QNX}/linecheck", "--conf", fe], "linecheck.log")
    R.start("recorder", [f"{BIN_QNX}/recorder", "--feeders", n, "--out", events], "recorder.log")
    R.start("labeller", [f"{BIN_QNX}/labeller", "--feeders", n, "--out", labels, *spans], "labeller.log")
    R.start("crewd", [f"{BIN_QNX}/crewd", "--feeders", n, "--www", hmi_root(R.tmp), "--port", str(port),
                      "--events", events, "--labels", labels, "--site", os.path.join(etc, "site.json")], "crewd.log")
    for s in meta["slots"]:
        R.start(f"feederd{s['feeder']}", [f"{BIN_QNX}/feederd", "--feeder", str(s["feeder"]), "--conf",
                                          os.path.join(etc, "feeders.conf")], f"feederd{s['feeder']}.log")


def _pipe(a: socket.socket, b: socket.socket) -> None:
    """Copy one direction of a bridged connection until either side closes."""
    try:
        while True:
            d = a.recv(65536)
            if not d:
                break
            b.sendall(d)
    except OSError:
        pass
    for x in (a, b):
        try:
            x.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass


def bridge(listener: socket.socket, connect) -> None:
    """Accept on listener; join each connection to a new one from connect(), both ways, one thread each."""
    while True:
        try:
            c, _ = listener.accept()
        except OSError:
            return
        try:
            u = connect()
        except OSError:
            c.close()
            continue
        for a, b in ((c, u), (u, c)):
            threading.Thread(target=_pipe, args=(a, b), daemon=True).start()


def inner_local(out: str, stay_sock: str | None = None) -> int:
    subprocess.run("ip link set lo up && ip link add v0 type veth peer name v1 && ip link set v0 up "
                   "&& ip link set v1 up", shell=True, check=True)
    tmp = tempfile.mkdtemp(prefix="midair-demo-")
    etc = os.path.join(tmp, "etc")
    meta = prepare(etc)
    R = Run(tmp)
    port = 8080
    broken = None
    try:
        local_stack(R, etc, meta, port)
        T = Target("127.0.0.1", port, "v0", sudo=False)
        res = drive(T, meta, tmp)
        res["platform"] = "host"
        write(out, res)
        if stay_sock:
            # the wire stays broken (the far-end probes answer as after the break) and the control room is
            # served on a unix socket file, which the parent carries to the host's own loopback
            broken = subprocess.Popen(T.svpub(os.path.join(etc, "demo.mdw"), os.path.join(tmp, "broken.jsonl"),
                                              "--loop", "--duration", "86400", "--broken"),
                                      stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
            ls = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            ls.bind(stay_sock)
            ls.listen(64)
            stop = threading.Event()
            signal.signal(signal.SIGTERM, lambda *_: stop.set())
            threading.Thread(target=bridge, args=(ls, lambda: socket.create_connection(("127.0.0.1", port))),
                             daemon=True).start()
            print("STAY-READY", flush=True)
            try:
                stop.wait()
            except KeyboardInterrupt:
                pass
            ls.close()
    finally:
        if broken:
            broken.terminate()
            broken.wait(timeout=10)
        R.stop_all()
    shutil.rmtree(tmp, ignore_errors=True)
    return 0


def stay_local(out: str, port: int) -> int:
    """--local --stay: run the demo, then keep the relay running and open its control room on the host."""
    sockdir = tempfile.mkdtemp(prefix="midair-hmi-")
    sock = os.path.join(sockdir, "hmi.sock")
    lt = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    lt.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        lt.bind(("127.0.0.1", port))
    except OSError as e:
        print(f"demo: cannot listen on 127.0.0.1:{port} ({e.strerror}); give another --port", file=sys.stderr)
        return 1
    lt.listen(64)
    p = subprocess.Popen(["unshare", "-rn", sys.executable, "-m", "host.eval.demo", "--inner", "--out", out,
                          "--stay-sock", sock], cwd=ROOT, stdout=subprocess.PIPE, text=True, bufsize=1)
    assert p.stdout is not None
    for line in p.stdout:
        if line.strip() == "STAY-READY":
            break
        print(line, end="", flush=True)
    if p.poll() is not None:
        return p.returncode or 1

    def to_inner() -> socket.socket:
        u = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        u.connect(sock)
        return u

    threading.Thread(target=bridge, args=(lt, to_inner), daemon=True).start()

    def on_term(*_):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, on_term)
    print(f"\nThe relay keeps running with F1's wire still broken. Control room: http://127.0.0.1:{port}/\n"
          "Try to close F1 on its Lockout screen as two crew members (the demo's crew, from host/eval/target_conf.py: "
          + " and ".join(f"{c} PIN {pin}" for c, pin in target_conf.CREW) + "): the line check refuses.\n"
          "Press Ctrl-C to stop every process.", flush=True)
    try:
        p.wait()
    except KeyboardInterrupt:
        p.send_signal(signal.SIGTERM)
        p.wait(timeout=30)
    lt.close()
    shutil.rmtree(sockdir, ignore_errors=True)
    return 0


def write(out: str, res: dict) -> None:
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "w") as fh:
        json.dump(res, fh, indent=1)
        fh.write("\n")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="MIDAIR demo: a falling wire, tripped before it lands.")
    ap.add_argument("--local", action="store_true", help="run the host build in a network namespace")
    ap.add_argument("--target", help="IP of a booted MIDAIR image")
    ap.add_argument("--if", dest="iface", help="host interface on the target's station bus")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--sudo", action="store_true", help="run svpub under sudo -n (raw sockets)")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "demo", "demo.json"))
    ap.add_argument("--stay", action="store_true",
                    help="--local: keep the relay running after the timeline and serve its control room on "
                         "127.0.0.1:PORT of this machine until Ctrl-C")
    ap.add_argument("--inner", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("--stay-sock", help=argparse.SUPPRESS)
    a = ap.parse_args(argv)
    a.out = os.path.abspath(a.out)
    if a.inner:
        return inner_local(a.out, a.stay_sock)
    if a.local and a.stay:
        return stay_local(a.out, a.port)
    if a.local:
        return subprocess.run(["unshare", "-rn", sys.executable, "-m", "host.eval.demo", "--inner", "--out", a.out],
                              cwd=ROOT, timeout=300).returncode
    if not (a.target and a.iface):
        ap.error("give --local, or --target IP and --if IFACE")
    work = tempfile.mkdtemp(prefix="midair-demo-")
    meta = prepare(os.path.join(work, "etc"))
    res = drive(Target(a.target, a.port, a.iface, a.sudo), meta, work)
    res.update(platform="target", target=a.target, work=work)
    write(a.out, res)
    return 0


if __name__ == "__main__":
    sys.exit(main())
