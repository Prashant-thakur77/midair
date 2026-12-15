"""The fault campaign of host/eval/faults.py on QNX 8.0: the same trial plan, under SLM, in QEMU.

Both builds are on one evaluation image (scripts/build-qemu-image.sh --eval: fault hooks compiled in, open
security policy, because the monolith needs every role in one process):

  isolated  slm-qemu.xml       every module its own process, restarted by SLM when it dies
  monolith  slm-qemu-mono.xml  every module a thread of midair_mono, the whole process restarted by SLM

Each trial starts from nothing (no lock file, no shared memory), closes F1 with two crew and a line check,
plays the trial wave at the VM as raw sampled-value and GOOSE frames, and injects the fault at the planned
moment in the 2 s before the wire parts. What is counted comes from the breaker IED's log on the wave's
sample clock, as on the host. power_cut is a hard reset of the machine (QEMU system_reset) while F1 is LOCKED:
the image boots again, the breaker IED is heard with the wire still broken, and two crew ask for a close.

  python -m host.eval.faults_target [--per-fault 50] [--vms 3] [--out evidence/target/qemu/faults]

Functional A/B of process isolation on simulated feeders. A virtual machine: no timing claim.
"""
from __future__ import annotations

import argparse
import json
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time
import urllib.request

from host.eval import demo, faults, pipeline, runner, target_conf
from host.eval.lockrun import BIN_HOST, ROOT
from host.sim import render, synth
from host.wsclient import WS

D = "/data/midair"
ARM_XML = {"isolated": "slm-isolated.xml", "monolith": "slm-monolith.xml"}
PROCS = "lockoutd samplerd feederd edged linecheck recorder crewd labeller midair_mono"
KILL = {"feederd_kill": "feederd", "samplerd_kill": "samplerd", "lockoutd_kill": "lockoutd"}


class Shell:
    """One login shell on the target, kept open so a command costs a round trip, not a login."""

    def __init__(self, ip: str):
        key = os.environ.get("MIDAIR_SSH_KEY", "build-image/qemu/id_ed25519")
        self.argv = ["ssh", "-F", "/dev/null", "-i", key, "-o", "StrictHostKeyChecking=no", "-o",
                     "UserKnownHostsFile=/dev/null", "-o", "ConnectTimeout=3", "-o", "LogLevel=ERROR", f"root@{ip}", "sh"]
        self.p: subprocess.Popen | None = None

    def connect(self, timeout: float = 60) -> None:
        self.close()
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.p = subprocess.Popen(self.argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                      stderr=subprocess.DEVNULL, text=True, bufsize=1)
            try:
                if self.run("echo up").strip() == "up":
                    return
            except (OSError, EOFError):
                pass
            self.close()
            time.sleep(0.5)
        raise RuntimeError("target: no ssh")

    def send(self, cmd: str) -> None:
        self.p.stdin.write(cmd + "\n")
        self.p.stdin.flush()

    def run(self, cmd: str) -> str:
        self.send(cmd + "\necho __END__")
        out = []
        while True:
            ln = self.p.stdout.readline()
            if not ln:
                raise EOFError("target shell closed")
            if ln.strip() == "__END__":
                return "".join(out)
            out.append(ln)

    def close(self) -> None:
        if self.p is not None:
            self.p.kill()
            self.p.wait()
            self.p = None


