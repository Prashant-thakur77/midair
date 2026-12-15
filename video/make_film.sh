#!/usr/bin/env bash
# Picture, mix, burned captions, 720p copy and QA, from the sources in this folder (steps 8-11 of README.md).
set -euo pipefail
cd "$(dirname "$0")"
TTS=${TTS_PY:-$HOME/.venvs/tts/bin/python}
mkdir -p out
(cd film && npm run render -- --concurrency=8)
python3 - <<'PY'   # the mix runs as long as the placed voice timeline
import json
t = json.load(open("narration/timeline.json"))["duration"]
m = json.load(open("mix.json")); m["duration"] = t
for x in m["music"]: x["end"] = t
json.dump(m, open("mix.json", "w"), indent=1)
PY
python3 tools/mix.py mix.json --mux film/out/film.mp4 out/mixed.mp4
"$TTS" tools/karaoke_burn.py --film out/mixed.mp4 --cues film/public/captions/film.srt --out out/midair.mp4 \
  --font-file fonts/Inter.ttf --weight 800 --accent 2DD4BF --size 58
ffmpeg -v error -y -i out/midair.mp4 -vf scale=1280:720 -c:v libx264 -preset slow -crf 27 -c:a aac -b:a 128k \
  -movflags +faststart out/midair-720p.mp4
(cd film && npx remotion still src/index.ts Thumbnail ../out/thumb.png)
python3 tools/qa_video.py out/midair.mp4 --limit 180 --scenes film/film.json --vo narration/vo_full.wav
ls -la out/midair.mp4 out/midair-720p.mp4 out/thumb.png
