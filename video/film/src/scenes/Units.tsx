import React from "react";
import { AbsoluteFill, useCurrentFrame, useVideoConfig } from "remotion";
import { T } from "../theme";
import { OUT, ramp } from "../lib/anim";
import { fig, figText, fillFigs } from "../figures";

/** One dot per trial or per break, filled in the order they were counted; misses drawn in the same grid as wins.
 *  Every count is a key in figures.json ("faults.hmi_crash.monolith.dead" gives 9 of 50). */
type Seg = { key?: string; rest?: string; n?: number; color: string; label: string };
type Grid = { label: string; sub?: string; cols: number; size?: number; at: number; fill?: number; segments: Seg[]; totalKey?: string };
type Bar = { label: string; key: string; maxKey: string; ours?: boolean; at: number; note?: string };
export type UnitsProps = { title?: string; grids?: Grid[]; bars?: Bar[]; footnote?: string; layout?: "rows" | "split"; dur: number };

const resolve = (g: Grid): { n: number; color: string; label: string }[] => {
  const total = g.totalKey ? Number(figText(g.totalKey).split("/")[1] ?? fig(g.totalKey)) : 0;
  let used = 0;
  return g.segments.map((s) => {
    let n = s.n ?? 0;
    if (s.key) n = fig(s.key);
    if (s.rest) n = total - used;
    used += n;
    return { n, color: s.color, label: s.label.replace("{n}", n.toLocaleString("en-US")) };
  });
};

export const Units: React.FC<UnitsProps> = (p) => {
  const f = useCurrentFrame();
  const { fps } = useVideoConfig();
  return (
    <AbsoluteFill style={{ padding: `${T.safeY + 40}px ${T.safeX}px 260px`, fontFamily: T.font, color: T.fg, justifyContent: "center" }}>
      {p.title && <div style={{ position: "absolute", left: T.safeX, top: T.safeY - 20, fontFamily: T.monoFont, fontSize: T.label, letterSpacing: 4,
        textTransform: "uppercase", color: T.accent, opacity: ramp(f, 0, 10) }}>{p.title}</div>}
      <div style={{ display: "flex", flexDirection: p.layout === "split" ? "row" : "column", gap: p.layout === "split" ? 80 : 46, marginTop: 34 }}>
        {(p.grids ?? []).map((g, gi) => <GridView key={gi} g={g} f={f} fps={fps} />)}
        {p.bars && (
          <div style={{ flex: 1, display: "flex", flexDirection: "column", gap: 26, justifyContent: "center" }}>
            {p.bars.map((b, i) => {
              const a = Math.round(b.at * fps);
              const v = fig(b.key), max = fig(b.maxKey);
              const u = ramp(f, a, Math.round(fps * 0.9), OUT);
              return (
                <div key={i} style={{ opacity: ramp(f, a - 4, 8) }}>
                  <div style={{ display: "flex", justifyContent: "space-between", fontSize: 32, fontWeight: b.ours ? 700 : 500,
                    color: b.ours ? T.accent : T.fg }}>
                    <span>{b.label}</span>
                    <span style={{ fontFamily: T.monoFont, fontVariantNumeric: "tabular-nums" }}>{Math.round(v * u).toLocaleString("en-US")}
                      <span style={{ color: T.muted, fontWeight: 400 }}> of {max.toLocaleString("en-US")}</span></span>
                  </div>
                  <div style={{ height: 18, background: "#18243a", borderRadius: 9, marginTop: 8, overflow: "hidden" }}>
                    <div style={{ height: 18, width: `${(100 * v * u) / max}%`, background: b.ours ? T.accent : "#7b8aa3", borderRadius: 9 }} />
                  </div>
                  {b.note && <div style={{ fontSize: 26, color: T.muted, marginTop: 6 }}>{b.note}</div>}
                </div>
              );
            })}
          </div>
        )}
      </div>
      {p.footnote && <div style={{ position: "absolute", left: T.safeX, right: T.safeX, bottom: 190, fontSize: 26, color: T.muted,
        opacity: ramp(f, 12, 12), lineHeight: 1.35 }}>{fillFigs(p.footnote)}</div>}
    </AbsoluteFill>
  );
};

const GridView: React.FC<{ g: Grid; f: number; fps: number }> = ({ g, f, fps }) => {
  const segs = resolve(g);
  const total = segs.reduce((a, s) => a + s.n, 0);
  const size = g.size ?? 22, gap = Math.max(3, Math.round(size * 0.28));
  const a = Math.round(g.at * fps), dur = Math.round((g.fill ?? 1.3) * fps);
  const shown = Math.floor(total * ramp(f, a, dur, OUT));
  const dots: { c: string; on: boolean }[] = [];
  let i = 0;
  for (const s of segs) for (let j = 0; j < s.n; j++, i++) dots.push({ c: s.color, on: i < shown });
  let run = 0;
  return (
    <div style={{ opacity: ramp(f, a - 6, 8), translate: `0 ${(1 - ramp(f, a - 6, 12)) * 12}px` }}>
      <div style={{ fontSize: 40, fontWeight: 700, letterSpacing: -0.5 }}>{fillFigs(g.label)}</div>
      {g.sub && <div style={{ fontSize: 28, color: T.muted, marginTop: 4 }}>{fillFigs(g.sub)}</div>}
      <div style={{ display: "grid", gridTemplateColumns: `repeat(${g.cols}, ${size}px)`, gap, marginTop: 18 }}>
        {dots.map((d, k) => (
          <div key={k} style={{ width: size, height: size, borderRadius: size / 2, background: d.on ? d.c : "#152033",
            boxShadow: d.on ? `0 0 ${size / 2}px ${d.c}55` : undefined }} />
        ))}
      </div>
      <div style={{ display: "flex", gap: 34, marginTop: 16, flexWrap: "wrap" }}>
        {segs.map((s, k) => {
          const at = run; run += s.n;
          const vis = shown >= at + Math.min(1, s.n);
          return (
            <div key={k} style={{ display: "flex", alignItems: "center", gap: 12, fontSize: 30, opacity: vis ? 1 : 0.15 }}>
              <span style={{ width: 18, height: 18, borderRadius: 9, background: s.color }} />{s.label}
            </div>
          );
        })}
      </div>
    </div>
  );
};
