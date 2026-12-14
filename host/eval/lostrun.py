"""Lost samples and late samples, end to end on the host.

svpub plays N feeders at 4 kHz on one end of a veth pair inside an
unprivileged network namespace; samplerd receives on the other end and fills
the rings; N feederd processes run the relay engine. Counts come from the
programs themselves (svpub frames sent, samplerd smpCnt gaps, feederd ring
gaps and samples processed more than 1 ms after arrival).

Usage: python -m host.eval.lostrun --feeders 8 --seconds 60 [--out evidence/lost]
Platform: host (Linux development machine). The same run on QNX is
scripts/target-test.sh.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import tempfile

from host.eval import runner
from host.eval.lockrun import drop_shm
from host.sim import render

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BIN_HOST = os.path.join(ROOT, "build", "host")
BIN_QNX = os.path.join(ROOT, "build", "qnx")


def scenarios(n: int) -> list[str]:
    paths = [p for p in runner.split_paths("dev") if "load_step" in p or "cap_switch" in p]
    return paths[:n]


def run(n: int, seconds: float, out_dir: str) -> dict:
    tmp = tempfile.mkdtemp(prefix="midair-lost-")
    results = [runner.load_wave(p)[1] for p in scenarios(n)]
    mdw = os.path.join(tmp, "play.mdw")
    render.write_mdw(mdw, results)
    env = dict(os.environ, MIDAIR_SHM=f"lost{os.getpid()}", MIDAIR_RUN=os.path.join(tmp, "run"))
    feeders = "\n".join(
        f"{BIN_QNX}/feederd --feeder {k} --stats {tmp}/f{k}.json > {tmp}/f{k}.log 2>&1 &\nFP=\"$FP $!\""
        for k in range(1, n + 1))
    script = f"""
set -e
ip link add v0 type veth peer name v1; ip link set v0 up; ip link set v1 up
{BIN_QNX}/samplerd --if v1 --feeders {n} --stats {tmp}/samplerd.json 2> {tmp}/samplerd.log &
SPID=$!
FP=""
{feeders}
sleep 0.5
{BIN_HOST}/svpub v0 {mdw} --start-closed --loop --duration {seconds} --stats {tmp}/svpub.json > /dev/null
sleep 0.3
kill -TERM $FP $SPID || true
wait
"""
    subprocess.run(["unshare", "-rn", "bash", "-c", script], check=True, timeout=seconds + 60, env=env)
    pub = json.load(open(os.path.join(tmp, "svpub.json")))
    sd = json.load(open(os.path.join(tmp, "samplerd.json")))
    fds = [json.load(open(os.path.join(tmp, f"f{k}.json"))) for k in range(1, n + 1)]
    sent_per_feeder = pub["sv_frames"] // n
    rows = []
    for k in range(n):
        s = sd["per_feeder"][k]
        f = fds[k]
        rows.append({"feeder": k + 1, "sent": sent_per_feeder, "received": s["frames"],
                     "never_received": sent_per_feeder - s["frames"], "smpcnt_gaps": s["lost"],
                     "feederd_samples": f["samples"], "feederd_lost": f["lost"],
                     "deadline_misses": f["deadline_misses"], "max_latency_us": f["max_latency_us"]})
    res = {"platform": "host", "feeders": n, "seconds": seconds, "svpub": pub, "samplerd_rejected": sd["rejected"],
           "per_feeder": rows,
           "total_sent": sum(r["sent"] for r in rows),
           "total_lost": sum(r["never_received"] for r in rows),
           "total_deadline_misses": sum(r["deadline_misses"] for r in rows),
           "max_latency_us": max(r["max_latency_us"] for r in rows),
           "note": "Deadline miss: a sample processed more than 1 ms after samplerd received it. "
                   "Host processes run without real-time privileges here (SCHED_FIFO refused), so this "
                   "is a functional check of the pipeline, not a timing claim."}
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, f"host_{n}f.json"), "w") as fh:
        json.dump(res, fh, indent=1)
        fh.write("\n")
    drop_shm(env["MIDAIR_SHM"])
    if res["total_lost"] == 0 and not res.get("samplerd_rejected"):
        shutil.rmtree(tmp, ignore_errors=True)       # keep the logs only when something was lost
    return res


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--feeders", type=int, default=1)
    ap.add_argument("--seconds", type=float, default=30.0)
    ap.add_argument("--out", default=os.path.join(ROOT, "evidence", "lost"))
    a = ap.parse_args(argv)
    r = run(a.feeders, a.seconds, a.out)
    print(json.dumps({k: r[k] for k in ("feeders", "seconds", "total_sent", "total_lost",
                                         "total_deadline_misses", "max_latency_us")}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
