#!/usr/bin/env bash
# Regenerate every number MIDAIR publishes, from the code in this repository.
#   scripts/make-evidence.sh            everything (several hours: the fault campaign and the 24 h soak)
#   scripts/make-evidence.sh --quick    everything but the fault campaign, the soak and the long fuzz run
#   scripts/make-evidence.sh STAGE...   only the named stages (see the list below)
# Stages, in order; each writes under evidence/:
#   build     host build of every process and tool, all tests (ctest, pytest)
#   dev       detector evaluation on the dev split             evidence/dev/
#   heldout   detector evaluation on the held-out split         evidence/heldout/
#   coverage  coverage map with the blind zone (held-out)       evidence/coverage/
#   storm     storm-maker regressions and before/after report   evidence/storm/
#   labeller  labeller equivalence vectors and held-out result  evidence/labeller/
#   lockout   lockout walk through real processes               evidence/lockout/
#   lost      lost samples at 1 and 8 feeders                   evidence/lost/
#   pipeline  falling wire end to end, HMI screenshots          evidence/pipeline/, evidence/hmi/
#   demo      the judge's demo on the host build                evidence/demo/
#   policy    static security-policy check                      evidence/policy/
#   fuzz      SV/GOOSE decoder fuzzing (600 s each; 60 s with --quick)  evidence/fuzz/
#   interop   needs LIBIEC61850_EXAMPLES=<dir>                   evidence/interop/
#   faults    fault campaign, isolated vs monolith (about 1 h)  evidence/faults/
#   soak      detector soak, 8 feeders x 24 h simulated          evidence/soak/
#   where     the "where the QNX code is" table                 docs/WHERE_QNX.md
#   claims    every published number against its evidence file
# Nothing here tunes anything: settings and the labeller model are fixed in the repository.
# Platform: the Linux development host. Target evidence comes from scripts/target-test.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
PY="${PY:-python3}"
ALL=(build dev heldout coverage storm labeller lockout lost pipeline demo policy fuzz interop faults soak where claims)
QUICK=0
STAGES=()
for a in "$@"; do
    case "$a" in
        --quick) QUICK=1 ;;
        -h|--help) sed -n '2,25p' "$0"; exit 0 ;;
        *) STAGES+=("$a") ;;
    esac
done
[ ${#STAGES[@]} -gt 0 ] || STAGES=("${ALL[@]}")
if [ $QUICK = 1 ]; then
    keep=(); for s in "${STAGES[@]}"; do [[ "$s" == faults || "$s" == soak ]] || keep+=("$s"); done
    STAGES=("${keep[@]}")
fi
LOG=build/make-evidence.log
mkdir -p build
: > "$LOG"
stage() {
    local name="$1"; shift
    local t0=$SECONDS
    printf '%-9s ' "$name"
    if "$@" >> "$LOG" 2>&1; then echo "ok ($((SECONDS - t0)) s)"; else
        echo "FAILED ($((SECONDS - t0)) s): see $LOG"; exit 1; fi
}
for s in "${STAGES[@]}"; do
    case "$s" in
        build)    stage build bash -c "cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DMIDAIR_FAULT_HOOKS=ON \
                      && cmake --build build -j && ctest --test-dir build --output-on-failure && $PY -m pytest -q tests/py" ;;
        dev)      stage dev "$PY" -m host.eval.report dev ;;
        heldout)  stage heldout "$PY" -m host.eval.report heldout --label "after the storm-maker fixes" ;;
        coverage) stage coverage "$PY" -m host.eval.coverage --split heldout ;;
        storm)    stage storm "$PY" -m host.eval.storm_report ;;
        labeller) stage labeller "$PY" -m host.ml.evaluate ;;
        lockout)  stage lockout "$PY" -m host.eval.lockrun ;;
        lost)     stage lost bash -c "$PY -m host.eval.lostrun --feeders 1 --seconds 60 && $PY -m host.eval.lostrun --feeders 8 --seconds 60" ;;
        pipeline) stage pipeline "$PY" -m host.eval.pipeline --n 4 --screens evidence/hmi ;;
        demo)     stage demo "$PY" -m host.eval.demo --local --out evidence/demo/host.json ;;
        policy)   stage policy "$PY" tools/policy_check.py ;;
        fuzz)     stage fuzz scripts/fuzz.sh "$([ $QUICK = 1 ] && echo 60 || echo 600)" ;;
        interop)  if [ -n "${LIBIEC61850_EXAMPLES:-}" ]; then stage interop scripts/interop.sh "$LIBIEC61850_EXAMPLES"
                  else echo "interop   skipped: set LIBIEC61850_EXAMPLES to the built libiec61850 examples"; fi ;;
        faults)   stage faults bash -c "rm -rf evidence/faults && $PY -m host.eval.faults --per-fault 50 --workers 8" ;;
        soak)     stage soak "$PY" -m host.eval.soak --hours 24 --feeders 8 ;;
        where)    stage where "$PY" tools/where_qnx.py ;;
        claims)   stage claims "$PY" tools/check_claims.py ;;
        *) echo "make-evidence: unknown stage $s (stages: ${ALL[*]})" >&2; exit 2 ;;
    esac
done
echo "make-evidence: done; log in $LOG"
