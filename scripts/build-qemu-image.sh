#!/usr/bin/env bash
# Build the QNX 8.0 x86_64 QEMU image a reviewer boots (scripts/run-qemu.sh).
#   scripts/build-qemu-image.sh           policy enforced (needs qnx/image/secpol/system-qemu.policy)
#   scripts/build-qemu-image.sh --eval    evaluation image for host/eval/faults_target.py: fault hooks, both builds,
#                                         open policy; output in build-image/qemu/vm-eval
#   scripts/build-qemu-image.sh --open    open policy with secpolgenerate, to record the system part
# Needs the QNX SDP 8.0 environment (mkqnximage, qcc). Output in build-image/qemu/vm.
set -euo pipefail
cd "$(dirname "$0")/.."
OPEN=0; EVAL=0
[ "${1:-}" = "--open" ] && { OPEN=1; shift; }
[ "${1:-}" = "--eval" ] && { OPEN=1; EVAL=1; shift; }
command -v mkqnximage >/dev/null || { echo "build-qemu-image: mkqnximage not found: source qnxsdp-env.sh" >&2; exit 2; }
REPO="$PWD"
OUT="$REPO/build-image/qemu"
VM="$OUT/vm"; [ "$EVAL" = 0 ] || VM="$OUT/vm-eval"
mkdir -p "$VM/local/snippets" "$OUT/etc"
if [ "$EVAL" = 1 ]; then
    MIDAIR_FAULT_HOOKS=ON scripts/build-qnx.sh x86_64
    BIN="$REPO/build-qnx-x86_64-eval/qnx"
else
    scripts/build-qnx.sh x86_64
    BIN="$REPO/build-qnx-x86_64/qnx"
fi
python3 -m host.eval.target_conf --out "$OUT/etc"
python3 qnx/image/gen_slm.py --check
cp qnx/image/slm-qemu.xml "$OUT/etc/slm.xml"
python3 -m host.hmi.stage --out "$OUT"           # the HMI (hmi/dist) and the evidence it links to
SLM_BIN="$(find "$QNX_TARGET/x86_64" -type f -name slm -perm -u+x | head -n 1)"
[ -n "$SLM_BIN" ] || { echo "build-qemu-image: slm not found under \$QNX_TARGET/x86_64" >&2; exit 2; }
# /data/midair: binaries and settings read-only; lock file, logs, records and run state
# writable only by the process that owns them (uids in qnx/image/secpol/midair.policy).
{
  echo "# MIDAIR files (scripts/build-qemu-image.sh)"
  echo "[uid=0 gid=0 dperms=755 type=dir] midair"
  echo "[uid=0 gid=0 dperms=755 type=dir] midair/bin"
  echo "[uid=0 gid=2000 dperms=750 type=dir] midair/etc"
  echo "[uid=2001 gid=2000 dperms=770 type=dir] midair/log"
  echo "[uid=2001 gid=2000 dperms=770 type=dir] midair/run"
  echo "[uid=2006 gid=2000 dperms=750 type=dir] midair/events"
  echo "[uid=2001 gid=2000 dperms=700 type=dir] midair/lock"
  for b in lockoutd samplerd feederd edged linecheck recorder bkrctl mdstat tryopen; do
      echo "[uid=0 gid=0 perms=555] midair/bin/$b=$BIN/$b"
  done
  for opt in crewd labeller; do
      [ -x "$BIN/$opt" ] && echo "[uid=0 gid=0 perms=555] midair/bin/$opt=$BIN/$opt"
  done
  echo "[uid=0 gid=0 perms=555] midair/bin/slm=$SLM_BIN"
  for f in feeders.conf farend.conf slm.xml site.json spans_F1.txt spans_F2.txt spans_F3.txt; do
      echo "[uid=0 gid=2000 perms=440] midair/etc/$f=$OUT/etc/$f"
  done
  echo "[uid=2001 gid=2000 perms=400] midair/etc/crew.txt=$OUT/etc/crew.txt"
  if [ "$EVAL" = 1 ]; then
      echo "[uid=0 gid=0 perms=555] midair/bin/midair_mono=$BIN/midair_mono"
      echo "[uid=0 gid=0 perms=555] midair/bin/start-arm=$REPO/qnx/image/qemu/start-arm"
      echo "[uid=0 gid=2000 perms=440] midair/etc/slm-isolated.xml=$REPO/qnx/image/slm-qemu.xml"
      echo "[uid=0 gid=2000 perms=440] midair/etc/slm-monolith.xml=$REPO/qnx/image/slm-qemu-mono.xml"
  fi
  # the HMI and its evidence files: read-only, served by crewd
  for top in www evidence; do
      (cd "$OUT" && find "$top" -type d | sort) | while read -r d; do
          echo "[uid=0 gid=0 dperms=555 type=dir] midair/$d"
      done
      (cd "$OUT" && find "$top" -type f | sort) | while read -r f; do
          echo "[uid=0 gid=0 perms=444] midair/$f=$OUT/$f"
      done
  done
} > "$VM/local/snippets/data_files.custom"
cp "qnx/image/qemu/post_start$([ "$EVAL" = 0 ] || echo _eval).custom" "$VM/local/snippets/post_start.custom"
# QNX 8.0 accepts a run mask of several cores only if startup declared them as a cluster:
# cores 1-3 for protection (RT_CORES_PROTECTION in qnx/common/rt.h)
echo '#define __STARTUP_OPTS__ -c prot:0xe' > "$VM/local/snippets/definitions.custom"
printf '# slm needs libexpat at boot (scripts/build-qemu-image.sh)\nlibexpat.so.2=usr/lib/libexpat.so.2\n' \
    > "$VM/local/snippets/ifs_files.custom"
ARGS=(--noprompt --type=qemu --arch=x86_64 --hostname=midair --ip=dhcp --ram=2G --cpu=4 --graphics=no)
if [ "$OPEN" = 1 ]; then
    ARGS+=(--secpol=open)
else
    scripts/make-policy.sh qemu
    ARGS+=(--secpol=secure "--policy=$OUT/policy.txt")
fi
cd "$VM"
mkqnximage "${ARGS[@]}" --build "$@"
echo "build-qemu-image: done. Boot with scripts/run-qemu.sh"
