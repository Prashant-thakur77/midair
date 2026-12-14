import React, { useMemo } from "react";
import { AbsoluteFill, useCurrentFrame, useVideoConfig } from "remotion";
import { ThreeCanvas } from "@remotion/three";
import { useThree } from "@react-three/fiber";
import * as THREE from "three";
import { T } from "../theme";
import { INOUT, OUT, ramp, rand } from "../lib/anim";
import { fig, fillFigs } from "../figures";

/** The film's world: a night feeder, one span, phase A snapping at the left pole and falling.
 *  World time (ms after the wire parts) is a function of the frame: it runs, freezes and runs again,
 *  so every section of the film can sit inside the same second. The line glows while it is live and goes
 *  dark at the breaker-open time measured in the recorded run (figures.json, fall.open_ms). */
export type WorldProps = {
  /** world time in ms at [scene seconds]: e.g. [[0, -600], [1.2, 0], [2.4, 180]] (held after the last key) */
  clock: [number, number][];
  cam?: { from: [number, number, number]; to: [number, number, number]; look?: [number, number, number]; lookTo?: [number, number, number] };
  showClock?: boolean;
  frozen?: boolean;                 // grade the world as held (desaturated, the sparks hang in the air)
  lines?: { text: string; at: number; accent?: boolean; small?: boolean }[];
  card?: { quote: string; source: string; at: number };
  note?: string;                    // provenance chip
  landText?: string;
  dur: number;
};

const G = 9.81;
const POLE_X = 7.2, ARM_Y = 8.6;
const PH_Z = [1.0, 0, -1.0];        // A nearest the camera
const PH_NAMES = ["A", "B", "C"];

const worldMs = (clock: [number, number][], s: number) => {
  if (s <= clock[0][0]) return clock[0][1];
  for (let i = 1; i < clock.length; i++) {
    const [s0, t0] = clock[i - 1], [s1, t1] = clock[i];
    if (s <= s1) return t0 + (t1 - t0) * ((s - s0) / Math.max(1e-6, s1 - s0));
  }
  return clock[clock.length - 1][1];
};

const sagCurve = (a: THREE.Vector3, b: THREE.Vector3, sag: number, n = 40) => {
  const pts: THREE.Vector3[] = [];
  for (let i = 0; i <= n; i++) {
    const u = i / n;
    const p = a.clone().lerp(b, u);
    p.y -= sag * 4 * u * (1 - u);
    pts.push(p);
  }
  return new THREE.CatmullRomCurve3(pts);
};

export const World: React.FC<WorldProps> = (p) => {
  const f = useCurrentFrame();
  const { fps, width: W, height: H } = useVideoConfig();
  const s = f / fps;
  const t = worldMs(p.clock, s);
  const height = fig("fall.height_m", 8.46);
  const openMs = fig("fall.open_ms", 108);
  const decMs = fig("fall.decision_ms", 17);
  const landMs = fig("fall.land_ms", 1313);
  const live = t < openMs;
  const hold = p.frozen ? ramp(f, 0, Math.round(fps * 0.5)) : 0;
  const cam = p.cam ?? { from: [0, 4.2, 24], to: [0, 4.6, 21], look: [0, 5.6, 0] };
  const k = INOUT(Math.min(1, f / Math.max(1, p.dur)));
  const pos = cam.from.map((v, i) => v + (cam.to[i] - v) * k) as [number, number, number];
  const lf = cam.look ?? [0, 5, 0], lt = cam.lookTo ?? lf;
  const look = lf.map((v, i) => v + (lt[i] - v) * k) as [number, number, number];
  return (
    <AbsoluteFill style={{ filter: `saturate(${1 - 0.45 * hold}) contrast(${1 + 0.06 * hold})` }}>
      <ThreeCanvas width={W} height={H} camera={{ fov: 34, position: pos, near: 0.1, far: 200 }}
        gl={{ antialias: true }}>
        <Scene t={t} live={live} height={height} landMs={landMs} f={f} pos={pos} look={look} />
      </ThreeCanvas>
      {/* vignette + film grain made of the clock's ticks */}
      <AbsoluteFill style={{ background: "radial-gradient(ellipse at 50% 40%, transparent 45%, rgba(3,6,12,.78) 100%)" }} />
      {p.showClock && <Clock t={t} decMs={decMs} openMs={openMs} landMs={landMs} f={f} frozen={!!p.frozen} />}
      {p.lines && <Lines lines={p.lines} f={f} fps={fps} />}
      {p.card && <Card {...p.card} f={f} fps={fps} />}
      {p.landText && t >= landMs && (
        <div style={{ position: "absolute", left: T.safeX, top: 420, fontFamily: T.font, fontWeight: 700,
          fontSize: T.h3, color: T.accent, opacity: ramp(f, Math.round(fps * (p.clock.find(([, ms]) => ms >= landMs)?.[0] ?? 0)), 12),
          textShadow: "0 6px 30px rgba(0,0,0,.8)" }}>{p.landText}</div>
      )}
      {p.note && <div style={{ position: "absolute", left: T.safeX, top: 64, fontFamily: T.monoFont, fontSize: T.label, color: T.muted,
        border: `1px solid ${T.muted}55`, borderRadius: 999, padding: "6px 16px", background: "rgba(11,18,32,.6)",
        opacity: ramp(f, 6, 12) }}>{p.note}</div>}
    </AbsoluteFill>
  );
};