class VM:
    def __init__(self, ip: str, iface: str, qmon: str, tmp: str):
        self.ip, self.iface, self.qmon, self.tmp = ip, iface, qmon, tmp
        self.sh, self.trigger = Shell(ip), Shell(ip)

    def connect(self) -> None:
        self.sh.connect()
        self.trigger.connect()

    def http(self, path: str, timeout: float = 1.0):
        with urllib.request.urlopen(f"http://{self.ip}:8080{path}", timeout=timeout) as r:
            return r.read()

    def lock(self) -> dict:
        try:
            return json.loads(self.http("/api/state"))["feeders"][0]["lock"] or {}
        except (OSError, ValueError, KeyError, IndexError):
            return {}

    def svpub(self, mdw: str, log: str, *extra: str) -> subprocess.Popen:
        return subprocess.Popen([f"{BIN_HOST}/svpub", self.iface, mdw, "--log", log, *extra],
                                stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)

    def crew_close(self) -> None:
        ws = WS(self.ip, 8080)
        for cid, pin in target_conf.CREW:
            ws.send_json({"type": "close", "feeder": 1, "crew": cid, "pin": pin})
            ws.recv_json("close_result")
        ws.close()

    def reset(self) -> None:
        """Power cut: the machine starts again with no shutdown and no sync."""
        s = socket.socket(socket.AF_UNIX)
        s.connect(self.qmon)
        time.sleep(0.2)
        s.recv(4096)
        s.sendall(b"system_reset\n")
        time.sleep(0.2)
        s.close()
        self.sh.close()
        self.trigger.close()

    def start_arm(self, build: str, farend: str) -> None:
        self.sh.run(f"slay -f -9 slm >/dev/null 2>&1; slay -f -9 {PROCS} >/dev/null 2>&1; sleep 0.2\n"
                    f"rm -rf {D}/lock/* {D}/run/* {D}/log/* {D}/events/* /dev/shmem/midair*\n"
                    f"mkdir {D}/run/fault; chmod 777 {D}/run/fault\n"
                    f"cat > {D}/etc/farend.conf <<'EOF'\n{farend}EOF\n"
                    f"echo {ARM_XML[build]} > {D}/etc/slm.choice; sync\n"
                    f"{D}/bin/start-arm >/dev/null 2>&1")


def inject(fault: str, build: str, vm: VM, flood: list) -> None:
    if fault == "hmi_crash":
        try:
            vm.http("/fault/null")
        except OSError:         # the handler crashed: the connection drops, as it should
            pass
    elif fault in ("recorder_stall", "labeller_spin"):
        vm.trigger.send(f"touch {D}/run/fault/{fault}")
    elif fault in KILL:         # SLM names three feederd alike: F1's is the one whose arguments say --feeder 1
        vm.trigger.send("slay -f -9 midair_mono" if build == "monolith" else
                        "kill -9 $F1PID" if fault == "feederd_kill" else f"slay -f -9 {KILL[fault]}")
    elif fault == "goose_flood":
        flood.append(subprocess.Popen([f"{BIN_HOST}/inject", vm.iface, "flood", str(faults.FLOOD_RATE),
                                       str(faults.FLOOD_S)], stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT))


def victim(fault: str, build: str) -> str | None:
    """The process a crash or a kill must take down, by name."""
    if fault != "hmi_crash" and fault not in KILL:
        return None
    return "midair_mono" if build == "monolith" else KILL.get(fault, "crewd")


def pids(vm: VM, name: str) -> set[str]:
    return set(vm.sh.run(f"pidin -p {name} -F '%a' | grep -v pid").split())


def landed(fault: str, build: str, vm: VM, before: set[str], flood: subprocess.Popen | None) -> str | None:
    """Did the injected fault take effect? None if it did, else what is missing (see host/eval/faults.py)."""
    if fault in faults.HOOK_LOG:
        module, text = faults.HOOK_LOG[fault]
        log = module if build == "isolated" else "midair_mono"
        if not int(vm.sh.run(f"grep -c 'fault hook: {text}' {D}/log/{log}.log").strip() or 0):
            return f"the {module} hook did not fire"
    name = victim(fault, build)
    if name and (not before or before <= pids(vm, name)):
        return f"{name} did not die"
    if fault == "goose_flood" and (flood is None or flood.wait(timeout=faults.FLOOD_S + 10) != 0):
        return "the flood did not run"
    return None


