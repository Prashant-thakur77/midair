#!/usr/bin/env bash
# Interoperability of MIDAIR's SV/GOOSE codecs with an independent IEC 61850
# implementation (libiec61850 example programs, built separately and run as
# external tools; none of their code is in this repository).
#
# Usage: scripts/interop.sh <libiec61850-examples-dir> [out-dir]
# Optional: TSHARK=/path/to/tshark also dissects MIDAIR's frames with Wireshark.
# Runs inside an unprivileged user+network namespace with a veth pair, so no
# root is needed. Logs go to evidence/interop/.
set -euo pipefail
cd "$(dirname "$0")/.."
EX="${1:?path to built libiec61850/examples}"
OUT="${2:-evidence/interop}"
mkdir -p "$OUT"
BIN="$PWD/build/host"
unshare -rn bash -s "$EX" "$OUT" "$BIN" <<'INNER'
set -euo pipefail
EX="$1"; OUT="$2"; BIN="$3"
ip link add v0 type veth peer name v1
ip link set v0 up; ip link set v1 up
stamp() { echo "# $(date -u +%Y-%m-%dT%H:%M:%SZ) $*"; }

# 1. MIDAIR SV -> their sv_subscriber
{
  stamp "MIDAIR inject (our SV encoder) -> libiec61850 sv_subscriber on a veth pair"
  timeout -s INT 3 "$EX/sv_subscriber/sv_subscriber" v1 > /tmp/svsub.$$ 2>&1 &
  sleep 0.5
  "$BIN/inject" v0 sv 8 0x4000 MIDAIR_F0
  wait || true
  cat /tmp/svsub.$$
  n=$(grep -c "svID=(MIDAIR_F0)" /tmp/svsub.$$ || true)
  echo "result: $n of 8 frames decoded by sv_subscriber"
  [ "$n" -eq 8 ] && echo "PASS" || echo "FAIL"
} > "$OUT/sv_midair_to_libiec61850.log"

# 2. their sv_publisher -> MIDAIR capture (our SV decoder)
{
  stamp "libiec61850 sv_publisher -> MIDAIR capture (our SV decoder)"
  "$BIN/capture" v1 3 20 "$OUT/sv_libiec61850_to_midair.pcap" > /tmp/cap1.$$ 2>&1 &
  sleep 0.3
  timeout -s INT 2 "$EX/sv_publisher/sv_publisher" v0 > /dev/null 2>&1 || true
  wait || true
  cat /tmp/cap1.$$
  n=$(grep -c "svID=svpub1" /tmp/cap1.$$ || true)
  bad=$(grep -o "rejected=[0-9]*" /tmp/cap1.$$ | cut -d= -f2)
  echo "result: $n frames decoded (2 ASDUs each), $bad rejected"
  [ "$n" -ge 5 ] && [ "$bad" -eq 0 ] && echo "PASS" || echo "FAIL"
} > "$OUT/sv_libiec61850_to_midair.log"

# 3. MIDAIR GOOSE -> their goose_subscriber (their subscriber is fixed to this gocbRef/APPID)
{
  stamp "MIDAIR inject (our GOOSE encoder, TRIP dataset) -> libiec61850 goose_subscriber"
  timeout -s INT 3 "$EX/goose_subscriber/goose_subscriber_example" v1 > /tmp/gsub.$$ 2>&1 &
  "$BIN/capture" v1 2.5 0 > /tmp/gcap.$$ 2>&1 &
  sleep 0.5
  INJECT_DST=01:0c:cd:01:00:01 "$BIN/inject" v0 trip 0x05 1000 'simpleIOGenericIO/LLN0$GO$gcbAnalogValues'
  wait || true
  cat /tmp/gsub.$$
  wire=$(grep -c "^GOOSE" /tmp/gcap.$$ || true)
  events=$(grep -c "GOOSE event" /tmp/gsub.$$ || true)
  valid_sq=$(grep -B4 "message is valid" /tmp/gsub.$$ | grep -o "sqNum: [0-9]*" | sort -u | wc -l)
  echo "frames on the wire (MIDAIR capture on the same interface): $wire"
  echo "goose_subscriber events: $events (its receiver can report a frame twice; a repeated sqNum is marked INVALID by its own duplicate check)"
  echo "result: $valid_sq of 3 distinct frames (sqNum 0,1,2) decoded and reported valid by goose_subscriber"
  [ "$valid_sq" -eq 3 ] && [ "$wire" -eq 3 ] && echo "PASS" || echo "FAIL"
} > "$OUT/goose_midair_to_libiec61850.log"

# 4. their goose_publisher -> MIDAIR capture (our GOOSE decoder)
{
  stamp "libiec61850 goose_publisher -> MIDAIR capture (our GOOSE decoder)"
  "$BIN/capture" v1 6 4 "$OUT/goose_libiec61850_to_midair.pcap" > /tmp/cap2.$$ 2>&1 &
  sleep 0.3
  "$EX/goose_publisher/goose_publisher_example" v0 > /dev/null 2>&1 || true
  wait || true
  cat /tmp/cap2.$$
  n=$(grep -c "gocbRef=simpleIOGenericIO" /tmp/cap2.$$ || true)
  echo "result: $n frames decoded"
  [ "$n" -ge 4 ] && echo "PASS" || echo "FAIL"
} > "$OUT/goose_libiec61850_to_midair.log"

# 5. pcap of MIDAIR frames for Wireshark
"$BIN/capture" v1 2 0 "$OUT/midair_frames.pcap" > /dev/null 2>&1 &
sleep 0.3
"$BIN/inject" v0 sv 4 0x4001 MIDAIR_F1 > /dev/null
"$BIN/inject" v0 trip 0x01 > /dev/null
"$BIN/inject" v0 vpres 1 0 0x5 > /dev/null
"$BIN/inject" v0 bkr 0xFE > /dev/null
wait || true
grep -h "^PASS\|^FAIL" "$OUT"/*.log
INNER

# 6. Wireshark's own dissectors on MIDAIR's frames
if [ -n "${TSHARK:-}" ]; then
  {
    echo "# $(date -u +%Y-%m-%dT%H:%M:%SZ) Wireshark dissectors on evidence/interop/midair_frames.pcap"
    "$TSHARK" --version 2>/dev/null | head -1
    "$TSHARK" -r "$OUT/midair_frames.pcap" 2>/dev/null
    "$TSHARK" -r "$OUT/midair_frames.pcap" -V -Y "sv || goose" 2>/dev/null | grep -E "svID|smpCnt|confRev|noASDU|gocbRef|datSet|goID|stNum|sqNum|timeAllowedtoLive|numDatSetEntries|bit-string|boolean|integer|APPID"
    total=$("$TSHARK" -r "$OUT/midair_frames.pcap" -Y "sv || goose" 2>/dev/null | wc -l)
    bad=$("$TSHARK" -r "$OUT/midair_frames.pcap" -Y "_ws.malformed || _ws.expert.severity >= warning" 2>/dev/null | wc -l)
    echo "result: $total SV/GOOSE frames dissected, $bad malformed or warning"
    [ "$total" -ge 8 ] && [ "$bad" -eq 0 ] && echo "PASS" || echo "FAIL"
  } > "$OUT/wireshark_dissect.log"
  tail -1 "$OUT/wireshark_dissect.log"
fi
