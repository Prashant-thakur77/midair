#!/usr/bin/env bash
# Cross-compile every MIDAIR process for QNX 8.0.
#   scripts/build-qnx.sh [aarch64|x86_64]    (default aarch64: Raspberry Pi 5; x86_64: the QEMU image)
# Needs the QNX SDP 8.0 environment: source <sdp>/qnxsdp-env.sh first (QNX_HOST, QNX_TARGET).
# Pi 5 only: set MIDAIR_RPI_GPIO_INCLUDE to the directory holding sys/rpi_gpio.h from the
# rpi-gpio project, or lockoutd is built without the hardwired trip output (it warns).
# Output: build-qnx-<arch>/qnx/{lockoutd,samplerd,feederd,edged,linecheck,recorder,bkrctl,mdstat}
set -euo pipefail
cd "$(dirname "$0")/.."
ARCH="${1:-aarch64}"
case "$ARCH" in aarch64|x86_64) ;; *) echo "usage: $0 [aarch64|x86_64]" >&2; exit 2 ;; esac
if [ -z "${QNX_HOST:-}" ] || [ -z "${QNX_TARGET:-}" ] || [ ! -x "${QNX_HOST}/usr/bin/qcc" ]; then
    echo "build-qnx: QNX SDP 8.0 not found. Source <sdp>/qnxsdp-env.sh (sets QNX_HOST, QNX_TARGET)." >&2
    exit 2
fi
EXTRA=(); DIR="build-qnx-$ARCH"
# MIDAIR_FAULT_HOOKS=ON: the evaluation build, in its own directory, never in an image for service
if [ "${MIDAIR_FAULT_HOOKS:-}" = ON ]; then EXTRA+=(-DMIDAIR_FAULT_HOOKS=ON); DIR="$DIR-eval"; fi
[ -n "${MIDAIR_RPI_GPIO_INCLUDE:-}" ] && EXTRA+=("-DMIDAIR_RPI_GPIO_INCLUDE=${MIDAIR_RPI_GPIO_INCLUDE}")
cmake -S . -B "$DIR" -DCMAKE_TOOLCHAIN_FILE="qnx/cmake/qnx-$ARCH.cmake" -DCMAKE_BUILD_TYPE=Release "${EXTRA[@]}"
cmake --build "$DIR" -j"$(nproc)"
"$QNX_HOST/usr/bin/qcc" -V 2>&1 | head -n 3 > "$DIR/qcc-version.txt" || true
ls -l "$DIR"/qnx/{lockoutd,samplerd,feederd,edged,linecheck,recorder,bkrctl,mdstat,tryopen}
