"""Record a control-room session from the real relay, for the site's replay of the real HMI.

  python3 tools/record_hmi_session.py [--out build/hmi-session]

Runs every MIDAIR process (host build) in an unprivileged network namespace, as the host demo does,
and connects to crewd's WebSocket the way the HMI does (watching F1). While the demo plays (two crew
close every feeder, the line check passes, F1's wire breaks and is tripped, F2 has a fault, F3 a
load step) and after it (F1's wire stays broken, two crew ask to close it and the line check
refuses), it keeps every message crewd sends, with the time it arrived. It also keeps the event
records crewd serves and the demo's own progress lines as captions.

Writes <out>/session.json, <out>/site.json and <out>/events/<dir>/{event.json,record.cfg,record.dat}. The HMI's replay
build (hmi: npm run build:replay) plays the file as recorded. Development host, simulated feeder:
the milliseconds are functional, not a timing claim.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, ROOT)

from host.eval import target_conf  # noqa: E402
from host.eval.demo import Target, drive, local_stack, prepare  # noqa: E402
from host.eval.lockrun import Run  # noqa: E402
from host.wsclient import WS  # noqa: E402

WAVE_EVERY_S = 0.25      # waves are kept at most four times a second (crewd sends them faster)


def inner(out: str) -> int:
    subprocess.run("ip link set lo up && ip link add v0 type veth peer name v1 && ip link set v0 up "
                   "&& ip link set v1 up", shell=True, check=True)
    tmp = tempfile.mkdtemp(prefix="midair-session-")
    etc = os.path.join(tmp, "etc")
    meta = prepare(etc)
    R = Run(tmp)
    port = 8080
    msgs: list[list] = []
    caps: list[list] = []
    t0 = time.monotonic()
    stop = threading.Event()
    last_wave = [-1.0]

    def cap(text: str) -> None:
        text = text.strip()
        if text:
            caps.append([round(time.monotonic() - t0, 3), text])
            print(text, flush=True)

    broken = None
    try:
        local_stack(R, etc, meta, port)
        for _ in range(100):      # crewd opens its port a moment after it starts
            try:
                ws = WS("127.0.0.1", port)
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise RuntimeError("crewd never answered on its port")
        ws.send_json({"type": "watch", "feeder": 1})
        t0 = time.monotonic()

        def reader() -> None:
            while not stop.is_set():
                try:
                    op, data = ws.recv()
                except (OSError, ConnectionError):
                    return
                if op != 1:
                    continue
                t = round(time.monotonic() - t0, 3)
                m = json.loads(data)
                if m.get("type") == "wave":
                    if t - last_wave[0] < WAVE_EVERY_S:
                        continue
                    last_wave[0] = t
                msgs.append([t, m])

        th = threading.Thread(target=reader, daemon=True)
        th.start()
        cap("Every MIDAIR process is running. The feeders start open and locked: nothing is proven yet.")
        time.sleep(3.0)
        T = Target("127.0.0.1", port, "v0", sudo=False)
        drive(T, meta, tmp, say=cap)
        broken = subprocess.Popen(T.svpub(os.path.join(etc, "demo.mdw"), os.path.join(tmp, "broken.jsonl"),
                                          "--loop", "--duration", "600", "--broken"),
                                  stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
        cap("F1's wire stays broken: the far-end probes answer as they did after the break.")
        time.sleep(5.0)
        (c1, p1), (c2, p2) = target_conf.CREW[0], target_conf.CREW[1]
        cap(f"Crew member {c1} asks to close F1 from the Lockout screen.")
        ws.send_json({"type": "close", "feeder": 1, "crew": c1, "pin": p1})
        time.sleep(4.0)
        cap(f"Crew member {c2} confirms. lockoutd probes the line before it will close.")
        ws.send_json({"type": "close", "feeder": 1, "crew": c2, "pin": p2})
        time.sleep(8.0)
        # say what lockoutd decided, from the last state crewd sent
        st = next((m for _, m in reversed(msgs) if m.get("type") == "state"), {})
        lk = (st.get("feeders") or [{}])[0].get("lock") or {}
        if lk.get("state") == "locked" and lk.get("cause") == 102:
            cap("The line check refused: a phase is still missing at the far end. F1 stays locked.")
        else:
            cap(f"lockoutd's answer: F1 is {lk.get('state', 'unknown')} (cause {lk.get('cause')}).")
        time.sleep(4.0)
        stop.set()
        ws.close()
        th.join(timeout=2)
        # the site description crewd serves for this stack (the demo's feeders, not the HMI's default)
        try:
            body = urllib.request.urlopen(f"http://127.0.0.1:{port}/site.json", timeout=5).read()
            os.makedirs(out, exist_ok=True)
            with open(os.path.join(out, "site.json"), "wb") as fh:
                fh.write(body)
        except OSError:
            pass
        # the event records the HMI can open
        ev = next((m for _, m in reversed(msgs) if m.get("type") == "events"), None)
        dirs = sorted({str(r.get("dir")) for r in (ev or {}).get("events", []) if r.get("dir")})
        for d in dirs:
            os.makedirs(os.path.join(out, "events", d), exist_ok=True)
            for f in ("event.json", "record.cfg", "record.dat"):
                try:
                    body = urllib.request.urlopen(f"http://127.0.0.1:{port}/events/{d}/{f}", timeout=5).read()
                except OSError:
                    continue
                with open(os.path.join(out, "events", d, f), "wb") as fh:
                    fh.write(body)
    finally:
        if broken:
            broken.terminate()
            broken.wait(timeout=10)
        R.stop_all()
        shutil.rmtree(tmp, ignore_errors=True)
    commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True,
                            text=True).stdout.strip()
    res = {"recorded_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "commit": commit,
           "source": "every MIDAIR process (host build) on a development machine, simulated feeder (dev "
                     "scenarios); messages as crewd sent them, waves kept four times a second",
           "length_s": round(max([m[0] for m in msgs] + [c[0] for c in caps] + [0.0]), 3),
           "captions": caps, "msgs": msgs}
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "session.json"), "w") as fh:
        json.dump(res, fh, separators=(",", ":"))
    print(f"wrote {out}/session.json: {len(msgs)} messages, {len(caps)} captions, {res['length_s']} s", flush=True)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "hmi-session"))
    ap.add_argument("--inner", action="store_true", help=argparse.SUPPRESS)
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    if a.inner:
        return inner(out)
    shutil.rmtree(out, ignore_errors=True)
    return subprocess.run(["unshare", "-rn", sys.executable, os.path.abspath(__file__), "--inner", "--out", out],
                          cwd=ROOT, timeout=600).returncode


if __name__ == "__main__":
    sys.exit(main())
