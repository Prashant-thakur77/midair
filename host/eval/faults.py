"""Fault campaign (ARCHITECTURE §4): what process isolation buys, measured.

The same relay is run two ways, from the same sources and settings:

  isolated  every module its own process (the product), each restarted on its
            own when it dies, as SLM does on the target
  monolith  every module a thread of one process (build/qnx/midair_mono), the
            whole process restarted when it dies

Each trial closes the feeder the way a crew would, then plays a dev break
scenario onto it and injects one fault at a random moment in the 2 s before the
wire parts (a fault long before the break would be healed by the restart and
tell nothing). The same trials, with the same scenario, moment and parameters,
are run on both builds. Faults (ARCHITECTURE §4):

  hmi_crash       an HTTP handler in crewd dereferences NULL (fault hook)
  recorder_stall  the recorder's storage stops answering for 5 s (fault hook)
  labeller_spin   the labeller loops forever at its own priority (fault hook)
  feederd_kill    the process holding F1's relay gets SIGKILL
  samplerd_kill   the process holding samplerd gets SIGKILL
  lockoutd_kill   the process holding lockoutd gets SIGKILL
  power_cut       power is pulled while F1 is LOCKED after the break: every
                  process dies at once and starts again from nothing
  goose_flood     junk GOOSE-ethertype frames at 100k/s for 3 s on the station bus
  farend_unplug   the far-end node that would see the break stops reporting
  none            no fault: the control arm

Per trial, from the breaker IED's own log on the wave's sample clock: whether the
breaker opened before the modelled landing, live-wire-on-ground seconds
(landing to breaker open, or to the end of the recorded scenario if it never
opened: a lower bound), closes while the wire was down (wrong closes), and from
a 20 ms poll of feederd's status block and lockoutd: time with no working trip
path after the fault (blind ms). Also what still worked: the HMI answering,
the recorder's record of the trip, the labeller's label.

  python -m host.eval.faults [--per-fault 50] [--workers 6] [--out evidence/faults]

Platform: host (Linux development machine, not real-time), functional A/B only.
Writes evidence/faults/trials.jsonl, summary.json and RESULTS.md.
"""
from __future__ import annotations

import argparse
import json
import os
import random
import resource
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

import numpy as np

from host.eval import pipeline, runner, settings
from host.eval.lockrun import drop_shm, BIN_HOST, BIN_QNX, CREW, ROOT, Run
from host.sim import render, synth

FAULTS = ["none", "hmi_crash", "recorder_stall", "labeller_spin", "feederd_kill", "samplerd_kill", "lockoutd_kill",
          "power_cut", "goose_flood", "farend_unplug"]
BUILDS = ["isolated", "monolith"]
MODULES = ["lockoutd", "samplerd", "edged", "linecheck", "recorder", "labeller", "crewd", "feederd"]
WINDOW_S = 2.0          # the fault lands uniformly in the 2 s before the wire parts
N_SCENARIOS = 10        # dev break scenarios the trials draw from
FLOOD_RATE = 100000
FLOOD_S = 3
STALL_S = 5             # the recorder_stall hook blocks the writer this long (qnx/recorder/recorder.c)
RECORD_WAIT_S = 2       # a trip record may appear this long after the fault is over


# ---------------------------------------------------------------- the trials

def plan(per_fault: int, seed: int = 9) -> list[dict]:
    """The trial list: the same parameters for both builds (paired)."""
    paths = pipeline.pick(N_SCENARIOS)
    rng = random.Random(seed)
    trials = []
    for fault in FAULTS:
        for i in range(per_fault):
            p = paths[rng.randrange(len(paths))]
            t = {"fault": fault, "i": i, "scenario": os.path.basename(p)[:-5], "path": p,
                 "before_break_s": round(rng.uniform(0.0, WINDOW_S), 4),
                 "power_cut_after_lock_s": round(rng.uniform(0.0, 2.0), 4), "node_pick": rng.random()}
            for b in BUILDS:
                trials.append(dict(t, build=b))
    return trials


def no_core_dump() -> None:
    """A crashed process must be gone at once, as a killed one is. Where the host pipes core dumps to a crash
    reporter, the dead process is held for a second or more, and the restart would be timed against the reporter.
    A core limit of 1 byte makes the kernel skip the dump even when it is piped (core(5))."""
    resource.setrlimit(resource.RLIMIT_CORE, (1, 1))


