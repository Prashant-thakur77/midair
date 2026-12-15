import React, { useMemo } from "react";
import { AbsoluteFill, useCurrentFrame, useVideoConfig } from "remotion";
import { ThreeCanvas } from "@remotion/three";
import { useThree } from "@react-three/fiber";
import { RoundedBox } from "@react-three/drei";
import * as THREE from "three";
import { T } from "../theme";
import { INOUT, OUT, ramp } from "../lib/anim";

/** Under the hood: MIDAIR's processes as pillars. Height is the SCHED_FIFO priority (ARCHITECTURE §1, qnx/common/rt.h),
 *  the left platform is the protection cores, the right one core 0 for the services. A trip packet climbs
 *  samplerd -> feederd -> lockoutd -> /dev/breaker. With `crash`, one pillar is killed (red, collapsed),
 *  the packet still goes through, and the supervisor brings the pillar back. */
type Proc = { id: string; label: string; prio: number; side: "prot" | "svc"; job: string };
const PROCS: Proc[] = [
  { id: "samplerd", label: "samplerd", prio: 52, side: "prot", job: "samples in" },
  { id: "feederd", label: "feederd ×3", prio: 50, side: "prot", job: "decides (one per feeder)" },
  { id: "edged", label: "edged", prio: 46, side: "prot", job: "far-end nodes" },
  { id: "lockoutd", label: "lockoutd", prio: 54, side: "prot", job: "breaker and lock" },
  { id: "linecheck", label: "linecheck", prio: 40, side: "svc", job: "test before close" },
  { id: "recorder", label: "recorder", prio: 20, side: "svc", job: "records" },
  { id: "crewd", label: "crewd", prio: 12, side: "svc", job: "crew screen" },
  { id: "labeller", label: "labeller", prio: 8, side: "svc", job: "AI label, advice" },
];
const POS: Record<string, [number, number]> = {
  edged: [-10.0, 0], samplerd: [-7.5, 0], feederd: [-5.0, 0], lockoutd: [-2.5, 0],
  linecheck: [2.0, 0], recorder: [4.5, 0], crewd: [7.0, 0], labeller: [9.5, 0],
};
const BREAKER: [number, number, number] = [-2.5, 0.35, 2.3];
const hOf = (p: number) => 0.4 + (p / 54) * 4.6;

export type ProcessesProps = {
  title?: string;
  cues?: Record<string, number>;          // process id -> second it is named (pillar rises and lights)
  packets?: number[];                      // seconds a trip packet starts climbing
  crash?: { id: string; at: number; back?: number; text?: string };
  policyAt?: number;                       // the breaker's security policy appears
  cam?: "wide" | "push";
  dur: number;
};

