import React from "react";
import { AbsoluteFill, useCurrentFrame, useVideoConfig } from "remotion";
import { T } from "../theme";
import { OUT, ramp } from "../lib/anim";
import { figText } from "../figures";

/** "What makes it different": each line lights with its evidence underneath, on the word that says it. */
export type ChecklistProps = { title: string; items: { text: string; evidence: string; at: number }[]; dur: number };

const fill = (s: string) => s.replace(/\{([a-z0-9_.]+)\}/g, (_, k) => figText(k));

export const Checklist: React.FC<ChecklistProps> = ({ title, items }) => {
  const f = useCurrentFrame();
  const { fps } = useVideoConfig();
  return (
    <AbsoluteFill style={{ padding: `${T.safeY + 30}px ${T.safeX + 40}px`, fontFamily: T.font, color: T.fg, justifyContent: "center" }}>
      <div style={{ fontSize: T.h2, fontWeight: 700, letterSpacing: -2, opacity: ramp(f, 0, 12), translate: `0 ${(1 - ramp(f, 0, 14)) * 14}px` }}>{title}</div>
      <div style={{ display: "flex", flexDirection: "column", gap: 30, marginTop: 44 }}>
        {items.map((it, i) => {
          const a = Math.round(it.at * fps);
          const u = ramp(f, a, 12, OUT);
          const on = f >= a;
          return (
            <div key={i} style={{ display: "flex", gap: 30, alignItems: "flex-start", opacity: 0.18 + 0.82 * u }}>
              <div style={{ width: 54, height: 54, borderRadius: 27, border: `3px solid ${on ? T.accent : "#33415a"}`, flex: "none",
                display: "flex", alignItems: "center", justifyContent: "center", color: T.accent, fontSize: 34, fontWeight: 800,
                background: on ? `${T.accent}22` : undefined, scale: `${0.8 + 0.2 * u}` }}>{on ? "✓" : ""}</div>
              <div>
                <div style={{ fontSize: 52, fontWeight: 700, letterSpacing: -1, lineHeight: 1.1 }}>{it.text}</div>
                <div style={{ fontFamily: T.monoFont, fontSize: 28, color: T.muted, marginTop: 6 }}>{fill(it.evidence)}</div>
              </div>
            </div>
          );
        })}
      </div>
    </AbsoluteFill>
  );
};
