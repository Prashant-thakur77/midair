"""One continuous screen recording of the real HMI while the demo plays (host build, simulated feeder).

  python3 video/capture/hmi_take.py [--out video/film/public/captures]

Runs every MIDAIR process (host build) in an unprivileged network namespace, as
`host.eval.demo --local` does, and records the control-room screens in a
headless browser with the DevTools screencast while:

  1. two crew close every feeder (on the control-room socket, as the demo does);
  2. the demo scenarios play once: F1's wire breaks and the relay trips it;
  3. the wire stays broken (svpub --broken) and the screens are walked: fall
     clock, phasors, events, then the lockout screen, where two crew ask to
     close F1 in the browser and the line check refuses, naming the phase.

Writes hmi.mp4 (1920x1080, 30 fps), hmi.marks.json (what was on screen when, in
seconds from the clip start) and hmi.events.json (clicks and typing, with the
element's box, for the film's screen camera).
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
import threading
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, ROOT)

from host.eval.demo import Target, local_stack, prepare, svlog, wait_for  # noqa: E402
from host.eval.lockrun import Run  # noqa: E402
from host.wsclient import WS  # noqa: E402

SCALE = 1.5          # 1280x720 CSS layout recorded at 1920x1080: the HMI's text reads at 1.5x
CURSOR = """
(() => {
  if (window.__cur) return;
  const c = document.createElement('div');
  c.id = '__cur';
  c.style.cssText = 'position:fixed;left:640px;top:420px;width:26px;height:26px;z-index:99999;pointer-events:none;' +
    'transition:left .55s cubic-bezier(.16,1,.3,1),top .55s cubic-bezier(.16,1,.3,1)';
  c.innerHTML = '<svg width="26" height="26" viewBox="0 0 24 24"><path d="M3 2l7 19 2.6-7.6L20 11z" fill="#fff" ' +
    'stroke="#0b1220" stroke-width="1.6" stroke-linejoin="round"/></svg>';
  const r = document.createElement('div');
  r.id = '__rip';
  r.style.cssText = 'position:fixed;width:44px;height:44px;margin:-22px 0 0 -22px;border-radius:50%;z-index:99998;' +
    'pointer-events:none;border:3px solid #2dd4bf;opacity:0;transform:scale(.3);transition:transform .45s, opacity .45s';
  const add = () => { document.body.appendChild(c); document.body.appendChild(r); };
  if (document.body) add(); else addEventListener('DOMContentLoaded', add);
  window.__cur = (x, y) => { c.style.left = x + 'px'; c.style.top = y + 'px'; };
  window.__rip = (x, y) => { r.style.transition = 'none'; r.style.left = x + 'px'; r.style.top = y + 'px';
    r.style.opacity = 1; r.style.transform = 'scale(.3)'; r.offsetWidth;
    r.style.transition = 'transform .45s, opacity .45s'; r.style.transform = 'scale(1.4)'; r.style.opacity = 0; };
})();
"""


class Recorder:
    """DevTools screencast: every frame kept with its timestamp; rebuilt to constant 30 fps afterwards."""

    def __init__(self, page, folder: str):
        self.page, self.folder, self.frames = page, folder, []
        self.cdp = page.context.new_cdp_session(page)
        self.cdp.on("Page.screencastFrame", self._frame)
        self.t0 = None
        self.wall0 = time.time()

    def _frame(self, ev):
        import base64
        ts = ev["metadata"]["timestamp"]
        if self.t0 is None:
            self.t0 = ts
        path = os.path.join(self.folder, f"f{len(self.frames):06d}.jpg")
        with open(path, "wb") as fh:
            fh.write(base64.b64decode(ev["data"]))
        self.frames.append((ts, path))
        try:
            self.cdp.send("Page.screencastFrameAck", {"sessionId": ev["sessionId"]})
        except Exception:
            pass

    def start(self):
        self.wall0 = time.time()
        self.cdp.send("Page.startScreencast", {"format": "jpeg", "quality": 92, "maxWidth": 1920,
                                               "maxHeight": 1080, "everyNthFrame": 1})

    def now(self) -> float:
        return round(time.time() - self.wall0, 3)

    def stop(self):
        self.cdp.send("Page.stopScreencast")

    def encode(self, out_mp4: str) -> float:
        """Frames held until the next one arrives (the screencast sends frames only when the page changes)."""
        lst = os.path.join(self.folder, "list.txt")
        t_first = self.frames[0][0]
        # the recorder's clock starts at start(); the first frame may arrive a little later: hold it from 0
        offset = t_first - self.t0
        with open(lst, "w") as fh:
            for i, (ts, p) in enumerate(self.frames):
                nxt = self.frames[i + 1][0] if i + 1 < len(self.frames) else ts + 1.0
                d = max(0.001, nxt - ts) + (offset if i == 0 else 0)
                fh.write(f"file '{p}'\nduration {d:.4f}\n")
            fh.write(f"file '{self.frames[-1][1]}'\n")
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", lst,
                        "-vf", "scale=1920:1080:flags=lanczos,fps=30,format=yuv420p", "-c:v", "libx264",
                        "-crf", "14", "-preset", "slow", "-color_primaries", "bt709", "-color_trc", "bt709",
                        "-colorspace", "bt709", out_mp4], check=True)
        return self.frames[-1][0] - t_first + 1.0


def inner(out: str) -> int:
    from playwright.sync_api import sync_playwright
    subprocess.run("ip link set lo up && ip link add v0 type veth peer name v1 && ip link set v0 up "
                   "&& ip link set v1 up", shell=True, check=True)
    tmp = tempfile.mkdtemp(prefix="midair-film-")
    etc = os.path.join(tmp, "etc")
    meta = prepare(etc)
    R = Run(tmp)
    port = 8080
    T = Target("127.0.0.1", port, "v0", sudo=False)
    marks, events = [], []
    procs: list[subprocess.Popen] = []
    frames_dir = os.path.join(tmp, "frames")
    os.makedirs(frames_dir)
    try:
        local_stack(R, etc, meta, port)
        if not wait_for(lambda: T.state() is not None, 60):
            raise SystemExit("crewd does not answer")
        qlog = os.path.join(tmp, "quiet.jsonl")
        q = subprocess.Popen(T.svpub(meta["quiet_mdw"], qlog, "--loop", "--duration", "120"),
                             stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
        procs.append(q)
        n = len(meta["slots"])
        if not wait_for(lambda: all(lk.get("breaker_healthy") for lk in T.locks()) and len(T.locks()) == n, 15):
            raise SystemExit("breaker IED not heard")
        for s in meta["slots"]:
            ws = WS(T.ip, T.port)
            for c in meta["crew"]:
                ws.send_json({"type": "close", "feeder": s["feeder"], "crew": c["id"], "pin": c["pin"]})
                ws.recv_json("close_result")
            ws.close()
        if not wait_for(lambda: all(lk.get("state") == "closed" for lk in T.locks()), 10):
            raise SystemExit(f"not every feeder closed: {T.locks()}")

        base = f"http://127.0.0.1:{port}"
        with sync_playwright() as p:
            b = p.chromium.launch(args=["--force-color-profile=srgb"])
            ctx = b.new_context(viewport={"width": 1280, "height": 720}, device_scale_factor=SCALE,
                                color_scheme="dark")
            ctx.add_init_script(CURSOR)
            page = ctx.new_page()
            rec = Recorder(page, frames_dir)

            def mark(name: str):
                marks.append({"t": rec.now(), "mark": name})

            def go(path: str, name: str):
                page.goto(base + path, wait_until="load")
                page.evaluate(CURSOR)
                mark(name)

            def box(sel: str) -> dict:
                bb = page.locator(sel).first.bounding_box()
                return {k: round(v * SCALE) for k, v in bb.items()}

            def move(sel: str):
                bb = page.locator(sel).first.bounding_box()
                page.evaluate(f"window.__cur({bb['x'] + bb['width'] * 0.5}, {bb['y'] + bb['height'] * 0.55})")
                page.wait_for_timeout(600)
                return bb

            def click(sel: str):
                bb = move(sel)
                events.append({"t": rec.now(), "type": "click", "x": round((bb["x"] + bb["width"] / 2) * SCALE),
                               "y": round((bb["y"] + bb["height"] / 2) * SCALE), "box": box(sel)})
                page.evaluate(f"window.__rip({bb['x'] + bb['width'] * 0.5}, {bb['y'] + bb['height'] * 0.55})")
                page.locator(sel).first.click()

            def type_in(sel: str, text: str):
                click(sel)
                events.append({"t": rec.now(), "type": "type", "box": box(sel)})
                page.locator(sel).first.press_sequentially(text, delay=110)

            page.goto(base + "/network?f=1", wait_until="load")
            page.wait_for_timeout(2500)
            rec.start()
            mark("network")
            page.wait_for_timeout(9500)
            # the scenarios play once, with the feeders in service
            q.send_signal(signal.SIGTERM)
            q.wait(timeout=10)
            dlog = os.path.join(tmp, "demo.jsonl")
            demo = subprocess.Popen(T.svpub(os.path.join(etc, "demo.mdw"), dlog, "--start-closed"),
                                    stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
            procs.append(demo)
            mark("play")
            page.wait_for_timeout(7000)
            demo.wait(timeout=60)
            ev = svlog(dlog)
            # the wire stays broken: the far-end probes answer as after the break
            blog = os.path.join(tmp, "broken.jsonl")
            procs.append(subprocess.Popen(T.svpub(os.path.join(etc, "demo.mdw"), blog, "--loop", "--duration",
                                                  "120", "--broken"),
                                          stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT))
            go("/fall?f=1", "fall")
            page.wait_for_timeout(2500)
            click("text=slow ×4")
            mark("fall_slow")
            page.wait_for_timeout(7500)
            go("/phasors?f=1", "phasors")
            page.wait_for_timeout(5000)
            go("/events?f=1", "events")
            page.wait_for_timeout(5000)
            go("/lockout?f=1", "lockout")
            page.wait_for_timeout(2000)
            crew = meta["crew"]
            forms = page.locator("form")
            type_in("form >> nth=0 >> input[placeholder='crew number']", str(crew[0]["id"]))
            type_in("form >> nth=0 >> input[placeholder='PIN']", crew[0]["pin"])
            click("form >> nth=0 >> button")
            mark("crew1")
            page.wait_for_timeout(1500)
            type_in("form >> nth=1 >> input[placeholder='crew number']", str(crew[1]["id"]))
            type_in("form >> nth=1 >> input[placeholder='PIN']", crew[1]["pin"])
            click("form >> nth=1 >> button")
            mark("crew2")
            page.wait_for_timeout(1500)
            page.evaluate("window.__cur(1240, 700)")
            page.wait_for_timeout(7000)
            mark("refused")
            mark("end")
            answers = page.inner_text("main")
            rec.stop()
            page.wait_for_timeout(300)
            locks = T.locks()
            st = T.state() or {}
            f1 = next((f for f in st.get("feeders", []) if f.get("feeder") == 1), {})
            import urllib.request
            with urllib.request.urlopen(f"{base}/site.json", timeout=3) as r:
                site = json.loads(r.read())
            h = next((f.get("height_m") for f in site.get("feeders", []) if f.get("feeder") == 1), None)
            lt = f1.get("last_trip") or {}
            fall = {"decision_ms": lt.get("decision_ms"),
                    "open_after_trip_ms": (f1.get("timing") or {}).get("breaker_open_after_trip_ms"),
                    "height_m": h, "cause": lt.get("cause")}
            ctx.close()
            b.close()
        os.makedirs(out, exist_ok=True)
        length = rec.encode(os.path.join(out, "hmi.mp4"))
        res = {"source": "host build of every MIDAIR process, simulated feeder (dev scenarios), headless browser",
               "length_s": round(length, 2), "marks": marks, "svpub": ev,
               "lock_after": locks[0] if locks else None, "fall": fall, "lockout_text": answers[-1200:]}
        with open(os.path.join(out, "hmi.marks.json"), "w") as fh:
            json.dump(res, fh, indent=1)
        with open(os.path.join(out, "hmi.events.json"), "w") as fh:
            json.dump(events, fh, indent=1)
        print(json.dumps({"marks": marks, "fall": fall, "lock_after": res["lock_after"]}, indent=1))
    finally:
        for pr in procs:
            if pr.poll() is None:
                pr.send_signal(signal.SIGTERM)
                try:
                    pr.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    pr.kill()
        R.stop_all()
        shutil.rmtree(tmp, ignore_errors=True)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "video", "film", "public", "captures"))
    ap.add_argument("--inner", action="store_true")
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    if a.inner:
        return inner(out)
    return subprocess.run(["unshare", "-rn", sys.executable, os.path.abspath(__file__), "--inner", "--out", out],
                          cwd=ROOT, timeout=600).returncode


if __name__ == "__main__":
    sys.exit(main())
