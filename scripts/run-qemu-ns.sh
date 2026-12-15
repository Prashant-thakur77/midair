#!/usr/bin/env bash
# Boot the MIDAIR QNX 8.0 image in QEMU and play the falling wire at it, without sudo.
#   scripts/run-qemu-ns.sh [COMMAND...]   default COMMAND: the demo, writing evidence/target/qemu/demo.json
# QEMU, its tap and the station bus live in a private network namespace (unshare -rn), so the raw
# sampled-value and GOOSE frames reach the guest at layer 2 and need no privileges on the host.
# Needs: an image built with a fixed address:
#   MIDAIR_TEST_POLICY=1 scripts/build-qemu-image.sh --ip=10.77.0.2 --root=yes \
#       --ssh-ident=$PWD/build-image/qemu/id_ed25519.pub
# (ssh-keygen -t ed25519 -N '' -f build-image/qemu/id_ed25519 makes the key)
# COMMAND runs inside the namespace with MIDAIR_IP, MIDAIR_IF and MIDAIR_QMON (QEMU monitor socket) set.
set -euo pipefail
cd "$(dirname "$0")/.."
IP="${MIDAIR_IP:-10.77.0.2}"
OUT="$PWD/${MIDAIR_VM:-build-image/qemu/vm}/output"
[ -f "$OUT/ifs.bin" ] || { echo "run-qemu-ns: no image in $OUT: run scripts/build-qemu-image.sh first" >&2; exit 2; }
if [ "${MIDAIR_NS:-}" != 1 ]; then exec unshare -rn env MIDAIR_NS=1 "$0" "$@"; fi
mkdir -p build/qemu
LOG="$PWD/${MIDAIR_CONSOLE:-build/qemu/console.log}"; : > "$LOG"
MON="$(mktemp -u /tmp/midair-qmon.XXXXXX)"      # QEMU monitor: scripts/qemu-proof.sh cuts the power with it
ip link set lo up
ip link add br0 type bridge; ip tuntap add tap0 mode tap; ip link set tap0 master br0
ip addr add "${IP%.*}.1/24" dev br0; ip link set tap0 up; ip link set br0 up
DISK="$OUT/disk-qemu"; FMT=raw
[ -f "$DISK" ] || { DISK="$OUT/disk-qemu.vmdk"; FMT=vmdk; }
qemu-system-x86_64 -enable-kvm -cpu host -smp 4 -m "${MIDAIR_RAM:-2G}" -snapshot -kernel "$OUT/ifs.bin" \
    -drive "file=$DISK,format=$FMT,if=ide,id=drv0" \
    -netdev tap,id=net0,ifname=tap0,script=no,downscript=no -device virtio-net-pci,netdev=net0,mac=52:54:00:77:00:02 \
    -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 \
    -display none -monitor "unix:$MON,server,nowait" -serial "file:$LOG" &
QPID=$!
trap 'kill $QPID 2>/dev/null || true; rm -f "$MON"' EXIT INT TERM
echo "run-qemu-ns: booting QNX (console in $LOG)"
up=0
for _ in $(seq 1 ${MIDAIR_WAIT:-120}); do
    kill -0 $QPID 2>/dev/null || { echo "run-qemu-ns: QEMU exited" >&2; exit 1; }
    curl -sf -m 2 "http://$IP:8080/api/state" >/dev/null && { up=1; break; }
    sleep 1
done
export MIDAIR_IP="$IP" MIDAIR_IF=br0 MIDAIR_QMON="$MON"
if [ $# -gt 0 ]; then "$@"; exit; fi
[ $up = 1 ] || { echo "run-qemu-ns: crewd does not answer on $IP:8080; see $LOG" >&2; exit 1; }
mkdir -p evidence/target/qemu
python3 -m host.eval.demo --target "$IP" --if br0 --out evidence/target/qemu/demo.json
