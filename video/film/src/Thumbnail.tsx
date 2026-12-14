import React from "react";
import { AbsoluteFill, Img, staticFile } from "remotion";
import { film } from "./film";
import { T } from "./theme";

/** YouTube/Devpost thumbnail: product name + the proof number, ≤ 5 words, readable at 320px wide.
 *  Optional film.thumbBg: a frame from the demo's best moment (public/thumb-bg.jpg). */
export const Thumbnail: React.FC = () => {
  const end = film.scenes.find((s) => s.type === "endcard") as any;
  const proof = film.scenes.find((s) => s.type === "proof") as any;
  const ours = proof?.rows?.find((r: any) => r.ours);
  const full = (film as any).thumbFull as string | undefined;
  const line = (film as any).thumbLine as string | undefined;
  if (full) {
    return (
      <AbsoluteFill style={{ background: T.bg }}>
        <Img src={staticFile(full)} style={{ position: "absolute", inset: 0, width: "100%", height: "100%", objectFit: "cover" }} />
        <AbsoluteFill style={{ background: `linear-gradient(0deg, ${T.bg}f8 0%, ${T.bg}d0 34%, ${T.bg}00 62%)` }} />
        <AbsoluteFill style={{ padding: 56, justifyContent: "flex-end" }}>
          <div style={{ fontFamily: T.font, fontWeight: 800, fontSize: 132, color: T.fg, letterSpacing: -4, lineHeight: 1 }}>{end?.name ?? film.title}</div>
          {line && <div style={{ fontFamily: T.font, fontWeight: 800, fontSize: 64, color: T.accent, marginTop: 18, lineHeight: 1.05 }}>{line}</div>}
        </AbsoluteFill>
      </AbsoluteFill>
    );
  }
  return (
    <AbsoluteFill style={{ background: `radial-gradient(80% 80% at 30% 30%, ${T.accent}55, ${T.bg} 70%)`, padding: 64, justifyContent: "flex-end" }}>
      {film.thumbBg && <Img src={staticFile(film.thumbBg)} style={{ position: "absolute", right: -40, top: 40, width: 760,
        borderRadius: 24, boxShadow: "0 30px 80px rgba(0,0,0,.6)", rotate: "-4deg" }} />}
      <div style={{ fontFamily: T.font, fontWeight: 800, fontSize: 120, color: T.fg, letterSpacing: -4, lineHeight: 1 }}>{end?.name ?? film.title}</div>
      {ours && <div style={{ fontFamily: T.font, fontWeight: 800, fontSize: 84, color: T.accent, marginTop: 12 }}>
        {ours.value}{proof.unit ?? ""} {proof.metric}</div>}
    </AbsoluteFill>
  );
};
