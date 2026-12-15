#!/usr/bin/env sh
# The real control-room app (hmi/) on the site, replaying a session recorded from the real relay.
#   python3 tools/record_hmi_session.py      # records build/hmi-session/ (host build, simulated feeder)
#   (cd hmi && npm run build:replay)         # the HMI built to play it, under /control-room/
#   sh site/scripts/make_control_room.sh     # copies both into site/public/control-room/
set -eu
cd "$(dirname "$0")/../.."
app=hmi/dist-replay
ses=build/hmi-session
out=site/public/control-room
[ -f "$app/index.html" ] || { echo "no $app: run (cd hmi && npm run build:replay)"; exit 1; }
[ -f "$ses/session.json" ] || { echo "no $ses: run python3 tools/record_hmi_session.py"; exit 1; }
rm -rf "$out"
mkdir -p "$out"
cp -r "$app"/. "$out"/
cp "$ses/session.json" "$out/session.json"
[ -f "$ses/site.json" ] && cp "$ses/site.json" "$out/site.json"
# the event records: every event.json, and the COMTRADE files of the break (the others are large)
( cd "$ses" && find events -name event.json ) | while read -r f; do mkdir -p "$out/$(dirname "$f")"; cp "$ses/$f" "$out/$f"; done
for d in "$ses"/events/*/*break*; do
  [ -d "$d" ] || continue
  rel=${d#"$ses"/}
  cp "$d"/record.cfg "$d"/record.dat "$out/$rel/" 2>/dev/null || true
done
# the evidence files its screens open
python3 - "$out" <<'PY'
import json, os, shutil, sys
out = sys.argv[1]
files = [f["path"] for f in json.load(open("hmi/src/evidence-files.json"))["files"]] + ["coverage/coverage.json"]
for p in files:
    src = os.path.join("evidence", p)
    if os.path.exists(src):
        os.makedirs(os.path.dirname(os.path.join(out, "evidence", p)), exist_ok=True)
        shutil.copy(src, os.path.join(out, "evidence", p))
PY
# every screen's address serves the app, so a reload or a shared link works
for r in network fall phasors events lockout ticket evidence coverage; do
  mkdir -p "$out/$r"
  cp "$out/index.html" "$out/$r/index.html"
done
du -sh "$out"
