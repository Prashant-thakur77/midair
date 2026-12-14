#!/usr/bin/env bash
# The falling-wire demo on the host build, no QNX needed: every MIDAIR process (host build)
# in an unprivileged network namespace, svpub as the feeder and breaker, two crew close the
# feeders, the break plays, and the timeline prints: wire parted, trip, breaker open, landing.
#   scripts/demo-host.sh
# Writes evidence/demo/host.json. The host is not real-time: functional, not a timing claim.
set -euo pipefail
cd "$(dirname "$0")/.."
[ -x build/qnx/lockoutd ] || { cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build -j; }
python3 -m host.eval.demo --local --out evidence/demo/host.json
