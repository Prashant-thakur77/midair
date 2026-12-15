import { useEffect } from "react";
import { useFeeder } from "../App";
import { PHASE_HALO, PHASE_STROKE, Panel, Phases, ScreenTitle, Stat, fmt } from "../components/Common";
import { useLive, watch } from "../live";
import type { Relay, WaveMsg } from "../types";

export function Phasors() {
  const live = useLive();
  const [feeder] = useFeeder();
  useEffect(() => {
    watch(feeder);
    return () => watch(0);
  }, [feeder]);
  const relay = live.state?.feeders.find((f) => f.feeder === feeder)?.relay ?? null;
  const wave = live.waves[feeder];
  return (
    <>
      <ScreenTitle title="Phasors and waveforms" sub={`F${feeder}, 10 updates a second`} />
      <div className="grid split" style={{ gridTemplateColumns: "minmax(340px, 1fr) 2fr" }}>
        <Panel title="Phasors (relative to phase A voltage)">
          {relay ? <PhasorDiagram r={relay} /> : <div className="empty">No relay status.</div>}
          {relay && (
            <div className="grid g3" style={{ marginTop: 12 }}>
              <Stat value={fmt(relay.i012[1], 1)} unit="A" label="positive sequence" />
              <Stat value={fmt(relay.i012[2], 1)} unit="A" label="negative sequence" />
              <Stat value={fmt(relay.i012[0], 1)} unit="A" label="zero sequence" />
            </div>
          )}
        </Panel>
        <div className="grid">
          <Panel title="Currents, last 200 ms">
            {wave ? <WaveChart w={wave} chans={["ia", "ib", "ic"]} scale={wave.i_scale} unit="A" /> : <div className="empty">Waiting for samples.</div>}
          </Panel>
          <Panel title="Voltages, last 200 ms">
            {wave ? <WaveChart w={wave} chans={["va", "vb", "vc"]} scale={wave.v_scale / 1000} unit="kV" /> : <div className="empty">Waiting for samples.</div>}
          </Panel>
        </div>
      </div>
      {relay && (
        <Panel title="Values" className="" >
          <table className="t">
            <thead><tr><th>phase</th><th>current</th><th>angle</th><th>voltage</th><th>angle</th></tr></thead>
            <tbody>
              {[0, 1, 2].map((p) => (
                <tr key={p}>
                  <td><Phases mask={1 << p} /></td>
                  <td className="num">{fmt(relay.i_rms[p], 1)} A</td>
                  <td className="num">{relay.i_rms[p] >= I_MIN_A ? `${fmt(norm(relay.i_ang[p] - relay.v_ang[0]), 0)}°` : "–"}</td>
                  <td className="num">{fmt(relay.v_rms[p] / 1000, 3)} kV</td>
                  <td className="num">{fmt(norm(relay.v_ang[p] - relay.v_ang[0]), 0)}°</td>
                </tr>
              ))}
            </tbody>
          </table>
        </Panel>
      )}
    </>
  );
}

const norm = (a: number) => ((a + 540) % 360) - 180;
/** Below this the angle of a current is noise: no phasor and no angle is shown. */
const I_MIN_A = 0.5;

