#!/usr/bin/env bash
# Boot the MIDAIR QEMU image and play the falling wire at it.
#   scripts/run-qemu.sh            boot, wait for the relay, close the feeders, play the demo
#   scripts/run-qemu.sh --boot     boot only (play later with host.eval.demo --target IP --if IFACE)
# Needs: the QNX SDP 8.0 environment (source qnxsdp-env.sh: mkqnximage), QEMU, an image from
# scripts/build-qemu-image.sh, and the host build (cmake -B build && cmake --build build) for svpub.
# svpub writes raw Ethernet frames, so it runs under sudo (you are asked for your password once).
# The control-room screen is at http://<VM IP>:8080/ while the VM runs. Ctrl-C stops the VM.
set -euo pipefail
cd "$(dirname "$0")/.."
BOOT_ONLY=0; [ "${1:-}" = "--boot" ] && BOOT_ONLY=1
VM=build-image/qemu/vm
[ -d "$VM" ] || { echo "run-qemu: no image in $VM: run scripts/build-qemu-image.sh first" >&2; exit 2; }
command -v mkqnximage >/dev/null || { echo "run-qemu: mkqnximage not found: source qnxsdp-env.sh" >&2; exit 2; }
[ -x build/host/svpub ] || { echo "run-qemu: build/host/svpub missing: build the host tools first" >&2; exit 2; }
mkdir -p build/qemu
LOG="$PWD/build/qemu/console.log"
( cd "$VM" && exec mkqnximage --run ) > "$LOG" 2>&1 &
QPID=$!
trap 'kill $QPID 2>/dev/null || true' EXIT INT TERM
echo "run-qemu: booting (console in $LOG)"
IP=""
for _ in $(seq 1 120); do
    IP="$(cd "$VM" && mkqnximage --getip 2>/dev/null | grep -Eo '([0-9]{1,3}\.){3}[0-9]{1,3}' | head -n 1 || true)"
    [ -n "$IP" ] && break
    kill -0 $QPID 2>/dev/null || { echo "run-qemu: QEMU exited; see $LOG" >&2; exit 1; }
    sleep 1
done
[ -n "$IP" ] || { echo "run-qemu: no IP from mkqnximage --getip after 120 s" >&2; exit 1; }
# the station bus: the host interface that reaches the VM (the bridge or tap QEMU is on)
IFACE="${MIDAIR_QEMU_IF:-$(ip -o route get "$IP" | sed -n 's/.* dev \([^ ]*\).*/\1/p')}"
echo "run-qemu: VM at $IP, station bus on host interface $IFACE"
for _ in $(seq 1 90); do
    curl -sf "http://$IP:8080/api/state" >/dev/null && break
    sleep 1
done
curl -sf "http://$IP:8080/api/state" >/dev/null || { echo "run-qemu: crewd does not answer on $IP:8080" >&2; exit 1; }
echo "run-qemu: relay up. Control room: http://$IP:8080/"
if [ $BOOT_ONLY = 0 ]; then
    sudo -v
    mkdir -p "evidence/target/qemu"
    python3 -m host.eval.demo --target "$IP" --if "$IFACE" --sudo --out evidence/target/qemu/demo.json
fi
echo "run-qemu: VM running; Ctrl-C to stop it"
wait $QPID