const Scene: React.FC<{ t: number; live: boolean; height: number; landMs: number; f: number;
  pos: [number, number, number]; look: [number, number, number] }> = ({ t, live, height, landMs, f, pos, look }) => {
  const glow = 1;
  const amber = new THREE.Color("#f5a524"), dead = new THREE.Color("#8ea2bf");
  const lineCol = live ? amber : dead;
  const leftA = new THREE.Vector3(-POLE_X, ARM_Y, PH_Z[0]);
  const rightA = new THREE.Vector3(POLE_X, ARM_Y, PH_Z[0]);
  // the loose end: from the left attachment, falls (free fall from the arm height) and swings toward the right pole
  const tf = Math.max(0, Math.min(t, landMs)) / 1000;
  const endY = Math.max(0.05, ARM_Y - 0.5 * G * tf * tf * (ARM_Y / height));
  const swing = Math.min(1, Math.max(0, t) / landMs);
  const endX = -POLE_X + 0.4 + 2.2 * swing * swing;
  const loose = new THREE.Vector3(endX, endY, PH_Z[0] + 0.25 * swing);
  const broken = t >= 0;
  const geo = useMemo(() => {
    const out: THREE.TubeGeometry[] = [];
    for (let i = 0; i < 3; i++) {
      const a = new THREE.Vector3(-POLE_X, ARM_Y, PH_Z[i]), b = new THREE.Vector3(POLE_X, ARM_Y, PH_Z[i]);
      if (i === 0 && broken) {
        const drop = ARM_Y - loose.y;
        out.push(new THREE.TubeGeometry(sagCurve(loose, rightA, 0.35 + drop * 0.18), 64, 0.045, 8, false));
      } else {
        out.push(new THREE.TubeGeometry(sagCurve(a, b, 0.55), 64, 0.045, 8, false));
      }
    }
    return out;
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [t]);
  const stub = new THREE.TubeGeometry(sagCurve(leftA, new THREE.Vector3(-POLE_X + 0.35, ARM_Y - 0.05, PH_Z[0]), 0.02, 4), 6, 0.045, 8, false);
  // sparks: thrown at the break during the first 60 ms of world time, then they keep their place when time holds
  const sparks = Array.from({ length: 90 }, (_, i) => {
    const born = rand(i) * 40;
    const age = (t - born) / 1000;
    if (t < born || age > 0.55) return null;
    const vx = (rand(i + 7) - 0.35) * 9, vy = rand(i + 11) * 6 - 1.5, vz = (rand(i + 13) - 0.5) * 6;
    return { p: [-POLE_X + 0.4 + vx * age, ARM_Y + vy * age - 0.5 * G * age * age, PH_Z[0] + vz * age] as [number, number, number],
      a: 1 - age / 0.55 };
  });
  // dust that drifts with the frame, not with world time: the held world still breathes
  const dust = Array.from({ length: 90 }, (_, i) => [
    -14 + rand(i) * 28 + Math.sin(f / 70 + i) * 0.3, 0.5 + rand(i + 3) * 11 + Math.sin(f / 55 + i * 2) * 0.2, -6 + rand(i + 5) * 12,
  ] as [number, number, number]);
  const ledOn = (ph: number) => !(ph === 0 && t >= 25);   // the far end loses phase A once the wire has parted
  return (
    <>
      <CameraRig pos={pos} look={look} />
      <color attach="background" args={["#0a1426"]} />
      <fog attach="fog" args={["#0a1426", 26, 75]} />
      <hemisphereLight args={["#5c80b8", "#101828", 1.4]} />
      <ambientLight intensity={0.25} />
      <directionalLight position={[-10, 16, -12]} intensity={1.1} color="#b8ccff" />
      <directionalLight position={[6, 8, 14]} intensity={0.35} color="#9fb4d9" />
      {t >= 0 && t < 35 && <pointLight position={[-POLE_X + 0.4, ARM_Y, PH_Z[0]]} intensity={60 * (1 - t / 35)} color="#ffcf6b" distance={14} />}
      {/* the moon and a faint horizon glow */}
      <mesh position={[-22, 24, -50]}><sphereGeometry args={[1.6, 24, 24]} /><meshBasicMaterial color="#dfe8ff" /></mesh>
      <mesh position={[0, 3, -60]}><planeGeometry args={[220, 18]} /><meshBasicMaterial color="#13233d" transparent opacity={0.8} /></mesh>
      <pointLight position={[-9, 5, 6]} intensity={live ? 22 : 6} color={live ? "#f5a524" : "#38bdf8"} distance={30} />
      <pointLight position={[10, 6, 8]} intensity={18} color="#2dd4bf" distance={26} />
      {/* ground, road and the millisecond grid */}
      <mesh rotation={[-Math.PI / 2, 0, 0]} position={[0, 0, 0]}>
        <planeGeometry args={[140, 140]} />
        <meshStandardMaterial color="#1c2b45" roughness={1} emissive="#0b1424" emissiveIntensity={0.6} />
      </mesh>
      <mesh rotation={[-Math.PI / 2, 0, 0]} position={[0, 0.01, 4.2]}>
        <planeGeometry args={[140, 3.4]} />
        <meshStandardMaterial color="#1a2436" roughness={0.9} />
      </mesh>
      {Array.from({ length: 30 }, (_, i) => (
        <mesh key={`d${i}`} rotation={[-Math.PI / 2, 0, 0]} position={[-42 + i * 3, 0.02, 4.2]}>
          <planeGeometry args={[1.4, 0.08]} />
          <meshBasicMaterial color="#3b4a5e" />
        </mesh>
      ))}
      <gridHelper args={[90, 90, "#2f6a9a", "#22406a"]} position={[0, 0.015, -8]} />
      {/* poles, cross-arms, insulators */}
      {[-POLE_X, POLE_X].map((x) => (
        <group key={x} position={[x, 0, 0]}>
          <mesh position={[0, ARM_Y / 2 + 0.4, 0]}>
            <cylinderGeometry args={[0.14, 0.2, ARM_Y + 0.8, 12]} />
            <meshStandardMaterial color="#6b5440" roughness={0.85} />
          </mesh>
          <mesh position={[0, ARM_Y + 0.12, 0]}>
            <boxGeometry args={[0.18, 0.16, 2.8]} />
            <meshStandardMaterial color="#7a6048" roughness={0.85} />
          </mesh>
          {PH_Z.map((z) => (
            <mesh key={z} position={[0, ARM_Y + 0.05, z]}>
              <cylinderGeometry args={[0.07, 0.09, 0.32, 10]} />
              <meshStandardMaterial color="#7aa5b8" roughness={0.3} metalness={0.2} />
            </mesh>
          ))}
        </group>
      ))}
      {/* the far-end node on the right pole: one light per phase */}
      <group position={[POLE_X + 0.32, 6.4, 0]}>
        <mesh><boxGeometry args={[0.34, 0.9, 0.5]} /><meshStandardMaterial color="#1b2535" roughness={0.6} /></mesh>
        {[0, 1, 2].map((ph) => (
          <mesh key={ph} position={[0.18, 0.25 - ph * 0.25, 0]}>
            <sphereGeometry args={[0.07, 12, 12]} />
            <meshBasicMaterial color={ledOn(ph) ? (Math.floor(f / 8 + ph) % 6 === 0 ? "#bff7ee" : "#2dd4bf") : "#ef4444"} />
          </mesh>
        ))}
        <pointLight position={[0.5, 0, 0]} intensity={ledOn(0) ? 1.5 : 3} color={ledOn(0) ? "#2dd4bf" : "#ef4444"} distance={3} />
      </group>
      {/* conductors: amber while live, slate once the breaker has opened */}
      {geo.map((g, i) => (
        <mesh key={i} geometry={g}>
          <meshStandardMaterial color={lineCol} emissive={lineCol} emissiveIntensity={live ? 1.6 * glow : 0.12} roughness={0.4} />
        </mesh>
      ))}
      {broken && <mesh geometry={stub}><meshStandardMaterial color={lineCol} emissive={lineCol} emissiveIntensity={live ? 1.6 : 0.12} /></mesh>}
      {broken && (
        <mesh position={loose.toArray()}>
          <sphereGeometry args={[0.07, 12, 12]} />
          <meshBasicMaterial color={live ? "#ffd27a" : "#5d6b7d"} />
        </mesh>
      )}
      {sparks.map((sp, i) => sp && (
        <mesh key={`s${i}`} position={sp.p}>
          <sphereGeometry args={[0.022 + 0.02 * rand(i + 3), 6, 6]} />
          <meshBasicMaterial color={i % 3 ? "#ffcf6b" : "#fff3d1"} transparent opacity={sp.a} />
        </mesh>
      ))}
      {dust.map((d, i) => (
        <mesh key={`u${i}`} position={d}>
          <sphereGeometry args={[0.018, 4, 4]} />
          <meshBasicMaterial color="#9fb4d9" transparent opacity={0.35} />
        </mesh>
      ))}
      {/* a dull puff where a dead wire lands: no arc */}
      {t >= landMs && Array.from({ length: 18 }, (_, i) => {
        const a = Math.min(1, (t - landMs) / 400);
        return (
          <mesh key={`p${i}`} position={[loose.x + (rand(i + 40) - 0.5) * 1.6 * a, 0.1 + rand(i + 41) * 0.5 * a, loose.z + (rand(i + 42) - 0.5) * 1.2 * a]}>
            <sphereGeometry args={[0.06, 6, 6]} />
            <meshBasicMaterial color="#8090a8" transparent opacity={0.5 * (1 - a * 0.7)} />
          </mesh>
        );
      })}
      {/* street lights along the road */}
      {[-24, -12, 12, 24].map((x) => (
        <group key={`l${x}`} position={[x, 0, 6.5]}>
          <mesh position={[0, 3, 0]}><cylinderGeometry args={[0.05, 0.07, 6, 8]} /><meshStandardMaterial color="#2a3442" /></mesh>
          <mesh position={[0, 6, 0]}><sphereGeometry args={[0.16, 10, 10]} /><meshBasicMaterial color="#fbd38d" /></mesh>
          <pointLight position={[0, 5.8, 0]} intensity={8} color="#fbd38d" distance={12} />
        </group>
      ))}
    </>
  );
};

const CameraRig: React.FC<{ pos: [number, number, number]; look: [number, number, number] }> = ({ pos, look }) => {
  // set the default camera directly from props (no useFrame: the frame drives everything)
  const camera = useThree((st) => st.camera);
  camera.position.set(...pos);
  camera.lookAt(...look);
  camera.updateProjectionMatrix();
  return null;
};

const Clock: React.FC<{ t: number; decMs: number; openMs: number; landMs: number; f: number; frozen: boolean }> = ({ t, decMs, openMs, landMs, f, frozen }) => {
  const W = 604;
  const shown = Math.max(0, t);
  const live = t < openMs;
  const marks: [number, string, string][] = [[decMs, "relay decides", "measured"], [openMs, "breaker open, line dead", "measured"], [landMs, "wire lands", "free-fall model"]];
  return (
    <div style={{ position: "absolute", right: T.safeX, top: 64, width: 720, opacity: ramp(f, 4, 12), fontFamily: T.monoFont,
      whiteSpace: "nowrap", padding: "22px 28px", borderRadius: 18, background: "rgba(8,13,24,.9)", backdropFilter: "blur(6px)", border: "1px solid #22324a" }}>
      <div style={{ fontSize: T.label, letterSpacing: 4, color: T.muted, textTransform: "uppercase" }}>
        fall clock {frozen && <span style={{ color: T.accent2 }}>· held</span>}
      </div>
      <div style={{ fontSize: 84, fontWeight: 600, color: T.fg, letterSpacing: -2, marginTop: 2, fontVariantNumeric: "tabular-nums" }}>
        {(shown / 1000).toFixed(3)}<span style={{ fontSize: 40, color: T.muted }}> s</span>
      </div>
      <div style={{ position: "relative", width: W, height: 10, background: "#1a2638", borderRadius: 6, marginTop: 6 }}>
        <div style={{ position: "absolute", left: 0, top: 0, height: 10, width: Math.min(W, (shown / landMs) * W), borderRadius: 6,
          background: live ? "#f5a524" : T.accent }} />
      </div>
      <div style={{ marginTop: 16, display: "flex", flexDirection: "column", gap: 6 }}>
        {marks.map(([ms, label, how]) => (
          <div key={label} style={{ display: "flex", gap: 14, fontSize: 26, color: shown >= ms ? T.fg : "#5d6f86" }}>
            <span style={{ width: 150, textAlign: "right", fontVariantNumeric: "tabular-nums" }}>{Math.round(ms).toLocaleString("en-US")} ms</span>
            <span>{label}</span><span style={{ color: "#5d6f86" }}>{how}</span>
          </div>
        ))}
      </div>
      <div style={{ marginTop: 14, fontSize: T.small, fontFamily: T.font, fontWeight: 600, color: live ? "#f5a524" : T.accent }}>
        {t < 0 ? "line live" : live ? "wire parted · line still live" : t >= landMs ? "landed on a dead line" : "line dead · wire still in the air"}
      </div>
    </div>
  );
};

const Lines: React.FC<{ lines: NonNullable<WorldProps["lines"]>; f: number; fps: number }> = ({ lines, f, fps }) => (
  <div style={{ position: "absolute", left: T.safeX, right: T.safeX, bottom: 230, display: "flex", flexDirection: "column", gap: 10 }}>
    {lines.map((l, i) => {
      const a = Math.round(l.at * fps);
      const k = ramp(f, a, 14, OUT);
      return (
        <div key={i} style={{ fontFamily: T.font, fontWeight: l.small ? 500 : 700, fontSize: l.small ? T.body : T.h2, letterSpacing: l.small ? 0 : -1.5,
          lineHeight: 1.08, color: l.accent ? T.accent : T.fg, opacity: k, translate: `0 ${(1 - k) * 14}px`,
          textShadow: "0 6px 30px rgba(0,0,0,.85)", maxWidth: 1500 }}>{fillFigs(l.text)}</div>
      );
    })}
  </div>
);

const Card: React.FC<NonNullable<WorldProps["card"]> & { f: number; fps: number }> = ({ quote, source, at, f, fps }) => {
  const a = Math.round(at * fps);
  const k = ramp(f, a, 16, OUT);
  return (
    <div style={{ position: "absolute", right: T.safeX, top: 210, width: 860, padding: "34px 40px", borderRadius: 18,
      background: "rgba(10,16,28,.82)", border: "1px solid #24344a", opacity: k, translate: `0 ${(1 - k) * 14}px`,
      boxShadow: "0 20px 60px rgba(0,0,0,.5)" }}>
      <div style={{ fontFamily: T.font, fontSize: 44, lineHeight: 1.22, color: T.fg, fontWeight: 500 }}>“{fillFigs(quote)}”</div>
      <div style={{ marginTop: 18, fontFamily: T.monoFont, fontSize: T.label, color: T.muted, lineHeight: 1.4 }}>{source}</div>
    </div>
  );
};