function PhasorDiagram({ r }: { r: Relay }) {
  const S = 360, C = S / 2, R = C - 30;
  const vmax = Math.max(...r.v_rms, 1);
  const imax = Math.max(...r.i_rms, 1e-3);
  const ref = r.v_ang[0];
  const tip = (mag: number, ang: number, len: number): [number, number] => {
    const a = ((ang - ref) * Math.PI) / 180;
    return [C + Math.cos(a) * len * mag, C - Math.sin(a) * len * mag];
  };
  return (
    <svg className="svgbox" viewBox={`0 0 ${S} ${S}`} style={{ maxWidth: 420, margin: "0 auto" }} role="img" aria-label="phasor diagram">
      <defs>
        {[0, 1, 2].map((p) => (
          <marker key={p} id={`ah${p}`} viewBox="0 0 10 10" refX="9" refY="5" markerWidth="5" markerHeight="5" orient="auto">
            <path d="M0,0 L10,5 L0,10 z" fill={PHASE_HALO[p]} />
          </marker>
        ))}
      </defs>
      <circle cx={C} cy={C} r={R} fill="none" stroke="#3a3b34" />
      <circle cx={C} cy={C} r={R * 0.5} fill="none" stroke="#2a2b25" />
      <line x1={C - R} y1={C} x2={C + R} y2={C} stroke="#2a2b25" />
      <line x1={C} y1={C - R} x2={C} y2={C + R} stroke="#2a2b25" />
      {[0, 1, 2].map((p) => {
        const [vx, vy] = tip(r.v_rms[p] / vmax, r.v_ang[p], R);
        const [ix, iy] = tip(r.i_rms[p] / imax, r.i_ang[p], R * 0.62);
        return (
          <g key={p}>
            <line x1={C} y1={C} x2={vx} y2={vy} stroke={PHASE_HALO[p]} strokeWidth={6} opacity={0.35} />
            <line x1={C} y1={C} x2={vx} y2={vy} stroke={PHASE_STROKE[p]} strokeWidth={3} markerEnd={`url(#ah${p})`} />
            {r.i_rms[p] >= I_MIN_A && <>
              <line x1={C} y1={C} x2={ix} y2={iy} stroke={PHASE_HALO[p]} strokeWidth={3} strokeDasharray="6 4" markerEnd={`url(#ah${p})`} />
              <text x={ix + (ix - C) * 0.12} y={iy + (iy - C) * 0.12 + 4} fill={PHASE_HALO[p]} fontSize={12} textAnchor="middle">I{"ABC"[p]}</text>
            </>}
            <text x={vx + (vx - C) * 0.08} y={vy + (vy - C) * 0.08 + 4} fill={PHASE_HALO[p]} fontSize={14} fontWeight={800} textAnchor="middle">V{"ABC"[p]}</text>
          </g>
        );
      })}
      <text x={8} y={S - 8} fill="#b6ad9f" fontSize={11}>solid: voltage · dashed: current{Math.max(...r.i_rms) < I_MIN_A ? " (no current flowing)" : ""}</text>
    </svg>
  );
}

function WaveChart({ w, chans, scale, unit }: { w: WaveMsg; chans: ("ia" | "ib" | "ic" | "va" | "vb" | "vc")[]; scale: number; unit: string }) {
  const Wd = 900, H = 220;
  const data = chans.map((c) => w.ch[c].map((v) => v * scale));
  const peak = Math.max(1e-6, ...data.flat().map(Math.abs));
  const n = data[0].length;
  const x = (i: number) => 50 + (i / Math.max(1, n - 1)) * (Wd - 60);
  const y = (v: number) => H / 2 - (v / peak) * (H / 2 - 14);
  return (
    <svg className="svgbox" viewBox={`0 0 ${Wd} ${H}`} role="img" aria-label="waveforms">
      <line x1={50} y1={H / 2} x2={Wd - 10} y2={H / 2} stroke="#3a3b34" />
      {[0, 50, 100, 150, 200].map((ms) => (
        <g key={ms}>
          <line x1={x((ms / 200) * (n - 1))} y1={10} x2={x((ms / 200) * (n - 1))} y2={H - 10} stroke="#2c2d27" />
          <text x={x((ms / 200) * (n - 1))} y={H - 1} fill="#9a9285" fontSize={11} textAnchor="middle">{ms - 200} ms</text>
        </g>
      ))}
      <text x={6} y={16} fill="#b6ad9f" fontSize={11}>{fmt(peak, peak < 10 ? 2 : 0)} {unit}</text>
      {data.map((d, k) => {
        const p = d.map((v, i) => `${i ? "L" : "M"}${x(i).toFixed(1)},${y(v).toFixed(1)}`).join(" ");
        return (
          <g key={k}>
            <path d={p} fill="none" stroke={PHASE_HALO[k]} strokeWidth={4} opacity={0.3} />
            <path d={p} fill="none" stroke={PHASE_STROKE[k]} strokeWidth={2} />
          </g>
        );
      })}
    </svg>
  );
}
