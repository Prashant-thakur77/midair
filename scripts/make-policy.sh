#!/usr/bin/env bash
# Join the system policy recorded on a target with MIDAIR's rules, check the
# result and compile it.
#   scripts/make-policy.sh rpi5|qemu
# In: qnx/image/secpol/system-<target>.policy  (secpolgenerate output from an image
#     built with an open policy after the whole demo ran; system services only)
#     qnx/image/secpol/midair.policy
# Out: build-image/<target>/policy.txt and policy.bin (secpolcompile)
set -euo pipefail
cd "$(dirname "$0")/.."
T="${1:-}"
case "$T" in rpi5|qemu) ;; *) echo "usage: $0 rpi5|qemu" >&2; exit 2 ;; esac
SYS="qnx/image/secpol/system-$T.policy"
if [ ! -f "$SYS" ]; then
    cat >&2 <<MSG
make-policy: $SYS is missing. Record it once on the target:
  1. scripts/build-${T}-image.sh --open      (image with an open policy, secpolgenerate running)
  2. boot it, run scripts/target-test.sh <target> --demo (every MIDAIR process does its work)
  3. copy /dev/secpolgenerate/policy from the target to $SYS and delete every
     rule for midair_* types from it (those come from midair.policy)
MSG
    exit 2
fi
OUT="build-image/$T"
mkdir -p "$OUT"
if grep -n "midair_" "$SYS" >/dev/null; then
    echo "make-policy: $SYS has midair_* rules: remove them (midair.policy is the only source)" >&2
    exit 1
fi
{ cat "$SYS"; echo; cat qnx/image/secpol/midair.policy
  [ -z "${MIDAIR_TEST_POLICY:-}" ] || cat qnx/image/secpol/target-test.policy; } > "$OUT/policy.txt"
python3 tools/policy_check.py --system "$OUT/policy.txt" --out "$OUT/policy_check.json"
if [ -n "${QNX_HOST:-}" ] && command -v secpolcompile >/dev/null; then
    secpolcompile -o "$OUT/policy.bin" "$OUT/policy.txt"
    echo "make-policy: $OUT/policy.bin"
else
    echo "make-policy: secpolcompile not found (source qnxsdp-env.sh); $OUT/policy.txt is ready" >&2
fi
