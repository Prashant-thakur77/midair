// The owner on camera, picture-in-picture: a rounded square in a bottom corner over the scene, with an optional
// name plate. Used only if the optional intro and outro lines (../../owner_lines.md) are recorded.
//
// The footage frame is tied to the scene clock (footage second = t0 + scene second), so the lips stay with the voice
// that scripts/owner_voice.py cut from the same recording. `t` is the scene time in seconds.
import React from "react";
import { Freeze, OffthreadVideo, staticFile, useVideoConfig } from "remotion";

export type PipProps = {
  src: string; // under public/, e.g. "captures/owner_intro.mp4" (a square-croppable clip of the owner)
  t0: number; // footage second that plays at scene second 0
  at: number; // scene second the box appears
  out: number; // scene second it leaves
  side: "left" | "right";
  size?: number; // px at 1080p; 300-340 reads well (28-32% of frame height)
  plate?: [string, string]; // name, and a second line such as the team
  colors?: { frame: string; inner: string; plate: string; plateText: string; accent: string };
  fonts?: { sans: string; mono: string };
};

const ease = (x: number) => 1 - Math.pow(1 - Math.min(1, Math.max(0, x)), 3);

export const Pip: React.FC<{ t: number; pip?: PipProps }> = ({ t, pip }) => {
  const { fps } = useVideoConfig();
  if (!pip || t < pip.at || t > pip.out) return null;
  const c = pip.colors ?? { frame: "#F2EFE6", inner: "#141716", plate: "#141716", plateText: "#F2EFE6", accent: "#FFB21A" };
  const f = pip.fonts ?? { sans: "Inter, sans-serif", mono: "ui-monospace, monospace" };
  // 250 ms scale-and-fade in and out
  const k = ease((t - pip.at) / 0.25) * (1 - ease((t - (pip.out - 0.25)) / 0.25));
  const size = pip.size ?? 304;
  const edge = pip.side === "left" ? { left: 40 } : { right: 40 };
  const frame = Math.max(0, Math.round((pip.t0 + t) * fps));
  return (
    <>
      <div
        style={{
          position: "absolute", ...edge, bottom: 30, width: size, height: size, borderRadius: 26, padding: 5,
          boxSizing: "border-box", background: c.frame, opacity: k,
          boxShadow: "0 0 0 2px rgba(20,23,22,.85), 0 16px 34px rgba(0,0,0,.5)",
          transform: `scale(${0.86 + 0.14 * k})`, transformOrigin: pip.side === "left" ? "0 100%" : "100% 100%",
        }}
      >
        <div style={{ width: "100%", height: "100%", borderRadius: 21, overflow: "hidden", background: c.inner }}>
          <Freeze frame={frame}>
            <OffthreadVideo src={staticFile(pip.src)} muted style={{ width: "100%", height: "100%", display: "block", objectFit: "cover" }} />
          </Freeze>
        </div>
      </div>
      {pip.plate && (
        <div
          style={{
            position: "absolute", ...edge, bottom: 30 + size + 14, width: size, boxSizing: "border-box", background: c.plate,
            border: `2px solid ${c.frame}`, borderRadius: 12, padding: "12px 16px 8px", opacity: k,
            boxShadow: "0 8px 0 rgba(10,12,11,.22)", transform: `translateY(${(1 - k) * 10}px)`,
          }}
        >
          <div style={{ fontFamily: f.sans, fontWeight: 800, fontSize: 38, lineHeight: 1, color: c.plateText }}>{pip.plate[0]}</div>
          <div style={{ fontFamily: f.mono, fontWeight: 700, fontSize: 23, lineHeight: 1.2, color: c.accent, marginTop: 6, whiteSpace: "nowrap" }}>{pip.plate[1]}</div>
        </div>
      )}
    </>
  );
};
