#!/usr/bin/env bash
# Download the firmware toolchain and SDKs into .deps/ (not committed).
#   ARM GNU Toolchain 14.2.rel1 (arm-none-eabi)       -> .deps/arm-gnu-toolchain
#   CMSIS 5.9.0 core headers (Apache-2.0)              -> .deps/CMSIS_5
#   STM32H7 CMSIS device headers v1.10.4 (Apache-2.0)   -> .deps/cmsis_device_h7
#   STM32H7 HAL driver v1.11.3 (BSD-3-Clause)          -> .deps/stm32h7xx_hal_driver
#   Raspberry Pi Pico SDK 2.1.0 (BSD-3-Clause)         -> .deps/pico-sdk
# Each archive is checked against the SHA-256 recorded below.
set -euo pipefail
cd "$(dirname "$0")/.."
D=.deps
mkdir -p "$D/dl"

fetch() {   # name url sha256 strip
  local name=$1 url=$2 sum=$3 strip=${4:-1}
  local file="$D/dl/$(basename "$url")"
  [ -d "$D/$name" ] && { echo "have $name"; return; }
  [ -f "$file" ] || curl -fL --retry 3 -o "$file.part" "$url" && { [ -f "$file" ] || mv "$file.part" "$file"; }
  local got
  got=$(sha256sum "$file" | cut -d' ' -f1)
  if [ -n "$sum" ] && [ "$got" != "$sum" ]; then
    echo "checksum mismatch for $file: $got" >&2; exit 1
  fi
  mkdir -p "$D/$name"
  tar -xf "$file" -C "$D/$name" --strip-components="$strip"
  echo "$got  $name"
}

fetch arm-gnu-toolchain \
  https://developer.arm.com/-/media/Files/downloads/gnu/14.2.rel1/binrel/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi.tar.xz \
  62a63b981fe391a9cbad7ef51b17e49aeaa3e7b0d029b36ca1e9c3b2a9b78823
fetch CMSIS_5 https://github.com/ARM-software/CMSIS_5/archive/refs/tags/5.9.0.tar.gz 9ce693dd15c41f02506adda79323c077912b3211303ca0d9b28b8ebe735a7031
fetch cmsis_device_h7 https://github.com/STMicroelectronics/cmsis_device_h7/archive/refs/tags/v1.10.4.tar.gz \
  9f6bf5b121889cd17c709aa31b747762dfcb40978e8a9770c69726273903a236
fetch stm32h7xx_hal_driver https://github.com/STMicroelectronics/stm32h7xx_hal_driver/archive/refs/tags/v1.11.3.tar.gz \
  1091557529fbcf4a1ae1486b66e9b02ad4d0006307b15b35d8d806fa44fffb3c
fetch pico-sdk https://github.com/raspberrypi/pico-sdk/archive/refs/tags/2.1.0.tar.gz 5e3abc511955dd2179809d0c33f05fe6f94544d8d0ca436842e6638bb655d4d2
echo "firmware deps ready in $D"
