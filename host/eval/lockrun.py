"""The lockout, end to end on the host: real processes, real frames.

Inside an unprivileged network namespace: svpub plays a fault on one end of a
veth pair and stands in for the breaker IED; samplerd, feederd and lockoutd
run on the other end. The run walks the life of a lock:

  boot with no lock file      -> every feeder LOCKED, hardwired trip line high
  two crew + line-check PASS  -> CLOSED, trip line low, GOOSE close permit
  commands from wrong roles   -> refused
  fault on the line           -> feederd trips, lockoutd persists, GOOSE TRIP
                                 reaches the breaker IED, breaker opens
  feederd killed (-9)         -> feeder BLIND, close refused
  lockoutd killed (-9), restarted -> still LOCKED with the same cause
  both lock-file copies corrupted -> LOCKED (unknown is locked)
  fire season, relay dies     -> a closed feeder trips and locks
  lockoutd down when the fault comes -> feederd holds the trip and resends
                                 it; lockoutd back, the breaker opens

Every check is written to evidence/lockout/host_e2e.json with what was seen.
Usage: python -m host.eval.lockrun [--out evidence/lockout]
Platform: host (Linux development machine), functional only: no timing claim.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time

from host.eval import runner, settings
from host.sim import render

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BIN_HOST = os.path.join(ROOT, "build", "host")
BIN_QNX = os.path.join(ROOT, "build", "qnx")
SCENARIO = "dev-ieee13-fault_main-00006"
CREW = [(11, "4821"), (22, "7350")]


def drop_shm(prefix: str) -> None:
    """The shared-memory tables a run left in /dev/shm (the host build names them <prefix>_<name>)."""
    try:
        names = os.listdir("/dev/shm")
    except OSError:
        return
    for n in names:
        if n.startswith(prefix + "_"):
            try:
                os.remove(os.path.join("/dev/shm", n))
            except OSError:
                pass


class Run:
    def __init__(self, tmp: str):
        self.tmp = tmp
        self.run_dir = os.path.join(tmp, "run")
        os.makedirs(self.run_dir, exist_ok=True)
        self.env = dict(os.environ, MIDAIR_RUN=self.run_dir, MIDAIR_SHM=f"lk{os.getpid()}")
        self.checks: list[dict] = []
        self.procs: dict[str, subprocess.Popen] = {}
        self.lock = os.path.join(tmp, "lock.bin")
        self.crew = os.path.join(tmp, "crew.txt")
        self.n_lockoutd = 0

    # -- processes
    def start(self, name: str, argv: list[str], log: str) -> subprocess.Popen:
        fh = open(os.path.join(self.tmp, log), "w")
        p = subprocess.Popen(argv, stdout=fh, stderr=subprocess.STDOUT, env=self.env)
        self.procs[name] = p
        return p

    def kill(self, name: str, sig=signal.SIGKILL):
        p = self.procs.pop(name, None)
        if p and p.poll() is None:
            p.send_signal(sig)
            p.wait(timeout=10)

    def stop_all(self):
        for name in list(self.procs):
            self.kill(name, signal.SIGTERM)
        drop_shm(self.env["MIDAIR_SHM"])

    def lockoutd(self, *extra: str) -> None:
        self.n_lockoutd += 1
        self.start("lockoutd", [f"{BIN_QNX}/lockoutd", "--if", "v1", "--feeders", "1", "--lock", self.lock,
                                "--crew", self.crew, "--status", os.path.join(self.tmp, "lk_status.json"), *extra],
                   f"lockoutd{self.n_lockoutd}.log")
        # wait for an answer, not the socket file: a lockoutd killed with -9 leaves its socket behind
        self.wait_for(lambda: self.status(quiet=True) is not None, 5, "lockoutd up")

    # -- observations
    def bkr(self, *args: str) -> dict:
        r = subprocess.run([f"{BIN_QNX}/bkrctl", *args], capture_output=True, text=True, env=self.env, timeout=10)
        try:
            return json.loads(r.stdout.strip().splitlines()[-1])
        except (IndexError, json.JSONDecodeError):
            return {"result": None, "raw": r.stdout + r.stderr}

    def status(self, quiet=False) -> dict | None:
        r = self.bkr("status", "1")
        return r if "state" in r and "cause" in r else None

    def gpio(self) -> int | None:
        try:
            return int(open(os.path.join(self.run_dir, "gpio_F1")).read().strip())
        except (OSError, ValueError):
            return None

    def log_events(self, log: str) -> list[dict]:
        out = []
        try:
            for ln in open(os.path.join(self.tmp, log)):
                ln = ln.strip()
                if ln.startswith("{"):
                    try:
                        out.append(json.loads(ln))
                    except json.JSONDecodeError:
                        pass
        except OSError:
            pass
        return out

    def wait_for(self, cond, timeout: float, what: str) -> bool:
        t_end = time.monotonic() + timeout
        while time.monotonic() < t_end:
            if cond():
                return True
            time.sleep(0.02)
        return False

    def check(self, name: str, ok: bool, **seen) -> bool:
        self.checks.append({"check": name, "pass": bool(ok), "seen": seen})
        print(("PASS " if ok else "FAIL ") + name, flush=True)
        return ok


def inner(out_dir: str) -> dict:
    subprocess.run("ip link add v0 type veth peer name v1 && ip link set v0 up && ip link set v1 up",
                   shell=True, check=True)
    tmp = tempfile.mkdtemp(prefix="midair-lockrun-")
    R = Run(tmp)
    try:
        res = walk(R, out_dir)
    finally:
        R.stop_all()
    if res["passed"] == res["total"]:      # keep the logs only when something failed
        shutil.rmtree(tmp, ignore_errors=True)
    return res


def walk(R: Run, out_dir: str) -> dict:
    tmp = R.tmp
    path = [p for p in runner.split_paths("dev") if SCENARIO in p][0]
    sc = json.load(open(path))
    wave = runner.load_wave(path)[1]
    mdw = os.path.join(tmp, "fault.mdw")
    render.write_mdw(mdw, [wave])
    conf = os.path.join(tmp, "f1.conf")
    with open(conf, "w") as fh:
        fh.write(settings.to_conf(settings.settings_for(sc["feeder"], "full"), "lockrun feeder 1"))
    with open(R.crew, "w") as fh:
        for cid, pin in CREW:
            fh.write(subprocess.run([f"{BIN_QNX}/bkrctl", "pinhash", str(cid), pin], capture_output=True,
                                    text=True, check=True).stdout)

    # 1. boot with no lock file
    R.lockoutd()
    st = R.status()
    R.check("boot without lock file: LOCKED, cause boot-unknown", st and st["state"] == 2 and st["cause"] == 100,
            status=st)
    R.check("boot: hardwired trip line asserted", R.gpio() == 1, gpio=R.gpio())

    # 2. relay up, crew close with line check
    R.start("samplerd", [f"{BIN_QNX}/samplerd", "--if", "v1", "--feeders", "1"], "samplerd.log")
    R.start("feederd", [f"{BIN_QNX}/feederd", "--feeder", "1", "--conf", conf], "feederd.log")
    R.wait_for(lambda: any(e.get("ev") == "feederd_connected" for e in R.log_events("lockoutd1.log")), 5, "feederd")
    a = R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    a2 = R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    R.check("close: one crew member twice is still one confirmation", a["reason"] == "tokens" and
            a2["reason"] == "tokens", first=a, again=a2)
    bad = R.bkr("close", "1", str(CREW[1][0]), "0000")
    R.check("close: wrong PIN refused", bad["reason"] == "pin", reply=bad)
    nb = R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
    R.check("close: two crew but no breaker IED heard from yet -> refused, no line check asked",
            nb["reason"] == "breaker" and nb["state"] == 2, reply=nb)
    quiet = [p for p in runner.split_paths("dev") if "load_step" in p][0]
    qmdw = os.path.join(tmp, "quiet.mdw")
    render.write_mdw(qmdw, [runner.load_wave(quiet)[1]])
    sv1 = os.path.join(tmp, "svpub1.jsonl")
    R.start("svpub", [f"{BIN_HOST}/svpub", "v0", qmdw, "--loop", "--duration", "30", "--log", sv1], "svpub1.log")
    R.wait_for(lambda: (R.status() or {}).get("breaker_healthy") == 1, 5, "breaker IED")
    b = R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
    R.check("close: two crew, breaker IED healthy, no line check yet -> waits for the test",
            b["reason"] == "linecheck" and b["state"] == 3, reply=b)
    lc = R.bkr("linecheck", "1", "pass")
    st = R.status()
    R.check("line check PASS closes the feeder", lc["result"] == 0 and st["state"] == 0, linecheck=lc, status=st)
    R.check("closed: hardwired trip line released", R.gpio() == 0, gpio=R.gpio())
    R.wait_for(lambda: any('"breaker_close"' in ln for ln in open(sv1)), 3, "breaker close")
    moves = [json.loads(ln)["ev"] for ln in open(sv1) if '"breaker_' in ln]
    R.check("breaker IED: powers up open, stays open while locked, closed by the crew close",
            moves[:1] == ["breaker_close"], moves=moves)

    # 3. refusals by role
    r1 = R.bkr("--role", "crew", "trip", "1")
    r2 = R.bkr("--role", "observer", "close", "1", str(CREW[0][0]), CREW[0][1])
    r3 = R.bkr("--role", "crew", "linecheck", "1", "pass")
    r4 = R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    r5 = R.bkr("--role", "crew", "probe", "1", "on")
    r6 = R.bkr("probe", "1", "on")
    R.check("refuse: trip from a crew connection", r1["reason"] == "role", reply=r1)
    R.check("refuse: close from an observer connection", r2["reason"] == "role", reply=r2)
    R.check("refuse: line-check result from a crew connection", r3["reason"] == "role", reply=r3)
    R.check("refuse: close on a feeder that is already closed", r4["reason"] == "state", reply=r4)
    R.check("refuse: probe energise from a crew connection", r5["reason"] == "role", reply=r5)
    R.check("refuse: probe energise from linecheck when no close test is pending", r6["reason"] == "state",
            reply=r6)

    # 4. the fault: feederd trips, lockoutd persists and publishes, the breaker opens
    R.kill("svpub", signal.SIGTERM)
    svlog = os.path.join(tmp, "svpub.jsonl")
    subprocess.run([f"{BIN_HOST}/svpub", "v0", mdw, "--start-closed", "--log", svlog, "--stats", os.path.join(tmp, "svpub.json")],
                   check=True, timeout=60, env=R.env, stdout=subprocess.DEVNULL)
    R.wait_for(lambda: any(e.get("event") == "trip" for e in R.log_events("feederd.log")), 3, "trip")
    ftrip = [e for e in R.log_events("feederd.log") if e.get("event") == "trip"]
    ltrip = [e for e in R.log_events("lockoutd1.log") if e.get("ev") == "trip"]
    sv = [json.loads(ln) for ln in open(svlog)] if os.path.exists(svlog) else []
    rx = [e for e in sv if e["ev"] == "trip_rx"]
    opened = [e for e in sv if e["ev"] == "breaker_open"]
    st = R.status()
    R.check("fault: feederd trips and lockoutd accepts", bool(ftrip) and ftrip[0]["lockoutd"] == 0,
            feederd=ftrip[:1], lockoutd=ltrip[:1])
    R.check("fault: GOOSE TRIP reaches the breaker IED and the breaker opens", bool(rx) and bool(opened),
            trip_rx=rx[:1], breaker_open=opened[:1], fault_t_s=sc["events"][0]["t"])
    R.check("fault: feeder out of service (TRIPPED for overcurrent, LOCKED for a break) with the detector's cause",
            st["state"] in (1, 2) and st["cause"] == ltrip[0]["cause"], status=st)
    R.check("fault: hardwired trip line asserted", R.gpio() == 1, gpio=R.gpio())
    cause, state = st["cause"], st["state"]

    # 5. relay process dies
    R.kill("feederd")
    R.wait_for(lambda: (R.status() or {}).get("blind") == 1, 3, "blind")
    st = R.status()
    R.check("feederd killed: feeder BLIND within the wait", st["blind"] == 1, status=st)
    c1 = R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    c2 = R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
    R.check("BLIND: close refused even with two crew", c2["reason"] == "blind", first=c1, second=c2)

    # 6. lockoutd crashes and comes back
    R.kill("lockoutd")
    R.lockoutd()
    st = R.status()
    boot = [e for e in R.log_events("lockoutd2.log") if e.get("ev") == "boot"]
    R.check("lockoutd killed -9 and restarted: same state, same cause, trip counted once",
            st["state"] == state and st["cause"] == cause and st["trips"] == 1, status=st, boot=boot)
    R.check("restart: hardwired trip line asserted", R.gpio() == 1, gpio=R.gpio())

    # 7. both copies of the lock file damaged
    R.kill("lockoutd")
    data = bytearray(open(R.lock, "rb").read())
    for off in (100, 4096 + 100):
        if off < len(data):
            data[off] ^= 0xFF
    open(R.lock, "wb").write(bytes(data))
    R.lockoutd()
    st = R.status()
    boot = [e for e in R.log_events("lockoutd3.log") if e.get("ev") == "boot"]
    R.check("both lock-file copies corrupt: LOCKED, cause boot-unknown", st["state"] == 2 and st["cause"] == 100,
            status=st, boot=boot)

    # 8. fire season: a closed feeder whose relay dies is tripped. A quiet
    # scenario keeps the breaker IED alive (BKR fresh) so close and trip both
    # go through it.
    R.kill("lockoutd")
    os.remove(R.lock)
    R.lockoutd("--fire-season")
    sv2 = os.path.join(tmp, "svpub2.jsonl")
    R.start("svpub", [f"{BIN_HOST}/svpub", "v0", qmdw, "--loop", "--duration", "20", "--log", sv2], "svpub2.log")
    R.start("feederd", [f"{BIN_QNX}/feederd", "--feeder", "1", "--conf", conf], "feederd2.log")
    R.wait_for(lambda: any(e.get("ev") == "feederd_connected" for e in R.log_events("lockoutd4.log")), 5, "feederd")
    R.wait_for(lambda: (R.status() or {}).get("breaker_healthy") == 1, 5, "breaker IED")
    R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
    R.bkr("linecheck", "1", "pass")
    before = R.status()
    R.wait_for(lambda: any('"breaker_close"' in ln for ln in open(sv2)), 3, "breaker close")
    R.kill("feederd")
    R.wait_for(lambda: (R.status() or {}).get("state") == 2, 3, "fire trip")
    st = R.status()
    R.check("fire season: relay dies on a closed feeder -> LOCKED, cause blind",
            before["state"] == 0 and st["state"] == 2 and st["cause"] == 101, before=before, after=st)
    R.check("fire season: hardwired trip line asserted", R.gpio() == 1, gpio=R.gpio())
    R.wait_for(lambda: any('"breaker_open"' in ln for ln in open(sv2)), 3, "breaker reopen")
    moves = [json.loads(ln)["ev"] for ln in open(sv2) if '"breaker_' in ln]
    R.check("fire season: breaker IED saw close (crew), then open (relay died)",
            moves[:2] == ["breaker_close", "breaker_open"], moves=moves)
    R.kill("svpub", signal.SIGTERM)

    # 9. lockoutd is down at the moment the wire breaks: feederd must not drop
    # the trip. It holds it and resends until lockoutd is back.
    R.kill("feederd")
    R.kill("lockoutd")
    os.remove(R.lock)
    R.lockoutd()
    n9 = R.n_lockoutd
    sv3 = os.path.join(tmp, "svpub3.jsonl")
    R.start("svpub", [f"{BIN_HOST}/svpub", "v0", qmdw, "--loop", "--duration", "20", "--log", sv3], "svpub3.log")
    R.start("feederd", [f"{BIN_QNX}/feederd", "--feeder", "1", "--conf", conf], "feederd3.log")
    R.wait_for(lambda: any(e.get("ev") == "feederd_connected" for e in R.log_events(f"lockoutd{n9}.log")), 5, "feederd")
    R.wait_for(lambda: (R.status() or {}).get("breaker_healthy") == 1, 5, "breaker IED")
    R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
    R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
    R.bkr("linecheck", "1", "pass")
    before = R.status()
    R.kill("svpub", signal.SIGTERM)
    R.kill("lockoutd")
    sv4 = os.path.join(tmp, "svpub4.jsonl")
    R.start("svpub", [f"{BIN_HOST}/svpub", "v0", mdw, "--start-closed", "--log", sv4], "svpub4.log")
    R.wait_for(lambda: any(e.get("event") == "trip" for e in R.log_events("feederd3.log")), 5, "trip decided")
    held = [e for e in R.log_events("feederd3.log") if e.get("event") == "trip"]
    time.sleep(0.5)                     # lockoutd stays down a while: the trip waits in feederd
    R.lockoutd()
    R.wait_for(lambda: any(e.get("event") == "trip_resent" for e in R.log_events("feederd3.log")), 3, "resend")
    R.wait_for(lambda: os.path.exists(sv4) and any('"breaker_open"' in ln for ln in open(sv4)), 3, "breaker open")
    resent = [e for e in R.log_events("feederd3.log") if e.get("event") == "trip_resent"]
    st = R.status()
    opened = [json.loads(ln) for ln in open(sv4) if '"breaker_open"' in ln] if os.path.exists(sv4) else []
    R.check("lockoutd down when the wire breaks: feederd decides the trip and cannot deliver it",
            before["state"] == 0 and bool(held) and held[0]["lockoutd"] == -1000, before=before, trip=held[:1])
    R.check("lockoutd back: the held trip is resent and accepted, the breaker opens, the feeder out of service",
            bool(resent) and resent[0]["lockoutd"] >= 0 and resent[0]["held_ms"] >= 400 and bool(opened)
            and st["state"] in (1, 2) and st["cause"] == cause and st["trips"] == 1,
            resent=resent[:1], breaker_open=opened[:1], status=st)
    R.kill("svpub", signal.SIGTERM)

    res = {"platform": "host", "scenario": SCENARIO,
           "passed": sum(c["pass"] for c in R.checks), "total": len(R.checks), "checks": R.checks,
           "note": "Functional run of real processes on a Linux development host in a network namespace. "
                   "No timing claim."}
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, "host_e2e.json"), "w") as fh:
        json.dump(res, fh, indent=1)
        fh.write("\n")
    return res


def run(out_dir: str) -> dict:
    """Run the walk inside a fresh unprivileged network namespace."""
    subprocess.run(["unshare", "-rn", sys.executable, "-m", "host.eval.lockrun", "--inner", "--out", out_dir],
                   check=True, timeout=180, cwd=ROOT)
    return json.load(open(os.path.join(out_dir, "host_e2e.json")))


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "evidence", "lockout"))
    ap.add_argument("--inner", action="store_true")
    a = ap.parse_args(argv)
    r = inner(a.out) if a.inner else run(a.out)
    if not a.inner:   # the inner run printed each check as it was made
        print(f"{r['passed']}/{r['total']} checks passed")
    return 0 if r["passed"] == r["total"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
