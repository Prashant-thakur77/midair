#!/usr/bin/env bash
# Build the MIDAIR boot image for the Raspberry Pi 5 from the BSP's own build file.
#   scripts/build-rpi5-image.sh --bsp-build <bsp>/images/<rpi5>.build [--open]
# The BSP build file is not copied into this repository; this script edits a copy of it:
#   - checks the BSP starts the hardware watchdog kicker (wdtkick) and keeps it,
#   - starts the GPIO server with the security type rpi_gpio_t,
#   - removes the BSP's own io-sock start (slm starts io-sock after lockoutd),
#   - appends qnx/image/rpi5/midair-start.build to the boot script and
#     qnx/image/rpi5/midair-files.build to the file list,
#   - runs mkifs. With --open the image boots with secpolgenerate to record the
#     system policy; otherwise build-image/rpi5/policy.txt (scripts/make-policy.sh rpi5) is enforced.
# Output: build-image/rpi5/midair-rpi5.build and ifs-rpi5.bin. Copy the image to the boot
# partition as the BSP README says, then run scripts/deploy.sh for /data/midair.
set -euo pipefail
cd "$(dirname "$0")/.."
BSP=""; OPEN=0
while [ $# -gt 0 ]; do
    case "$1" in
        --bsp-build) BSP="$2"; shift 2 ;;
        --open) OPEN=1; shift ;;
        *) echo "usage: $0 --bsp-build FILE [--open]" >&2; exit 2 ;;
    esac
done
[ -f "$BSP" ] || { echo "build-rpi5-image: give the BSP build file with --bsp-build" >&2; exit 2; }
command -v mkifs >/dev/null || { echo "build-rpi5-image: mkifs not found: source qnxsdp-env.sh" >&2; exit 2; }
OUT=build-image/rpi5
mkdir -p "$OUT"
grep -q '^[^#]*wdtkick' "$BSP" || { echo "build-rpi5-image: the BSP build file does not start wdtkick; MIDAIR keeps the hardware watchdog (ARCHITECTURE §5)" >&2; exit 1; }
grep -q '^[^#]*rpi_gpio' "$BSP" || echo "build-rpi5-image: the BSP build file starts no rpi_gpio server: the hardwired trip output needs one (docs/BRINGUP.md); trips still go out as GOOSE" >&2
grep -q '^[^#]*io-sock' "$BSP" || { echo "build-rpi5-image: no io-sock start line found to move" >&2; exit 1; }
python3 qnx/image/rpi5/edit_build.py "$BSP" "$OUT/midair-rpi5.build" "$OPEN"
if [ "$OPEN" = 0 ]; then
    scripts/make-policy.sh rpi5
fi
# the BSP keeps its own programs in install/ and prebuilt/ next to images/
ROOTS=(); BSPDIR="$(cd "$(dirname "$BSP")/.." && pwd)"
for d in install prebuilt; do [ -d "$BSPDIR/$d" ] && ROOTS+=("-r$BSPDIR/$d"); done
mkifs "${ROOTS[@]}" "$OUT/midair-rpi5.build" "$OUT/ifs-rpi5.bin"
mv -f procnto-smp-instr.sym startup-bcm2712-rpi5.sym "$OUT/" 2>/dev/null || true   # kept by [+keeplinked]
echo "build-rpi5-image: $OUT/ifs-rpi5.bin"