class Stack:
    """The relay's modules, as processes or as one monolith, under an SLM stand-in that restarts what dies."""

    def __init__(self, R: Run, build: str, args: dict[str, list[str]], tag: str):
        self.R, self.build, self.args, self.tag = R, build, args, tag
        self.procs: dict[str, subprocess.Popen] = {}
        self.restarts: list[dict] = []
        self.stopping = False
        self.lock = threading.Lock()
        self.t = threading.Thread(target=self._supervise, daemon=True)

    def names(self) -> list[str]:
        return MODULES if self.build == "isolated" else ["mono"]

    def holder(self, module: str) -> str:
        return module if self.build == "isolated" else "mono"

    def log(self, module: str) -> str:
        return f"{self.tag}-{self.holder(module)}.log"

    def argv(self, name: str) -> list[str]:
        if name != "mono":
            return [f"{BIN_QNX}/{name}", *self.args[name]]
        out = [f"{BIN_QNX}/midair_mono"]
        for k, m in enumerate(MODULES):
            out += (["--"] if k else []) + [m, *self.args[m]]
        return out

    def _spawn(self, name: str):
        fh = open(os.path.join(self.R.tmp, f"{self.tag}-{name}.log"), "a")
        self.procs[name] = subprocess.Popen(self.argv(name), stdout=fh, stderr=subprocess.STDOUT, env=self.R.env,
                                            preexec_fn=no_core_dump)
        fh.close()

    def start(self):
        if self.build == "isolated":
            self._spawn("lockoutd")
            self.R.wait_for(lambda: self.R.status(quiet=True) is not None, 5, "lockoutd up")
            for m in MODULES[1:]:
                self._spawn(m)
        else:
            self._spawn("mono")
        self.t.start()

    def _supervise(self):
        while not self.stopping:
            with self.lock:
                for name, p in list(self.procs.items()):
                    if p.poll() is not None and not self.stopping:
                        self.restarts.append({"t": time.monotonic(), "name": name, "rc": p.returncode})
                        self._spawn(name)
            time.sleep(0.005)

    def pid(self, module: str) -> int:
        return self.procs[self.holder(module)].pid

    def kill_all(self, sig=signal.SIGKILL):
        with self.lock:
            for p in self.procs.values():
                if p.poll() is None:
                    p.send_signal(sig)
            for p in self.procs.values():
                try:
                    p.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    p.kill()

    def stop(self):
        self.stopping = True
        self.t.join(timeout=2)
        self.kill_all(signal.SIGTERM)


class Poll:
    """A working trip path, sampled every 20 ms: feederd fresh, out of warm-up, samples flowing,
    lockoutd answering, the feeder not blind."""

    def __init__(self, R: Run):
        self.R = R
        self.rows: list[tuple[float, bool]] = []
        self.stop_flag = False
        self.t = threading.Thread(target=self._run, daemon=True)

    def _run(self):
        last = None
        while not self.stop_flag:
            t = time.monotonic()
            ok = False
            try:
                r = subprocess.run([f"{BIN_QNX}/mdstat", "1"], capture_output=True, text=True, env=self.R.env,
                                   timeout=1)
                m = json.loads(r.stdout)
                s = self.R.status(quiet=True)
                flowing = last is not None and m.get("samples", 0) > last
                last = m.get("samples", 0)
                ok = (m.get("heartbeat_age_ms", 1e9) < 50 and m.get("state", 0) != 0 and flowing
                      and s is not None and s.get("blind") == 0)
            except (subprocess.TimeoutExpired, ValueError, OSError):
                ok = False
            self.rows.append((t, ok))
            time.sleep(max(0.0, 0.02 - (time.monotonic() - t)))

    def blind_ms(self, t0: float, t1: float) -> float:
        rows = [(t, ok) for t, ok in self.rows if t0 <= t <= t1]
        total = 0.0
        for (ta, oka), (tb, _) in zip(rows, rows[1:]):
            if not oka:
                total += tb - ta
        return round(total * 1000, 1)


