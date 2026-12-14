#!/usr/bin/env bash
# Build the coverage-guided fuzzers (ASan + UBSan) and run each for N seconds.
# Usage: scripts/fuzz.sh [seconds-per-target] [out-dir]
# Default: 600 s per target, logs to evidence/fuzz/.
set -euo pipefail
cd "$(dirname "$0")/.."
SECS="${1:-600}"
OUT="${2:-evidence/fuzz}"
B=build-fuzz
mkdir -p "$B/seeds/sv" "$B/seeds/goose" "$OUT"
CF="-std=c11 -O1 -g -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all -Iqnx/common"
COV="-fsanitize-coverage=trace-pc"
gcc $CF -o "$B/make_seeds" tests/fuzz/make_seeds.c qnx/common/{ber,sv,goose}.c
"$B/make_seeds" "$B/seeds/sv" "$B/seeds/goose"
for t in sv goose; do
  T=$(echo "$t" | tr a-z A-Z)
  gcc $CF $COV -c qnx/common/ber.c -o "$B/ber_$t.o"
  gcc $CF $COV -c qnx/common/sv.c -o "$B/sv_$t.o"
  gcc $CF $COV -c qnx/common/goose.c -o "$B/goose_$t.o"
  gcc $CF -DFUZZ_$T -c tests/fuzz/fuzz_targets.c -o "$B/target_$t.o"
  gcc $CF -c tests/fuzz/fuzz_driver.c -o "$B/driver.o"
  gcc $CF -o "$B/fuzz_$t" "$B/driver.o" "$B/target_$t.o" "$B/ber_$t.o" "$B/sv_$t.o" "$B/goose_$t.o"
done
status=0
for t in sv goose; do
  log="$OUT/fuzz_${t}.log"
  {
    echo "target: ${t} decoder (qnx/common/${t}.c); sanitizers: address, undefined; coverage: gcc trace-pc edges"
    echo "compiler: $(gcc --version | head -1)"
    echo "seconds: ${SECS}"
    echo "date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  } > "$log"
  if FUZZ_CRASH_FILE="$OUT/crash_${t}.bin" "$B/fuzz_$t" "$SECS" "$B/seeds/$t" 2>&1 | tee -a "$log" | tail -1; then
    echo "result: pass" >> "$log"
  else
    echo "result: CRASH" >> "$log"; status=1
  fi
done
exit $status
