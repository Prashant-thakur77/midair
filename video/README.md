# The MIDAIR film

Everything in the film is rebuilt from this folder. A changed line or a new capture means re-running commands, not
re-editing a timeline.

| Step | Command (from `video/`) | Writes |
|---|---|---|
| 1. Capture the real HMI | `python capture/hmi_take.py` (starts the host stack in a network namespace) | `film/public/captures/hmi.mp4`, `hmi.marks.json`, `hmi.events.json` |
| 1b. Capture the workspace take | `node capture/ws_take.mjs` (serve `site/dist` first: `cd ../site && npm run preview`) | `film/public/captures/ws.mp4`, `ws.events.json` |
| 2. Fill the narration and figures from evidence | `python build_narration.py` | `narration.json`, `film/public/figures.json`, `film/public/storm.json` |
| 3. Voice takes (GPU venv) | `~/.venvs/tts/bin/python tools/tts_takes.py narration.json --ref refs/voice_a.wav --only <A ids>`, then again with `voice_b.wav` and the B ids | `narration/takes/` |
| 4. Place the voice, set scene lengths | `python tools/vo_timeline.py narration.json narration/takes --film film/film.json --write` | `narration/vo_full.wav`, `timeline.json`, `script.txt` |
| 5. Captions | `~/.venvs/tts/bin/python tools/captions.py narration/vo_full.wav narration/script.txt --out film/public/captions` | `captions.json`, `film.srt`, `karaoke.ass` |
| 6. Music and cues | `python audio/compose.py` | `audio/music/bed.wav`, `audio/sfx_cues.json` |
| 7. Effects | `python tools/sfx_synth.py kit audio/sfx && python tools/sfx_synth.py track audio/sfx_cues.json audio/sfx_track.wav` | `audio/sfx_track.wav` |
| 8. Picture | `cd film && npm i && npm run render` | `film/out/film.mp4` |
| 9. Mix | `python tools/mix.py mix.json --mux film/out/film.mp4 out/mixed.mp4` | `out/mixed.mp4` (-14 LUFS) |
| 10. Burn captions | `~/.venvs/tts/bin/python tools/karaoke_burn.py --film out/mixed.mp4 --cues film/public/captions/film.srt --out out/midair.mp4 --font-file <Inter> --accent 2DD4BF` | `out/midair.mp4` |
| 11. Check | `python tools/qa_video.py out/midair.mp4 --limit 180 --scenes film/film.json` | report |

`python build_narration.py --check` fails if a claim the narration needs is missing or a "holds" rule is broken.

Honesty rules the film follows: the 3D world is a built scene, labelled; every product shot is the real HMI from the
host build on a simulated feeder, labelled, with speed changes labelled; no rig footage exists, so none is shown;
every number comes from `evidence/` through the claim keys.