export const Processes: React.FC<ProcessesProps> = (p) => {
  const f = useCurrentFrame();
  const { fps, width: W, height: H } = useVideoConfig();
  const k = INOUT(Math.min(1, f / Math.max(1, p.dur)));
  const ang = THREE.MathUtils.degToRad(-6 + 12 * k);
  const r = p.cam === "push" ? 21 - 1.5 * k : 22 - 1.5 * k;
  const pos = new THREE.Vector3(Math.sin(ang) * r - 0.25, 5.6 - 0.6 * k, Math.cos(ang) * r);
  const look = new THREE.Vector3(-0.25, 2.5, 0);
  const cam = useMemo(() => new THREE.PerspectiveCamera(40, W / H, 0.1, 200), [W, H]);
  cam.position.copy(pos); cam.lookAt(look); cam.updateMatrixWorld(); cam.updateProjectionMatrix();
  const proj = (v: THREE.Vector3) => { const q = v.clone().project(cam); return [(q.x + 1) / 2 * W, (1 - q.y) / 2 * H]; };
  const riseAt = (id: string, i: number) => Math.round((p.cues?.[id] ?? 0.3 + i * 0.12) * fps);
  const crashF = p.crash ? Math.round(p.crash.at * fps) : -1;
  const backF = p.crash?.back != null ? Math.round(p.crash.back * fps) : -1;
  const down = (id: string) => p.crash && p.crash.id === id && f >= crashF && (backF < 0 || f < backF);
  return (
    <AbsoluteFill>
      <ThreeCanvas width={W} height={H} camera={{ fov: 40, position: pos.toArray(), near: 0.1, far: 200 }}>
        <Rig pos={pos} look={look} />
        <color attach="background" args={["#070c17"]} />
        <fog attach="fog" args={["#070c17", 26, 60]} />
        <ambientLight intensity={0.35} />
        <directionalLight position={[6, 14, 10]} intensity={0.9} />
        <pointLight position={[-6, 7, 5]} intensity={40} color="#2dd4bf" distance={24} />
        <pointLight position={[6, 6, 5]} intensity={22} color="#38bdf8" distance={22} />
        {/* the two platforms */}
        <Platform x={-6.25} w={10} label="prot" f={f} />
        <Platform x={5.75} w={10} label="svc" f={f} />
        {/* the breaker */}
        <group position={BREAKER}>
          <RoundedBox args={[1.6, 0.7, 1.1]} radius={0.08}>
            <meshStandardMaterial color="#1c2638" emissive="#ef4444" emissiveIntensity={packetHit(f, fps, p.packets) ? 0.9 : 0.15} />
          </RoundedBox>
        </group>
        {PROCS.map((pr, i) => {
          const a = riseAt(pr.id, i);
          const u = ramp(f, a, Math.round(fps * 0.6), OUT);
          const h = hOf(pr.prio) * Math.max(0.02, u) * (down(pr.id) ? 0.08 : 1);
          const named = p.cues?.[pr.id] != null && f >= a && f < a + fps * 2.2;
          const col = down(pr.id) ? "#ef4444" : pr.side === "prot" ? "#2dd4bf" : "#38bdf8";
          const [x, z] = POS[pr.id];
          return (
            <group key={pr.id} position={[x, h / 2 + 0.15, z]}>
              <RoundedBox args={[1.1, Math.max(0.05, h), 1.1]} radius={0.1} smoothness={3}>
                <meshPhysicalMaterial color={pr.side === "prot" ? "#123a3a" : "#12304a"} emissive={col}
                  emissiveIntensity={named ? 0.75 : down(pr.id) ? 0.9 : 0.22} roughness={0.35} metalness={0.2}
                  clearcoat={0.6} transparent opacity={0.94} />
              </RoundedBox>
            </group>
          );
        })}
        {/* trip packets: samplerd -> feederd -> lockoutd -> breaker */}
        {(p.packets ?? []).map((s0, j) => {
          const a = Math.round(s0 * fps);
          const u = (f - a) / (fps * 1.6);
          if (u < 0 || u > 1) return null;
          const path = [
            new THREE.Vector3(POS.samplerd[0], hOf(52) + 0.5, POS.samplerd[1]),
            new THREE.Vector3(POS.feederd[0], hOf(50) + 0.5, POS.feederd[1]),
            new THREE.Vector3(POS.lockoutd[0], hOf(54) + 0.5, POS.lockoutd[1]),
            new THREE.Vector3(BREAKER[0], BREAKER[1] + 0.6, BREAKER[2]),
          ];
          const curve = new THREE.CatmullRomCurve3(path);
          const pt = curve.getPoint(OUT(u));
          return (
            <group key={j}>
              <mesh position={pt.toArray()}><sphereGeometry args={[0.22, 16, 16]} /><meshBasicMaterial color="#fde68a" /></mesh>
              <pointLight position={pt.toArray()} intensity={12} color="#fde68a" distance={5} />
              <mesh><tubeGeometry args={[curve, 60, 0.03, 6, false]} /><meshBasicMaterial color="#fde68a" transparent opacity={0.35} /></mesh>
            </group>
          );
        })}
      </ThreeCanvas>
      {/* labels projected from the same camera: name and priority on top, the job under the platform */}
      {PROCS.map((pr, i) => {
        const a = riseAt(pr.id, i);
        const u = ramp(f, a + 6, 10);
        const [x, z] = POS[pr.id];
        const [sx, sy] = proj(new THREE.Vector3(x, hOf(pr.prio) * (down(pr.id) ? 0.08 : 1) + 0.45, z));
        const [bx, by] = proj(new THREE.Vector3(x, 0.15, 2.65));
        const named = p.cues?.[pr.id] != null && f >= a;
        const col = down(pr.id) ? T.bad : named ? T.fg : "#a9b8cc";
        return (
          <React.Fragment key={pr.id}>
            <div style={{ position: "absolute", left: sx, top: sy, transform: "translate(-50%, -100%)", opacity: u, whiteSpace: "nowrap", textAlign: "center", lineHeight: 1.1,
              fontFamily: T.monoFont, fontWeight: 600, fontSize: 28, color: col, textShadow: "0 2px 12px rgba(0,0,0,.9)" }}>
              <div>{pr.label.replace(" ×3", "")}</div>
              <div style={{ color: T.muted, fontWeight: 400, fontSize: 24 }}>prio {pr.prio}</div></div>
            <div style={{ position: "absolute", left: bx, top: by + 6, transform: "translateX(-50%)", opacity: u, width: pr.id === "lockoutd" ? 300 : 190,
              textAlign: "center", fontFamily: T.font, fontSize: 24, lineHeight: 1.15, color: down(pr.id) ? T.bad : T.muted }}>
              {down(pr.id) ? (p.crash?.text ?? "killed") : pr.id === "lockoutd" ? (
                <>
                  <div style={{ fontFamily: T.monoFont, fontSize: 26, color: T.fg, fontWeight: 600 }}>/dev/breaker</div>
                  {p.policyAt != null && (
                    <div style={{ color: T.accent, opacity: ramp(f, Math.round(p.policyAt * fps), 12) }}>resource manager · security policy</div>
                  )}
                </>
              ) : pr.job}</div>
          </React.Fragment>
        );
      })}
      {[["prot", -6.25, "protection cores 1–3"], ["svc", 5.75, "core 0: services"]].map(([id, x, text]) => {
        const [sx, sy] = proj(new THREE.Vector3(x as number, 0, 2.7));
        return <div key={id as string} style={{ position: "absolute", left: sx, top: sy + 96, transform: "translateX(-50%)", fontFamily: T.monoFont,
          fontSize: 26, letterSpacing: 2, color: T.muted, textTransform: "uppercase", opacity: ramp(f, 4, 12) }}>{text}</div>;
      })}
      {p.title && <div style={{ position: "absolute", left: T.safeX, top: 64, fontFamily: T.monoFont, fontSize: T.label, letterSpacing: 4,
        textTransform: "uppercase", color: T.accent, opacity: ramp(f, 0, 12) }}>{p.title}</div>}
      <div style={{ position: "absolute", right: T.safeX, top: 64, fontFamily: T.monoFont, fontSize: T.label, color: T.muted,
        opacity: ramp(f, 0, 12) }}>height = SCHED_FIFO priority</div>
    </AbsoluteFill>
  );
};

const packetHit = (f: number, fps: number, packets?: number[]) =>
  (packets ?? []).some((s0) => { const u = (f - s0 * fps) / (fps * 1.6); return u > 0.9 && u < 1.25; });

const Platform: React.FC<{ x: number; w: number; label: string; f: number }> = ({ x, w, f }) => (
  <group position={[x, 0, 0]}>
    <RoundedBox args={[w, 0.3, 5.2]} radius={0.12}>
      <meshStandardMaterial color="#0f1828" roughness={0.8} />
    </RoundedBox>
    {Array.from({ length: 6 }, (_, i) => (
      <mesh key={i} position={[-w / 2 + 0.3 + ((i * w) / 6 + (f * 0.02)) % (w - 0.6), 0.16, 2.46]}>
        <boxGeometry args={[0.5, 0.02, 0.04]} />
        <meshBasicMaterial color="#2dd4bf" transparent opacity={0.5} />
      </mesh>
    ))}
  </group>
);

const Rig: React.FC<{ pos: THREE.Vector3; look: THREE.Vector3 }> = ({ pos, look }) => {
  const camera = useThree((s) => s.camera);
  camera.position.copy(pos);
  camera.lookAt(look);
  camera.updateProjectionMatrix();
  return null;
};
