#!/usr/bin/env bash
# Everything we claim about MIDAIR on QNX 8.0, run on the booted QEMU image in one go:
#   scripts/run-qemu-ns.sh scripts/qemu-proof.sh
# 1. the falling-wire demo          -> evidence/target/qemu/demo.json, demo.txt
# 2. scripts/target-test.sh         -> evidence/target/qemu/target-test.txt (refusals, kill -9, HMI)
# 3. power cut with F1 locked       -> evidence/target/qemu/power-cut.txt, power-cut.json
#    (QEMU system_reset: no shutdown, no sync, the machine simply starts again)
# Functional results on a simulated feeder: no timing claim is made from a virtual machine.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${MIDAIR_IP:?run through scripts/run-qemu-ns.sh}" "${MIDAIR_QMON:?}"
export MIDAIR_SSH_KEY="${MIDAIR_SSH_KEY:-build-image/qemu/id_ed25519}" MIDAIR_TARGET_NAME=qemu
O=evidence/target/qemu; mkdir -p "$O"
SSH=(ssh -F /dev/null -i "$MIDAIR_SSH_KEY" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null
     -o ConnectTimeout=3 -o LogLevel=ERROR "root@$MIDAIR_IP")
python3 -m host.eval.demo --target "$MIDAIR_IP" --if "$MIDAIR_IF" --out "$O/demo.json" | tee "$O/demo.txt"
scripts/target-test.sh "$MIDAIR_IP"

st() { curl -s -m 3 "http://$MIDAIR_IP:8080/api/state"; }
before="$(st)"
boots() { "${SSH[@]}" "grep -c '\"ev\":\"boot\"' /data/midair/log/lockoutd.log" 2>/dev/null || echo 0; }
n0="$(boots)"
python3 - "$MIDAIR_QMON" <<'PY'
import socket, sys, time
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); time.sleep(0.3); s.recv(4096)
s.sendall(b"system_reset\n"); time.sleep(0.3)
PY
for _ in $(seq 60); do sleep 1; [ "$(boots)" -gt "$n0" ] && st >/dev/null && break; done
n1="$(boots)"
sleep 2
after="$(st)"
log="$("${SSH[@]}" "grep '\"ev\":\"boot\"' /data/midair/log/lockoutd.log; uptime 2>/dev/null || true")"
N0="$n0" N1="$n1" BEFORE="$before" AFTER="$after" LOG="$log" python3 - "$O" <<'PY' | tee "$O/power-cut.txt"
import json, os, sys
b, a = json.loads(os.environ["BEFORE"]), json.loads(os.environ["AFTER"])
pick = lambda s: [{k: f["lock"][k] for k in ("state", "cause", "breaker_closed", "tokens")} for f in s["feeders"]]
rb, ra = pick(b), pick(a)
# ARCHITECTURE: lockoutd resumes the recorded state of every feeder (no valid record: all locked)
restarted = int(os.environ["N1"]) == int(os.environ["N0"]) + 1
same = [(x["state"], x["cause"]) for x in rb] == [(x["state"], x["cause"]) for x in ra]
ok = restarted and same and (ra[0]["state"], ra[0]["cause"]) == ("locked", 1)
json.dump({"before": rb, "after": ra, "restarted": restarted, "same_state_and_cause": same, "pass": ok}, open(f"{sys.argv[1]}/power-cut.json", "w"), indent=1)
print("MIDAIR power cut on the QNX 8.0 QEMU image (system_reset: no shutdown, no sync)")
for k in range(len(rb)):
    print(f"  F{k+1} before: {rb[k]}\n  F{k+1} after:  {ra[k]}")
print("lockoutd boot lines:"); print(os.environ["LOG"])
print("PASS" if ok else "FAIL", "F1 comes back locked for the broken wire; every feeder comes back in its recorded state")
sys.exit(0 if ok else 1)
PY