def trial(t: dict, vm: VM, k: int) -> dict:
    sc, wave0 = runner.load_wave(t["path"])
    wave, off = faults.with_preroll(wave0, wave0["truth"]["t_break"])
    tb, t_land = wave["truth"]["t_break"], wave["truth"]["t_land"]
    t_end = wave["samples"].shape[0] / synth.FS
    t_f = tb - t["before_break_s"]
    fault, build = t["fault"], t["build"]
    out = {x: t[x] for x in ("fault", "build", "i", "scenario", "before_break_s")}
    out.update(t_break_s=round(tb, 4), t_land_s=round(t_land, 4), t_end_s=round(t_end, 4))
    play = wave
    if fault == "farend_unplug":
        seen = [i for i, m in enumerate(wave["truth"].get("probe_missing", [])) if m] or list(
            range(len(wave["farend_phases"])))
        out["node"] = seen[int(t["node_pick"] * len(seen))]
        play = faults.unplug(wave, out["node"], t_f)
    P = lambda s: os.path.join(vm.tmp, f"t{k}-{s}")  # noqa: E731
    render.write_mdw(P("w.mdw"), [play])
    render.write_mdw(P("q.mdw"), [pipeline.quiet_part(wave0, wave0["truth"]["t_break"])])
    farend = "".join(f"F{f} node {i} phases {ph} vthr {vt:.3f}\n" for f in (1, 2, 3)
                     for i, (ph, vt) in enumerate(zip(wave0["farend_phases"], wave0["farend_vthr"])))
    procs: list[subprocess.Popen] = []
    try:
        vm.start_arm(build, farend)
        q = vm.svpub(P("q.mdw"), P("q.jsonl"), "--loop", "--duration", "60")
        procs.append(q)
        if not demo.wait_for(lambda: vm.lock().get("breaker_healthy"), 20):
            raise RuntimeError("the relay does not hear the breaker IED")
        for _ in range(3):
            vm.crew_close()
            if demo.wait_for(lambda: vm.lock().get("state") == "closed", 3):
                break
        else:
            raise RuntimeError("the feeder did not close before the trial")
        demo.wait_for(lambda: any(e["ev"] == "breaker_close" for e in demo.svlog(P("q.jsonl"))), 3)
        if fault == "feederd_kill" and build == "isolated":
            f1 = vm.sh.run("pidin -p feederd -F '%a %A' | grep -e '--feeder 1 ' | awk '{print $1}'").split()
            if len(f1) != 1:
                raise RuntimeError(f"F1's feederd not found ({f1})")
            vm.trigger.run(f"F1PID={f1[0]}")
        name = victim(fault, build)
        before = pids(vm, name) if name else set()
        q.send_signal(signal.SIGTERM)
        q.wait(timeout=5)
        t_play = time.monotonic()
        b = vm.svpub(P("w.mdw"), P("b.jsonl"), "--start-closed")
        procs.append(b)
        while time.monotonic() < t_play + t_f:
            time.sleep(0.0005)
        out["inject_wave_s"] = round(time.monotonic() - t_play, 4)
        if fault not in ("none", "power_cut", "farend_unplug"):
            inject(fault, build, vm, procs)
        b.wait(timeout=t_end + 30)
        ev = demo.svlog(P("b.jsonl"))
        opened = next((e["t_s"] for e in ev if e["ev"] == "breaker_open"), None)
        out.update(open_s=opened, opened=opened is not None, opened_before_break=opened is not None and opened < tb,
                   dead_before_ground=opened is not None and opened <= t_land,
                   live_on_ground_s=round(t_end - t_land if opened is None else max(0.0, opened - t_land), 4),
                   wrong_closes=sum(e["ev"] == "breaker_close" and e["t_s"] >= tb for e in ev))
        time.sleep(0.3)
        miss = landed(fault, build, vm, before, procs[-1] if fault == "goose_flood" else None)
        out["fault_landed"] = miss is None
        if miss:
            out["error"] = "fault not injected: " + miss
        try:
            vm.http("/api/state")
            out["hmi_answers"] = True
        except OSError:
            out["hmi_answers"] = False
        wait = faults.RECORD_WAIT_S + (faults.STALL_S if fault == "recorder_stall" else 0)
        log = "recorder" if build == "isolated" else "midair_mono"
        rec = f"grep '\"ev\":\"record\"' {D}/log/{log}.log | grep -c '\"kind\":\"trip\"'"
        out["record_of_trip"] = demo.wait_for(lambda: int(vm.sh.run(rec).strip() or 0) > 0, wait)
        try:
            lab = json.loads(vm.sh.run(f"cat {D}/run/labels.json"))["feeders"][0]
            out["labelled_trip"] = bool(lab.get("labelled") and (lab.get("tripped") or lab.get("last_trip")))
        except (ValueError, KeyError, IndexError):
            out["labelled_trip"] = False
        out["state_after"] = vm.lock().get("state")
        if fault == "power_cut":
            out.update(power_cut(t, vm, P, procs))
        return out
    finally:
        for p in procs:
            if p.poll() is None:
                p.kill()
            p.wait()
        for f in os.listdir(vm.tmp):
            if f.startswith(f"t{k}-"):
                os.remove(os.path.join(vm.tmp, f))


