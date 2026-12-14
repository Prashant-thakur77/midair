# The film's picture (Remotion 4.0.541)

```bash
npm i
npm run studio                                               # preview and scrub
npx remotion still src/index.ts Film out/f.jpg --frame=300   # check a frame
npm run render                                               # 1080p picture (out/film.mp4)
npx remotion still src/index.ts Thumbnail ../out/thumb.png   # thumbnail
```

- `film.json` is the whole film: theme, scenes in order with durations (seconds, set from the voice by
  `../tools/vo_timeline.py --write`), transitions and overlays.
- Media is in `public/`: the HMI capture (`captures/`), `figures.json` and `storm.json` (written by
  `../build_narration.py` from `evidence/`), captions.
- 3D needs WebGL: `remotion.config.ts` sets the `angle-egl` renderer.
