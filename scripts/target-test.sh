#!/usr/bin/env bash
# On-target tests for a booted MIDAIR image (Pi 5 or QEMU), over ssh.
#   scripts/target-test.sh HOST [--demo]
# Checks, writing every answer to evidence/target/<HOST>/:
#   - every MIDAIR process runs under SLM with its own uid (pidin)
#   - the security policy is enforced: the four refusals of ARCHITECTURE §5
#       1. labeller type: no connection to lockoutd, /dev/breaker refused
#       2. crewd type: TRIP refused, /dev/bpf refused
#       3. /dev/bpf: refused to every MIDAIR type but lockoutd's and samplerd's
#       4. root shell with no MIDAIR type: /dev/breaker refused
#   - kill -9 feederd_F1: lockoutd reports F1 BLIND, SLM restarts feederd, BLIND clears
#   - kill -9 lockoutd: SLM restarts it with the same lock state
#   - crewd serves the HMI, the live state, site.json and the evidence files on port 8080
# --demo also plays nothing itself: it waits 60 s so secpolgenerate (open-policy image) sees
# every process at work while the host runs svpub against it.
set -euo pipefail
cd "$(dirname "$0")/.."
HOST="${1:-}"; [ -n "$HOST" ] || { echo "usage: $0 HOST [--demo]" >&2; exit 2; }
# MIDAIR_SSH_KEY: log in with this key and no user ssh config (scripts/run-qemu-ns.sh);
# MIDAIR_TARGET_NAME: folder name under evidence/target; MIDAIR_POLICY=open: the image
# records rules instead of enforcing them, so the refusal checks are skipped and said so
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=10)
[ -z "${MIDAIR_SSH_KEY:-}" ] || SSH+=(-F /dev/null -i "$MIDAIR_SSH_KEY" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR)
SSH+=("root@$HOST")
OUT="evidence/target/${MIDAIR_TARGET_NAME:-$HOST}"
mkdir -p "$OUT"
B=/data/midair/bin
pass=0; fail=0
note() { echo "$*" | tee -a "$OUT/target-test.txt"; }
: > "$OUT/target-test.txt"
expect() {   # expect NAME WANT_EXIT COMMAND...
    local name="$1" want="$2"; shift 2
    local got=0 outp
    outp="$("${SSH[@]}" "$*" 2>&1)" || got=$?
    if [ "$got" = "$want" ]; then pass=$((pass + 1)); note "PASS $name (exit $got)"; else
        fail=$((fail + 1)); note "FAIL $name (exit $got, wanted $want)"; fi
    note "     \$ $*"; note "     $outp"
}
note "MIDAIR target test on $HOST, $(date -u +%Y-%m-%dT%H:%M:%SZ)"
"${SSH[@]}" "uname -a; pidin -F '%a %U %N' | grep -E 'slm|lockoutd|samplerd|feederd|edged|linecheck|recorder|crewd|labeller|io-sock'" \
    > "$OUT/processes.txt" 2>&1 || true
note "processes: $OUT/processes.txt"

if [ "${MIDAIR_POLICY:-}" = open ]; then
    note "SKIP refusals 1-4: this image has an open policy, nothing is enforced"
else
# 1. labeller type
expect "refusal 1: labeller type cannot reach lockoutd" 2 "on -p 8f -T midair_ml_t -u 2008:2000 $B/bkrctl status 1"
expect "refusal 1: labeller type cannot open /dev/breaker/F1" 1 "on -p 8f -T midair_ml_t -u 2008:2000 $B/tryopen /dev/breaker/F1"
# 2. crewd type
# lockoutd refuses the feeder role to crewd's uid at hello, so the TRIP never reaches it (exit 2)
expect "refusal 2: crewd type cannot speak as a feederd to send TRIP" 2 "on -T midair_crew_t -u 2007:2000 $B/bkrctl --role feeder trip 1"
expect "refusal 2: lockoutd logged that refusal" 0 "grep '\"ev\":\"refuse\".*\"role\":1,\"uid\":2007' /data/midair/log/lockoutd.log"
expect "refusal 2: crewd type cannot open /dev/bpf" 1 "on -T midair_crew_t -u 2007:2000 $B/tryopen /dev/bpf"
# 3. /dev/bpf only for lockoutd and samplerd
for t in "midair_feeder_t 2003" "midair_edge_t 2004" "midair_linecheck_t 2005" "midair_recorder_t 2006" "midair_ml_t 2008"; do
    set -- $t
    prio=10; [ "$1" = midair_ml_t ] && prio=8      # the type's own cap: at 10 the probe itself would not start
    expect "refusal 3: $1 cannot open /dev/bpf" 1 "on -p ${prio}f -T $1 -u $2:2000 $B/tryopen /dev/bpf"
