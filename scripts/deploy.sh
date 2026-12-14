#!/usr/bin/env bash
# Install MIDAIR on a Raspberry Pi 5 running QNX 8.0 (the Quick Start Target Image or the
# MIDAIR boot image), over ssh, into /data/midair.
#   scripts/deploy.sh HOST [--rig]     (--rig: F1 is wired to the table-top rig; the HMI then calls it physical)
# Builds for aarch64 first (scripts/build-qnx.sh). Writes the settings for the demo feeder set
# (host/eval/target_conf.py), the SLM file, and the HMI (build it first: cd hmi && npm ci && npm run build). On the QSTI, start it by hand:
#   ssh root@HOST 'on -T slm_t slm -R 20/min /data/midair/etc/slm.xml &'
# (the MIDAIR boot image starts it at boot).
set -euo pipefail
cd "$(dirname "$0")/.."
HOST="${1:-}"; [ -n "$HOST" ] || { echo "usage: $0 HOST [--rig]" >&2; exit 2; }
RIG=(); [ "${2:-}" = "--rig" ] && RIG=(--rig)
scripts/build-qnx.sh aarch64
STAGE=build-image/rpi5/stage
rm -rf "$STAGE"; mkdir -p "$STAGE/bin" "$STAGE/etc"
for b in lockoutd samplerd feederd edged linecheck recorder bkrctl mdstat tryopen crewd labeller; do
    [ -x "build-qnx-aarch64/qnx/$b" ] && cp "build-qnx-aarch64/qnx/$b" "$STAGE/bin/"
done
python3 -m host.eval.target_conf --out "$STAGE/etc" "${RIG[@]}"
rm -f "$STAGE/etc/demo.mdw"                      # stays on the host: svpub plays it
python3 qnx/image/gen_slm.py --check
cp qnx/image/slm-rpi5.xml "$STAGE/etc/slm.xml"
python3 -m host.hmi.stage --out "$STAGE"         # the HMI (hmi/dist) and the evidence it links to
SSH=(ssh -o BatchMode=yes "root@$HOST")
"${SSH[@]}" "mkdir -p /data/midair/bin /data/midair/etc /data/midair/log /data/midair/run /data/midair/events /data/midair/lock"
scp -q "$STAGE"/bin/* "root@$HOST:/data/midair/bin/"
scp -q "$STAGE"/etc/* "root@$HOST:/data/midair/etc/"
"${SSH[@]}" "rm -rf /data/midair/www /data/midair/evidence"
scp -q -r "$STAGE/www" "$STAGE/evidence" "root@$HOST:/data/midair/"
"${SSH[@]}" "chmod 555 /data/midair/bin/*; chgrp 2000 /data/midair/etc/*; chmod 440 /data/midair/etc/*;
  chown 2001:2000 /data/midair/etc/crew.txt; chmod 400 /data/midair/etc/crew.txt;
  chown 2001:2000 /data/midair/lock /data/midair/log /data/midair/run; chmod 700 /data/midair/lock;
  chmod 770 /data/midair/log /data/midair/run; chown 2006:2000 /data/midair/events; chmod 750 /data/midair/events;
  chown -R 0:0 /data/midair/www /data/midair/evidence; chmod -R a+rX,go-w /data/midair/www /data/midair/evidence"
echo "deploy: installed in root@$HOST:/data/midair"