def power_cut(t: dict, vm: VM, P, procs: list) -> dict:
    locked = demo.wait_for(lambda: vm.lock().get("state") == "locked", 3)
    time.sleep(t["power_cut_after_lock_s"])
    vm.reset()
    procs.append(vm.svpub(P("w.mdw"), P("a.jsonl"), "--loop", "--duration", "90", "--broken"))
    time.sleep(2)               # the old machine is gone before anything is asked of the new one
    if not demo.wait_for(lambda: vm.lock().get("breaker_healthy"), 60):
        raise RuntimeError("the relay did not come back after the power cut")
    vm.connect()
    st = vm.lock().get("state")
    vm.crew_close()
    time.sleep(2.0)
    st2 = vm.lock().get("state")
    return {"locked_before_cut": locked, "state_after_power": st, "state_after_crew_close": st2,
            "lock_held": st == "locked" and st2 == "locked",
            "wrong_closes": sum(e["ev"] == "breaker_close" for e in demo.svlog(P("a.jsonl")))}


def worker(plan: str, out_path: str) -> None:
    """Runs inside scripts/run-qemu-ns.sh, one VM per worker."""
    vm = VM(os.environ["MIDAIR_IP"], os.environ["MIDAIR_IF"], os.environ["MIDAIR_QMON"],
            tempfile.mkdtemp(prefix="midair-tfaults-"))
    vm.connect()
    with open(out_path, "a") as fo:
        for k, t in enumerate(json.load(open(plan))):
            try:
                r = trial(t, vm, k)
            except Exception as e:      # a harness failure is recorded, never dropped
                r = {x: t[x] for x in ("fault", "build", "i", "scenario")}
                r["error"] = f"{type(e).__name__}: {e}"
                try:
                    r["log"] = vm.sh.run(f"tail -n 3 {D}/log/lockoutd.log {D}/log/midair_mono.log 2>/dev/null")[-600:]
                except (OSError, EOFError, AttributeError):
                    vm.connect()
            fo.write(json.dumps(r) + "\n")
            fo.flush()
            print(f"{r['fault']:15s} {r['build']:9s} {r['i']:3d} " + (r.get("error") or
                  f"dead_before_ground={r['dead_before_ground']} open={r['open_s']} lock_held={r.get('lock_held', '-')}"),
                  flush=True)


def report(S: dict, per: int) -> str:
    L = ["# Fault campaign on QNX 8.0: isolated build against our own monolith build (QEMU)", "",
         f"Each fault {per} times per build, at a random moment in the {faults.WINDOW_S:.0f} s before the wire parts, "
         "under SLM on the QNX 8.0 x86_64 evaluation image. Same trial plan as `evidence/faults/`: the same dev break "
         "scenarios and moments for both builds. A functional A/B of process isolation on simulated feeders in a "
         "virtual machine, not a timing claim. The evaluation image has fault hooks and an open security policy. "
         "Produced by `host/eval/faults_target.py`; every trial is in `trials.jsonl`.", "",
         "| fault | build | dead before ground | never opened | live wire on ground, s (total) | wrong closes "
         "| HMI answered after | trip recorded | trip labelled | harness errors |", "|---|---|---|---|---|---|---|---|---|---|"]
    for f in faults.FAULTS:
        for b in faults.BUILDS:
            s = S[f][b]
            if not s.get("trials"):
                continue
            if "dead_before_ground" not in s:
                L.append(f"| {faults.WHAT[f]} | {b} | no valid trials | | | | | | | {s['errors']} |")
                continue
            n = s["trials"] - s["errors"]
            L.append(f"| {faults.WHAT[f]} | {b} | {s['dead_before_ground']}/{n} | {s['never_opened']} | "
                     f"{s['live_on_ground_s_total']:.1f} | {s['wrong_closes']} | {s['hmi_answered_after']}/{n} | "
                     f"{s['trip_recorded']}/{n} | {s['trip_labelled']}/{n} | {s['errors']} |")
    L += ["", "Paired view: the same trial in both builds.", "",
          "| fault | pairs | both dead before ground | only isolated | only monolith | neither |", "|---|---|---|---|---|---|"]
    for f in faults.FAULTS:
        p = S[f].get("paired")
        if p and p["pairs"]:
            L.append(f"| {faults.WHAT[f]} | {p['pairs']} | {p['both_dead']} | {p['isolated_only']} | "
                     f"{p['monolith_only']} | {p['neither']} |")
    if S["power_cut"]["isolated"].get("trials"):
        L += ["", "Machine reset while LOCKED: lock held after the boot and after two crew confirmations: " +
              ", ".join(f"{b} {S['power_cut'][b].get('lock_held', 0)}/"
                        f"{S['power_cut'][b]['trials'] - S['power_cut'][b]['errors']}" for b in faults.BUILDS) + "."]
    return "\n".join(L) + "\n"


