#!/bin/sh
# Build the detector engine and the labeller's model to WebAssembly for the site's in-browser replay.
# Needs zig (any 0.13+): ZIG="python -m ziglang" sh site/wasm/build.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
ZIG=${ZIG:-zig}
out="$root/site/public/relay/mdetect.wasm"
mkdir -p "$(dirname "$out")"
$ZIG cc -target wasm32-wasi -mexec-model=reactor -O2 -std=c11 -Wall -Wextra -Werror \
    -ffp-contract=off -I"$root/qnx/detect" -I"$root/qnx/labeller" -Wl,-z,stack-size=1048576 -Wl,--strip-all \
    "$here/glue.c" "$root"/qnx/detect/*.c "$root/qnx/labeller/mlp.c" -o "$out"
ls -l "$out"
