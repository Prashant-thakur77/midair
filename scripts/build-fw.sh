#!/usr/bin/env bash
# Build both firmware images: build-fw/station/station.{elf,bin} (NUCLEO-H743ZI2)
# and build-fw/farend/farend.{elf,uf2} (W5500-EVB-Pico). Needs scripts/fetch-fw-deps.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
[ -d .deps/arm-gnu-toolchain ] || scripts/fetch-fw-deps.sh
cmake -S firmware/station -B build-fw/station -DCMAKE_TOOLCHAIN_FILE="$PWD/firmware/cmake/arm-none-eabi.cmake" >/dev/null
cmake --build build-fw/station -j
cmake -S firmware/farend -B build-fw/farend -Wno-dev >/dev/null
cmake --build build-fw/farend -j
ls -l build-fw/station/station.bin build-fw/farend/farend.uf2