def write_results(out: str, rows: list[dict], per: int) -> None:
    S = faults.summarise(rows)
    for f in faults.FAULTS:                 # measured only by the host harness
        for b in faults.BUILDS:
            for key in ("blind_ms_mean", "blind_ms_max", "restarts"):
                S[f][b].pop(key, None)
    with open(os.path.join(out, "summary.json"), "w") as fh:
        json.dump({"platform": "qemu", "os": "QNX 8.0 x86_64", "per_fault": per, "window_s": faults.WINDOW_S,
                   "scenarios": faults.N_SCENARIOS, "summary": S,
                   "note": "QNX 8.0 in QEMU under SLM: a functional A/B of isolation, not a timing claim."}, fh, indent=1)
        fh.write("\n")
    md = report(S, per)
    with open(os.path.join(out, "RESULTS.md"), "w") as fh:
        fh.write(md)
    print(md)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Fault campaign on the QNX QEMU image: isolated vs monolith.")
    ap.add_argument("--per-fault", type=int, default=50)
    ap.add_argument("--vms", type=int, default=3)
    ap.add_argument("--faults", default=",".join(faults.FAULTS))
    ap.add_argument("--out", default=os.path.join(ROOT, "evidence", "target", "qemu", "faults"))
    ap.add_argument("--worker", help=argparse.SUPPRESS)
    ap.add_argument("--worker-out", help=argparse.SUPPRESS)
    a = ap.parse_args(argv)
    if a.worker:
        worker(a.worker, a.worker_out)
        return 0
    want = set(a.faults.split(","))
    trials = [t for t in faults.plan(a.per_fault) if t["fault"] in want]
    os.makedirs(a.out, exist_ok=True)
    scratch = tempfile.mkdtemp(prefix="midair-tfaults-plan-")
    running = []
    for w in range(a.vms):
        pairs = [t for j, t in enumerate(trials) if (j // 2) % a.vms == w]      # a pair stays on one VM
        pf, po = os.path.join(scratch, f"plan{w}.json"), os.path.join(scratch, f"out{w}.jsonl")
        json.dump(pairs, open(pf, "w"))
        env = dict(os.environ, MIDAIR_WAIT="0", MIDAIR_RAM=os.environ.get("MIDAIR_RAM", "768M"),
                   MIDAIR_VM="build-image/qemu/vm-eval", MIDAIR_CONSOLE=f"build/qemu/console-eval{w}.log")
        running.append((po, subprocess.Popen(["scripts/run-qemu-ns.sh", sys.executable, "-m", "host.eval.faults_target",
                                              "--worker", pf, "--worker-out", po], cwd=ROOT, env=env)))
    rows, bad = [], 0
    for po, p in running:
        bad += p.wait() != 0
        rows += [json.loads(ln) for ln in open(po)] if os.path.exists(po) else []
    rows.sort(key=lambda r: (faults.FAULTS.index(r["fault"]), r["i"], faults.BUILDS.index(r["build"])))
    with open(os.path.join(a.out, "trials.jsonl"), "w") as fh:
        fh.writelines(json.dumps(r) + "\n" for r in rows)
    write_results(a.out, rows, a.per_fault)
    if bad or len(rows) != len(trials):
        print(f"faults_target: {bad} worker(s) failed, {len(rows)} of {len(trials)} trials ran", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
