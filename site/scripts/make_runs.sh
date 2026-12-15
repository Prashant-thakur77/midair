#!/usr/bin/env sh
# The site's real-run assets: the control-room screen recording (made by video/capture/hmi_take.py on the
# host build) cut down for the web, its poster, and the timed terminal runs from evidence/casts/.
#   sh site/scripts/make_runs.sh
set -eu
cd "$(dirname "$0")/../.."
src=video/film/public/captures/hmi.mp4
out=site/public/runs
mkdir -p "$out"
if [ -f "$src" ]; then
  ffmpeg -v error -y -i "$src" -vf "scale=1280:-2" -c:v libx264 -preset slow -crf 27 -pix_fmt yuv420p \
    -movflags +faststart -an "$out/hmi.mp4"
  ffmpeg -v error -y -ss 17.5 -i "$src" -frames:v 1 -vf "scale=1280:-2" -c:v libwebp -quality 82 "$out/hmi-poster.webp"
  cp video/film/public/captures/hmi.marks.json "$out/hmi.marks.json"
fi
cp evidence/casts/*.json "$out/"
ls -la "$out"