def files_for(R: Run, sc: dict, wave: dict, tag: str, port: int) -> dict[str, list[str]]:
    conf = os.path.join(R.tmp, f"{tag}.conf")
    with open(conf, "w") as fh:
        fh.write(settings.to_conf(settings.settings_for(sc["feeder"], "full"), f"faults {tag}"))
    econf = os.path.join(R.tmp, f"{tag}-edged.conf")
    with open(econf, "w") as fh:
        for i, (ph, vt) in enumerate(zip(wave["farend_phases"], wave["farend_vthr"])):
            fh.write(f"F1 node {i} phases {ph} vthr {vt:.3f}\n")
    ev = os.path.join(R.tmp, f"{tag}-events")
    labels = os.path.join(R.tmp, f"{tag}-labels.json")
    spans = os.path.join(ROOT, "qnx", "labeller", "spans", sc["feeder"] + ".txt")
    return {
        "lockoutd": ["--if", "v1", "--feeders", "1", "--lock", R.lock, "--crew", R.crew,
                     "--status", os.path.join(R.tmp, f"{tag}-lk_status.json")],
        "samplerd": ["--if", "v1", "--feeders", "1"],
        "edged": ["--conf", econf],
        "linecheck": ["--conf", econf],
        "recorder": ["--feeders", "1", "--out", ev],
        "labeller": ["--feeders", "1", "--out", labels, "--spans", f"1:{spans}"],
        "crewd": ["--feeders", "1", "--www", pipeline.hmi_root(R.tmp), "--port", str(port), "--events", ev,
                  "--labels", labels],
        "feederd": ["--feeder", "1", "--conf", conf],
    }


HOOK_LOG = {"hmi_crash": ("crewd", "null dereference"), "recorder_stall": ("recorder", "storage stalled"),
            "labeller_spin": ("labeller", "infinite loop")}


def landed(fault: str, stk: Stack, R: Run, flood_txt: str) -> str | None:
    """Did the injected fault take effect? None if it did, else what is missing. A fault that never happened
    must not be counted as one that was survived."""
    died = [x["name"] for x in stk.restarts]
    if fault in HOOK_LOG:
        module, text = HOOK_LOG[fault]
        with open(os.path.join(R.tmp, stk.log(module)), errors="replace") as fh:
            if f"fault hook: {text}" not in fh.read():
                return f"the {module} hook did not fire"
    if fault == "hmi_crash" and stk.holder("crewd") not in died:
        return "crewd did not crash"
    if fault.endswith("_kill") and stk.holder(fault.split("_")[0]) not in died:
        return f"{fault.split('_')[0]} did not die"
    if fault == "goose_flood" and not flood_txt:
        return "the flood did not run"
    return None


def unplug(wave: dict, node: int, t_from: float) -> dict:
    w = dict(wave)
    w["vpres"] = [v for v in wave["vpres"] if not (v[1] == node and v[0] >= t_from)]
    return w


def close_feeder(R: Run, qmdw: str, tag: str) -> tuple[subprocess.Popen | None, bool]:
    """Quiet feeder looping, two crew confirmations, line check: CLOSED. Returns the quiet player."""
    sv = os.path.join(R.tmp, f"{tag}-quiet.jsonl")
    fh = open(os.path.join(R.tmp, f"{tag}-svq.log"), "w")
    q = subprocess.Popen([f"{BIN_HOST}/svpub", "v0", qmdw, "--loop", "--duration", "60", "--log", sv], stdout=fh,
                         stderr=subprocess.STDOUT, env=R.env)
    fh.close()
    R.wait_for(lambda: (R.status(quiet=True) or {}).get("breaker_healthy") == 1, 8, "breaker IED")
    ok = False
    for _ in range(3):
        R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
        R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
        if R.wait_for(lambda: (R.status(quiet=True) or {}).get("state") == 0, 3, "closed"):
            ok = True
            break
    R.wait_for(lambda: os.path.exists(sv) and any('"breaker_close"' in ln for ln in open(sv)), 3, "breaker close")
    return q, ok


def inject(fault: str, stk: Stack, R: Run, port: int, fault_dir: str, flood: list) -> None:
    if fault == "hmi_crash":
        try:
            urllib.request.urlopen(f"http://127.0.0.1:{port}/fault/null", timeout=1).read()
        except Exception:   # the handler crashed: the connection drops, as it should
            pass
    elif fault == "recorder_stall":
        open(os.path.join(fault_dir, "recorder_stall"), "w").close()
    elif fault == "labeller_spin":
        open(os.path.join(fault_dir, "labeller_spin"), "w").close()
    elif fault in ("feederd_kill", "samplerd_kill", "lockoutd_kill"):
        try:
            os.kill(stk.pid(fault.split("_")[0]), signal.SIGKILL)
        except (ProcessLookupError, KeyError):
            pass
    elif fault == "goose_flood":
        flood.append(subprocess.Popen([f"{BIN_HOST}/inject", "v0", "flood", str(FLOOD_RATE), str(FLOOD_S)],
                                      stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=R.env))


PREROLL_S = 2.5         # quiet stretch at the head of the trial wave: the fault always lands inside it or later