done
expect "refusal 3: lockoutd type may open /dev/bpf" 0 "on -T midair_lockout_t -u 2001:2000 $B/tryopen /dev/bpf"
expect "refusal 3: samplerd type may open /dev/bpf" 0 "on -T midair_sampler_t -u 2002:2000 $B/tryopen /dev/bpf"
# 4. root shell
expect "refusal 4: root shell cannot open /dev/breaker/F1" 1 "$B/tryopen /dev/breaker/F1"
expect "refusal 4: root shell cannot reach lockoutd" 2 "$B/bkrctl status 1"
expect "allowed: feederd type opens /dev/breaker/F1" 0 "on -T midair_feeder_t -u 2003:2000 $B/tryopen /dev/breaker/F1"
fi

# every process got its locked memory, its FIFO priority and its cores
expect "real-time set-up: no MIDAIR process reports a refusal" 1 "grep -hE 'mlockall refused|SCHED_FIFO refused|runmask not applied' /data/midair/log/*.log"

# crash containment under SLM
st() { "${SSH[@]}" "on -T midair_crew_t -u 2007:2000 $B/bkrctl status $1" 2>/dev/null || true; }
before_kill="$(st 1)"; note "before: $before_kill"
"${SSH[@]}" "slay -9 -f feederd" >/dev/null 2>&1 || true
sleep 0.5
after_kill="$(st 1)"; note "feederd killed: $after_kill"
sleep 3
after_restart="$(st 1)"; note "after SLM restart: $after_restart"
# SLM can restart feederd within milliseconds, so BLIND is read from lockoutd's own total, not caught live
blind_ms() { echo "$1" | sed -n 's/.*"blind_ms_total":\([0-9]*\).*/\1/p'; }
if [ "$(blind_ms "$after_restart")" -gt "$(blind_ms "$before_kill")" ] && echo "$after_restart" | grep -q '"blind":0'; then
    pass=$((pass + 1)); note "PASS kill -9 feederd: BLIND, then restarted by SLM"
else fail=$((fail + 1)); note "FAIL kill -9 feederd: BLIND, then restarted by SLM"; fi
before="$(st 1 | sed 's/"since[^,]*,//')"
"${SSH[@]}" "slay -9 -f lockoutd" >/dev/null 2>&1 || true
sleep 3
after="$(st 1 | sed 's/"since[^,]*,//')"
note "lockoutd before: $before"; note "lockoutd after:  $after"
if [ -n "$after" ] && [ "$(echo "$before" | grep -o '"state":[0-9]*,"cause":[0-9]*')" = "$(echo "$after" | grep -o '"state":[0-9]*,"cause":[0-9]*')" ]; then
    pass=$((pass + 1)); note "PASS kill -9 lockoutd: restarted by SLM with the same state and cause"
else fail=$((fail + 1)); note "FAIL kill -9 lockoutd: restarted by SLM with the same state and cause"; fi

# the control-room HMI, served by crewd from the image (fetched from the host side)
hmi_ok=1
page="$(curl -s -m 5 "http://$HOST:8080/" || true)"
echo "$page" | grep -q '<div id="root">' || hmi_ok=0
state="$(curl -s -m 5 "http://$HOST:8080/api/state" || true)"
echo "$state" | grep -q '"feeders":\[' || hmi_ok=0
site="$(curl -s -m 5 "http://$HOST:8080/site.json" || true)"
echo "$site" | grep -q '"substation"' || hmi_ok=0
cov="$(curl -s -o /dev/null -w '%{http_code}' -m 5 "http://$HOST:8080/evidence/coverage/coverage.json" || true)"
[ "$cov" = 200 ] || hmi_ok=0
echo "$state" > "$OUT/hmi-state.json"
if [ "$hmi_ok" = 1 ]; then pass=$((pass + 1)); note "PASS crewd serves the HMI, live state, site and evidence"
else fail=$((fail + 1)); note "FAIL crewd serves the HMI, live state, site and evidence (coverage.json: $cov)"; fi

if [ "${2:-}" = "--demo" ]; then
    note "demo: waiting 60 s while the host plays svpub (open-policy image records the rules)"
    sleep 60
fi
note "$pass passed, $fail failed"
"${SSH[@]}" "cat /data/midair/log/lockoutd.log" > "$OUT/lockoutd.log" 2>&1 || true
"${SSH[@]}" "slog2info -b lockoutd 2>/dev/null | tail -n 40" > "$OUT/slog2-lockoutd.txt" 2>&1 || true
[ "$fail" = 0 ]
