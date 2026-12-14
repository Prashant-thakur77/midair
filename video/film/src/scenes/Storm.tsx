import React from "react";
import { AbsoluteFill, useCurrentFrame, useVideoConfig } from "remotion";
import { T } from "../theme";
import { OUT, ramp, rand } from "../lib/anim";
import storm from "../../public/storm.json";
import { fillFigs } from "../figures";

/** The storm-maker: each fooling case it found lands as a red card (how it fooled the relay), then turns
 *  teal when fixed or stays amber, published with the reason. Cases from evidence/storm/report.json. */
type Case = { id: string; family: string; found: string; now: string; fixed: boolean };
export type StormProps = { title?: string; landAt: number; verdictAt: number; note?: string; dur: number };

export const Storm: React.FC<StormProps> = ({ title, landAt, verdictAt, note }) => {
  const f = useCurrentFrame();
  const { fps } = useVideoConfig();
  const cases = storm as Case[];
  const fixedN = cases.filter((c) => c.fixed).length;
  const v = Math.round(verdictAt * fps);
  return (
    <AbsoluteFill style={{ padding: `${T.safeY + 40}px ${T.safeX}px`, fontFamily: T.font, color: T.fg }}>
      {title && <div style={{ fontFamily: T.monoFont, fontSize: T.label, letterSpacing: 4, textTransform: "uppercase", color: T.accent,
        opacity: ramp(f, 0, 10) }}>{title}</div>}
      <div style={{ display: "grid", gridTemplateColumns: "repeat(7, 1fr)", gap: 18, marginTop: 40 }}>
        {cases.map((c, i) => {
          const a = Math.round((landAt + i * 0.16) * fps);
          const u = ramp(f, a, 10, OUT);
          const turn = ramp(f, v + i * 2, 10);
          const col = turn < 0.5 ? T.bad : c.fixed ? T.accent : "#f5a524";
          const jit = (1 - u) * (rand(i) - 0.5) * 60;
          return (
            <div key={c.id} style={{ height: 264, borderRadius: 16, padding: "18px 18px", background: "#0e1626",
              border: `2px solid ${col}`, opacity: u, translate: `${jit}px ${(1 - u) * -40}px`,
              boxShadow: `0 0 24px ${col}33` }}>
              <div style={{ fontFamily: T.monoFont, fontSize: 28, color: col, fontWeight: 600 }}>{c.id}</div>
              <div style={{ fontSize: 26, lineHeight: 1.2, marginTop: 8, color: T.fg }}>{c.family}</div>
              <div style={{ fontFamily: T.monoFont, fontSize: 26, marginTop: 10, color: col }}>
                {turn < 0.5 ? `fooled: ${c.found}` : c.fixed ? `fixed: ${c.now}` : "published"}</div>
            </div>
          );
        })}
      </div>
      <div style={{ display: "flex", gap: 60, marginTop: 40, fontSize: 40, fontWeight: 700, opacity: ramp(f, v + 20, 12) }}>
        <span style={{ color: T.accent }}>{fixedN} fixed</span>
        <span style={{ color: "#f5a524" }}>{cases.length - fixedN} still failing, published with the reason</span>
      </div>
      {note && <div style={{ fontSize: 26, color: T.muted, marginTop: 14, opacity: ramp(f, 10, 12) }}>{fillFigs(note)}</div>}
    </AbsoluteFill>
  );
};