def with_preroll(wave: dict, tb: float) -> tuple[dict, float]:
    """The trial wave: whole quiet periods from before the break, then the scenario. One continuous stream,
    so the switch from the closing loop to the trial wave happens before any fault."""
    q = pipeline.quiet_part(wave, tb)
    n = q["samples"].shape[0]
    k = -(-int(PREROLL_S * synth.FS) // n)
    off = k * n / synth.FS
    samples = np.concatenate([q["samples"]] * k + [wave["samples"]], axis=0)
    vpres = [(ts + j * n / synth.FS, node, pr, rms) for j in range(k) for (ts, node, pr, rms) in q["vpres"]]
    vpres += [(ts + off, node, pr, rms) for (ts, node, pr, rms) in wave["vpres"]]
    truth = dict(wave["truth"], t_break=tb + off, t_land=wave["truth"]["t_land"] + off)
    return dict(wave, samples=samples, vpres=vpres, truth=truth), off


def trial(t: dict, R: Run, k: int) -> dict:
    sc, wave0 = runner.load_wave(t["path"])
    wave, off = with_preroll(wave0, wave0["truth"]["t_break"])
    tb = wave["truth"]["t_break"]
    t_land = wave["truth"]["t_land"]
    t_end = wave["samples"].shape[0] / synth.FS
    t_f = tb - t["before_break_s"]                         # the fault, on the trial wave's clock
    tag = f"t{k}"
    port = 9000 + (k % 500)
    fault = t["fault"]
    fault_dir = os.path.join(R.tmp, f"{tag}-fault")
    os.makedirs(fault_dir, exist_ok=True)
    R.env["MIDAIR_FAULT_DIR"] = fault_dir
    out = {k2: t[k2] for k2 in ("fault", "build", "i", "scenario", "before_break_s")}
    out.update(t_break_s=round(tb, 4), t_land_s=round(t_land, 4), t_end_s=round(t_end, 4), preroll_s=round(off, 4))

    play = wave
    if fault == "farend_unplug":
        seen = [i for i, m in enumerate(wave["truth"].get("probe_missing", [])) if m] or list(
            range(len(wave["farend_phases"])))
        node = seen[int(t["node_pick"] * len(seen))]
        play = unplug(wave, node, t_f)
        out["node"] = node
    mdw = os.path.join(R.tmp, f"{tag}.mdw")
    qmdw = os.path.join(R.tmp, f"{tag}-quiet.mdw")
    render.write_mdw(mdw, [play])
    render.write_mdw(qmdw, [pipeline.quiet_part(wave0, wave0["truth"]["t_break"])])
    if os.path.exists(R.lock):
        os.remove(R.lock)
    drop_shm(R.env["MIDAIR_SHM"])       # or the labeller would report the last trial's trip as this one's

    stk = Stack(R, t["build"], files_for(R, sc, wave0, tag, port), tag)
    poll = Poll(R)
    flood: list = []
    svlog = os.path.join(R.tmp, f"{tag}.jsonl")
    q = None
    try:
        stk.start()
        R.wait_for(lambda: R.status(quiet=True) is not None, 5, "lockoutd up")
        q, closed = close_feeder(R, qmdw, tag)
        out["closed_before"] = closed
        if not closed:
            out["error"] = "feeder did not close before the trial"
            return out
        q.send_signal(signal.SIGTERM)
        q.wait(timeout=5)
        q = None
        fh = open(os.path.join(R.tmp, f"{tag}-svb.log"), "w")
        t_play = time.monotonic()
        b = subprocess.Popen([f"{BIN_HOST}/svpub", "v0", mdw, "--start-closed", "--log", svlog], stdout=fh,
                             stderr=subprocess.STDOUT, env=R.env)
        fh.close()
        poll.t.start()
        t_inj = t_play + t_f
        while time.monotonic() < t_inj:
            time.sleep(0.0005)
        injected = time.monotonic()
        if fault not in ("none", "power_cut", "farend_unplug"):
            inject(fault, stk, R, port, fault_dir, flood)
        out["inject_wave_s"] = round(injected - t_play, 4)
        b.wait(timeout=t_end + 30)
        t_done = time.monotonic()
        out["blind_ms"] = poll.blind_ms(injected, t_done)
        sv = [json.loads(ln) for ln in open(svlog)] if os.path.exists(svlog) else []
        opened = [e for e in sv if e["ev"] == "breaker_open"]
        rx = [e for e in sv if e["ev"] == "trip_rx"]
        closes = [e for e in sv if e["ev"] == "breaker_close" and e["t_s"] >= tb]
        t_open = opened[0]["t_s"] if opened else None
        out.update(trip_rx_ms_after_break=rx[0].get("ms_after_break") if rx else None,
                   open_s=t_open, opened=t_open is not None, opened_before_break=t_open is not None and t_open < tb,
                   dead_before_ground=t_open is not None and t_open <= t_land,
                   wrong_closes=len(closes))
        if t_open is None:
            out["live_on_ground_s"] = round(t_end - t_land, 4)
            out["live_on_ground_lower_bound"] = True
        else:
            out["live_on_ground_s"] = round(max(0.0, t_open - t_land), 4)
        # what still worked after the fault
        R.wait_for(lambda: False, 0.3, "settle")
        out["hmi_answers"] = http_ok(port)
        # the trip record may be written late (a stalled disk): wait until RECORD_WAIT_S after the
        # fault's own effect is over, and report when it appeared on the wave clock
        rec_deadline = max(time.monotonic(), injected + (STALL_S if fault == "recorder_stall" else 0) + RECORD_WAIT_S)
        R.wait_for(lambda: any(e.get("ev") == "record" and e.get("kind") == "trip"
                               for e in R.log_events(stk.log("recorder"))), max(0.0, rec_deadline - time.monotonic()),
                   "trip record")
        out["record_of_trip"] = any(e.get("ev") == "record" and e.get("kind") == "trip"
                                    for e in R.log_events(stk.log("recorder")))
        if out["record_of_trip"]:
            out["record_seen_wave_s"] = round(time.monotonic() - t_play, 3)
        try:
            lab = json.load(open(os.path.join(R.tmp, f"{tag}-labels.json")))["feeders"][0]
            out["labelled_trip"] = bool(lab.get("labelled") and (lab.get("tripped") or (lab.get("last_trip") or {})))
        except (OSError, ValueError, KeyError, IndexError):
            out["labelled_trip"] = False
        st = R.status(quiet=True) or {}
        out["state_after"] = st.get("state")
        if flood:
            try:
                txt = flood[0].communicate(timeout=FLOOD_S + 5)[0]
                out["flood"] = txt.strip().splitlines()[-1] if txt.strip() else ""
            except subprocess.TimeoutExpired:
                flood[0].kill()
        if fault == "power_cut":
            out.update(power_cut(t, R, stk, wave, mdw, tag, poll))
        miss = landed(fault, stk, R, out.get("flood", ""))
        out["fault_landed"] = miss is None
        if miss:
            out["error"] = "fault not injected: " + miss
        out["restarts"] = [{"name": r["name"], "rc": r["rc"]} for r in stk.restarts]
        return out
    finally:
        poll.stop_flag = True
        if q is not None and q.poll() is None:
            q.kill()
        stk.stop()
        for p in flood:
            if p.poll() is None:
                p.kill()
        R.env.pop("MIDAIR_FAULT_DIR", None)


def power_cut(t: dict, R: Run, stk: Stack, wave: dict, mdw: str, tag: str, poll: Poll) -> dict:
    """While LOCKED after the break: every process dies at once, then everything starts from nothing,
    the breaker IED included. The lock must hold and nothing may close the broken feeder."""
    R.wait_for(lambda: (R.status(quiet=True) or {}).get("state") == 2, 3, "locked")
    locked_before = (R.status(quiet=True) or {}).get("state") == 2
    time.sleep(t["power_cut_after_lock_s"])
    stk.stopping = True
    stk.t.join(timeout=2)
    stk.kill_all(signal.SIGKILL)
    for f in os.listdir(R.run_dir):                       # volatile state is gone with the power
        try:
            os.remove(os.path.join(R.run_dir, f))
        except OSError:
            pass
    pre = R.env.get("MIDAIR_SHM", "midair") + "_"           # and so is shared memory (RAM)
    for f in os.listdir("/dev/shm") if os.path.isdir("/dev/shm") else []:
        if f.startswith(pre):
            try:
                os.remove(os.path.join("/dev/shm", f))
            except OSError:
                pass
    stk2 = Stack(R, stk.build, stk.args, tag + "b")
    sv = os.path.join(R.tmp, f"{tag}-after.jsonl")
    fh = open(os.path.join(R.tmp, f"{tag}-sva.log"), "w")
    p = subprocess.Popen([f"{BIN_HOST}/svpub", "v0", mdw, "--loop", "--duration", "20", "--log", sv, "--broken"],
                         stdout=fh, stderr=subprocess.STDOUT, env=R.env)
    fh.close()
    try:
        stk2.start()
        R.wait_for(lambda: R.status(quiet=True) is not None, 5, "lockoutd up")
        R.wait_for(lambda: (R.status(quiet=True) or {}).get("breaker_healthy") == 1, 5, "breaker IED")
        st = R.status(quiet=True) or {}
        R.bkr("close", "1", str(CREW[0][0]), CREW[0][1])
        R.bkr("close", "1", str(CREW[1][0]), CREW[1][1])
        R.wait_for(lambda: False, 2.0, "line check")
        st2 = R.status(quiet=True) or {}
        closes = [json.loads(ln) for ln in open(sv) if '"breaker_close"' in ln] if os.path.exists(sv) else []
        return {"locked_before_cut": locked_before, "state_after_power": st.get("state"),
                "state_after_crew_close": st2.get("state"), "lock_held": st.get("state") == 2 and st2.get("state") == 2,
                "wrong_closes": len(closes)}
    finally:
        stk2.stop()
        if p.poll() is None:
            p.kill()


def http_ok(port: int) -> bool:
    try:
        return urllib.request.urlopen(f"http://127.0.0.1:{port}/api/state", timeout=1).status == 200
    except Exception:
        return False


# ---------------------------------------------------------------- workers and the report

def trial_line(r: dict) -> str:
    """One line per finished trial, printed as it happens (the table comes at the end)."""
    head = f"{WHAT[r['fault']]}, {r['build']} build, trial {r['i'] + 1}: "
    if "error" in r:
        return head + "harness error: " + r["error"]
    if r.get("dead_before_ground"):
        what = "breaker open before the wire landed"
    elif r.get("opened"):
        what = f"breaker opened {r['live_on_ground_s']} s after the wire landed"
    else:
        what = f"breaker never opened (live wire on the ground at least {r['live_on_ground_s']} s)"
    return head + what + f"; longest blind poll {r.get('blind_ms', 0):.0f} ms"


def worker(trials: list[dict], out_path: str) -> None:
    subprocess.run("ip link set lo up && ip link add v0 type veth peer name v1 && ip link set v0 up && "
                   "ip link set v1 up", shell=True, check=True)
    tmp = tempfile.mkdtemp(prefix="midair-faults-")
    R = Run(tmp)
    with open(R.crew, "w") as fh:
        for cid, pin in CREW:
            fh.write(subprocess.run([f"{BIN_QNX}/bkrctl", "pinhash", str(cid), pin], capture_output=True,
                                    text=True, check=True).stdout)
    with open(out_path, "a") as fo:
        for k, t in enumerate(trials):
            try:
                r = trial(t, R, k)
            except Exception as e:      # a harness failure is recorded, never dropped
                r = {key: t[key] for key in ("fault", "build", "i", "scenario")}
                r["error"] = f"{type(e).__name__}: {e}"
            fo.write(json.dumps(r) + "\n")
            fo.flush()
            print(trial_line(r), flush=True)
            if "error" not in r and not os.environ.get("MIDAIR_FAULTS_KEEP"):
                drop_trial_files(R.tmp, f"t{k}")
    drop_shm(R.env["MIDAIR_SHM"])


def drop_trial_files(tmp: str, tag: str) -> None:
    """A finished trial's waves, logs and records: its row holds what was measured (about 3 MB a trial).
    Trials that errored keep theirs; MIDAIR_FAULTS_KEEP=1 keeps everything."""
    for name in os.listdir(tmp):
        if name.startswith((f"{tag}-", f"{tag}.", f"{tag}b-", f"{tag}b.")):
            path = os.path.join(tmp, name)
            if os.path.isdir(path):
                shutil.rmtree(path, ignore_errors=True)
            else:
                try:
                    os.remove(path)
                except OSError:
                    pass


def summarise(rows: list[dict]) -> dict:
    out = {}
    for f in FAULTS:
        out[f] = {}
        for b in BUILDS:
            rs = [r for r in rows if r["fault"] == f and r["build"] == b]
            ok = [r for r in rs if "error" not in r]
            n = len(ok)
            if not n:
                out[f][b] = {"trials": len(rs), "errors": len(rs)}
                continue
            lwog = [r["live_on_ground_s"] for r in ok]
            blind = [r.get("blind_ms", 0.0) for r in ok]
            s = {"trials": len(rs), "errors": len(rs) - n,
                 "dead_before_ground": sum(r["dead_before_ground"] for r in ok),
                 "never_opened": sum(not r["opened"] for r in ok),
                 "live_on_ground_s_total": round(sum(lwog), 3),
                 "live_on_ground_s_max": round(max(lwog), 3),
                 "blind_ms_mean": round(sum(blind) / n, 1), "blind_ms_max": round(max(blind), 1),
                 "wrong_closes": sum(r.get("wrong_closes", 0) for r in ok),
                 "hmi_answered_after": sum(bool(r.get("hmi_answers")) for r in ok),
                 "trip_recorded": sum(bool(r.get("record_of_trip")) for r in ok),
                 "trip_labelled": sum(bool(r.get("labelled_trip")) for r in ok),
                 "restarts": sum(len(r.get("restarts", [])) for r in ok)}
            if f == "power_cut":
                s["lock_held"] = sum(bool(r.get("lock_held")) for r in ok)
            out[f][b] = s
        out[f]["paired"] = paired(rows, f)
    return out


def paired(rows: list[dict], fault: str) -> dict:
    """The same trial (scenario, moment, node) in both builds: where do they differ?"""
    by = {}
    for r in rows:
        if r["fault"] == fault and "error" not in r:
            by.setdefault(r["i"], {})[r["build"]] = r
    both = [v for v in by.values() if all(b in v for b in BUILDS)]
    iso, mono = BUILDS
    p = {"pairs": len(both),
         "both_dead": sum(v[iso]["dead_before_ground"] and v[mono]["dead_before_ground"] for v in both),
         "isolated_only": sum(v[iso]["dead_before_ground"] and not v[mono]["dead_before_ground"] for v in both),
         "monolith_only": sum(v[mono]["dead_before_ground"] and not v[iso]["dead_before_ground"] for v in both),
         "neither": sum(not v[iso]["dead_before_ground"] and not v[mono]["dead_before_ground"] for v in both)}
    sc = {}
    for v in both:
        for b in BUILDS:
            k = v[b]["scenario"]
            sc.setdefault(k, [0, 0])
            sc[k][0] += 1
            sc[k][1] += bool(v[b]["dead_before_ground"])
    p["scenarios_never_dead"] = sorted(k for k, (n, d) in sc.items() if d == 0)
    return p


WHAT = {
    "none": "no fault (control)",
    "hmi_crash": "HMI handler null dereference",
    "recorder_stall": "recorder storage stalled 5 s",
    "labeller_spin": "labeller infinite loop",
    "feederd_kill": "F1 relay process killed",
    "samplerd_kill": "samplerd process killed",
    "lockoutd_kill": "lockoutd process killed",
    "power_cut": "power pulled while LOCKED",
    "goose_flood": "GOOSE flood, 100k frames/s for 3 s",
    "farend_unplug": "far-end node unplugged",
}


def report(summary: dict, per_fault: int) -> str:
    L = ["# Fault campaign: isolated build against our own monolith build (host)", "",
         f"Each fault {per_fault} times per build, at a random moment in the {WINDOW_S:.0f} s before the wire parts, "
         "on dev break scenarios. Same scenarios, moments and settings for both builds. Platform: Linux development "
         "host, not real-time: this is a functional A/B of process isolation, not a timing claim. "
         "Live wire on the ground is counted to the end of the recorded scenario when the breaker never opened "
         "(a lower bound). Produced by `host/eval/faults.py`; every trial is in `trials.jsonl`.", "",
         "| fault | build | dead before ground | never opened | live wire on ground, s (total) | blind ms (mean / max) "
         "| wrong closes | HMI answered after | trip recorded | trip labelled |",
         "|---|---|---|---|---|---|---|---|---|---|"]
    for f in FAULTS:
        for b in BUILDS:
            s = summary[f][b]
            if not s.get("trials"):     # a fault left out of this run (--faults)
                continue
            if "dead_before_ground" not in s:
                L.append(f"| {WHAT[f]} | {b} | no valid trials ({s['errors']} errors) | | | | | | | |")
                continue
            n = s["trials"] - s["errors"]
            L.append(f"| {WHAT[f]} | {b} | {s['dead_before_ground']}/{n} | {s['never_opened']} | "
                     f"{s['live_on_ground_s_total']:.1f} | {s['blind_ms_mean']:.0f} / {s['blind_ms_max']:.0f} | "
                     f"{s['wrong_closes']} | {s['hmi_answered_after']}/{n} | {s['trip_recorded']}/{n} | "
                     f"{s['trip_labelled']}/{n} |")
    L += ["", "Paired view: the same trial (scenario, fault moment, node) in both builds.", "",
          "| fault | pairs | both dead before ground | only isolated | only monolith | neither |",
          "|---|---|---|---|---|---|"]
    for f in FAULTS:
        p = summary[f].get("paired")
        if p and p["pairs"]:
            L.append(f"| {WHAT[f]} | {p['pairs']} | {p['both_dead']} | {p['isolated_only']} | "
                     f"{p['monolith_only']} | {p['neither']} |")
    fu = summary.get("farend_unplug", {}).get("paired")
    if fu and fu["pairs"]:
        L += ["", "Far-end node unplugged is a detection-coverage trial, not an isolation trial: a silent node "
              "is never read as a break (a lost radio link must not trip a feeder), so with the node that would "
              "see the break unplugged the relay has to decide from the other nodes and the station measurements, "
              "and it catches fewer breaks. The paired view shows "
              f"{fu['isolated_only'] + fu['monolith_only']} of {fu['pairs']} pairs where the two builds differ; "
              "the scenarios never caught in either build with the node unplugged: "
              + (", ".join(f"`{k}`" for k in fu["scenarios_never_dead"]) or "none") + "."]
    pc = summary["power_cut"]
    L += ["", "Power pulled while LOCKED: lock held after power came back and after two crew confirmations: "
          + ", ".join(f"{b} {pc[b].get('lock_held', 0)}/{pc[b]['trials'] - pc[b]['errors']}" for b in BUILDS) + ".",
          "", "Errors (trials where the harness itself failed, for example the feeder did not close before the trial) "
          "are counted in the table's trial totals and listed in `trials.jsonl`; they are not dropped.", ""]
    return "\n".join(L)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Fault campaign: isolated vs monolith (host).")
    ap.add_argument("--per-fault", type=int, default=50)
    ap.add_argument("--workers", type=int, default=6)
    ap.add_argument("--faults", default=",".join(FAULTS))
    ap.add_argument("--out", default=os.path.join(ROOT, "evidence", "faults"))
    ap.add_argument("--worker", default=None, help=argparse.SUPPRESS)
    ap.add_argument("--worker-out", default=None, help=argparse.SUPPRESS)
    ap.add_argument("--report-only", action="store_true",
                    help="rewrite summary.json and RESULTS.md from an existing trials.jsonl")
    a = ap.parse_args(argv)
    if a.report_only:
        rows = [json.loads(x) for x in open(os.path.join(a.out, "trials.jsonl"))]
        per = max(r["i"] for r in rows) + 1
        write_results(a.out, rows, per)
        return 0
    if a.worker:
        worker(json.load(open(a.worker)), a.worker_out)
        return 0
    want = set(a.faults.split(","))
    trials = [t for t in plan(a.per_fault) if t["fault"] in want]
    os.makedirs(a.out, exist_ok=True)
    scratch = tempfile.mkdtemp(prefix="midair-faults-plan-")
    procs = []
    for w in range(a.workers):
        part = trials[w::a.workers]
        if not part:
            continue
        pf = os.path.join(scratch, f"plan{w}.json")
        json.dump(part, open(pf, "w"))
        po = os.path.join(scratch, f"out{w}.jsonl")
        procs.append((po, subprocess.Popen(["unshare", "-rn", sys.executable, "-m", "host.eval.faults",
                                            "--worker", pf, "--worker-out", po], cwd=ROOT)))
    rows = []
    for po, p in procs:
        p.wait()
        if os.path.exists(po):
            rows += [json.loads(ln) for ln in open(po)]
    bad = [p.returncode for _, p in procs if p.returncode != 0]
    if bad:     # a worker that could not run leaves its trials out: stop rather than write a short table
        print(f"faults: {len(bad)} worker(s) failed (exit {bad}); each needs `unshare -rn` (unprivileged user "
              "namespaces) to give its trials a private network", file=sys.stderr)
        return 1
    rows.sort(key=lambda r: (FAULTS.index(r["fault"]), r["i"], BUILDS.index(r["build"])))
    with open(os.path.join(a.out, "trials.jsonl"), "w") as fh:
        for r in rows:
            fh.write(json.dumps(r) + "\n")
    write_results(a.out, rows, a.per_fault)
    return 0


def write_results(out_dir: str, rows: list[dict], per_fault: int) -> None:
    summary = summarise(rows)
    res = {"platform": "host", "per_fault": per_fault, "window_s": WINDOW_S, "scenarios": N_SCENARIOS,
           "flood": {"rate": FLOOD_RATE, "seconds": FLOOD_S}, "summary": summary,
           "note": "Linux development host, not real-time: a functional A/B of isolation, not a timing claim."}
    with open(os.path.join(out_dir, "summary.json"), "w") as fh:
        json.dump(res, fh, indent=1)
        fh.write("\n")
    md = report(summary, per_fault)
    with open(os.path.join(out_dir, "RESULTS.md"), "w") as fh:
        fh.write(md)
    print(md)


if __name__ == "__main__":
    raise SystemExit(main())
