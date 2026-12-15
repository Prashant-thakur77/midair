import { useEffect, useRef, useState } from "react";
import { useFeeder, useSite } from "../App";
import { Panel, Phases, ScreenTitle, Stat, fmt } from "../components/Common";
import { fallTimeMs, heightAt, timeline } from "../fall";
import { useLive } from "../live";
import { causeText, isBreak } from "../words";

const W = 1000;
const LEFT = 96;
const RIGHT = 40;

/** The hero view: from the moment the wire parts to the moment it lands. */
export function FallClock() {
  const live = useLive();
  const site = useSite();
  const [feeder] = useFeeder();
  const fs = live.state?.feeders.find((f) => f.feeder === feeder);
  const sf = site?.feeders.find((f) => f.feeder === feeder);
  const height = sf?.height_m ?? 9;
  const trip = fs?.last_trip ?? null;
  const have = !!trip?.trip && isBreak(trip.cause);
  const tl = timeline(have ? trip!.decision_ms : 0, have ? fs!.timing.breaker_open_after_trip_ms : null, height);
  const span = Math.max(tl.landMs, tl.openMs ?? 0) * 1.06;
  const x = (ms: number) => LEFT + (ms / span) * (W - LEFT - RIGHT);

  // replay: a playhead running from the break to the landing, real time or 4x slower
  const [t, setT] = useState(span);
  const [slow, setSlow] = useState(1);
  const raf = useRef(0);
  const key = have ? `${feeder}-${fs?.last_trip_wall_ms}` : "none";
  const play = (factor: number) => {
    cancelAnimationFrame(raf.current);
    setSlow(factor);
    const t0 = performance.now();
    const step = () => {
      const el = (performance.now() - t0) / factor;
      setT(Math.min(el, tl.landMs));
      if (el < tl.landMs) raf.current = requestAnimationFrame(step);
    };
    raf.current = requestAnimationFrame(step);
  };
  useEffect(() => {
    if (have) play(1);
    return () => cancelAnimationFrame(raf.current);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [key]);
  const dead = tl.openMs != null && t >= tl.openMs;
  const hNow = heightAt(height, t);
  const ok = tl.marginMs != null && tl.marginMs > 0;

  // height of the conductor against time (the falling wire)
  const H = 210;
  const yH = (m: number) => 30 + (1 - m / height) * (H - 60);
  const curve = Array.from({ length: 61 }, (_, i) => {
    const ms = (i / 60) * tl.landMs;
    return `${i ? "L" : "M"}${x(ms).toFixed(1)},${yH(heightAt(height, ms)).toFixed(1)}`;
  }).join(" ");
  const ticks = Array.from({ length: Math.floor(span / 100) + 1 }, (_, i) => i * 100);
  return (
    <>
      <ScreenTitle title="Fall clock" sub={`F${feeder} ${sf?.name ?? ""}: from the moment the wire parts to the moment it lands`}
        right={have ? <span className="muted">break on <Phases mask={trip!.phases} /> · {causeText(trip!.cause)}{fs?.last_trip_wall_ms ? ` · ${new Date(fs.last_trip_wall_ms).toLocaleTimeString("en-GB")}` : ""}</span> : undefined} />
      {have ? (
        <div className={`fall-verdict ${ok ? "ok" : "bad"}`}>
          {ok ? `Dead ${fmt(tl.marginMs, 0)} ms before it lands, ${fmt(tl.heightAtDeadM, 1)} m above the ground.`
            : tl.openMs == null ? "Trip sent; the breaker has not reported open yet." : "Not dead before it landed."}
        </div>
      ) : (
        <div className="empty" style={{ marginBottom: 18 }}>
          No broken-conductor trip on F{feeder} since the relay started. The clock below shows the fall from {height} m for reference.
        </div>
      )}
      <div className="fall-hero">
        <Panel><Stat value={have ? fmt(tl.decisionMs, 1) : "-"} unit="ms" label="relay decision after the wire parted (measured)" color="var(--accent)" /></Panel>
        <Panel><Stat value={tl.openMs != null ? fmt(tl.openMs, 0) : "-"} unit="ms" label="breaker open, current zero (breaker IED report)" color={ok ? "var(--dead)" : undefined} /></Panel>
        <Panel><Stat value={fmt(tl.landMs, 0)} unit="ms" label={`wire lands (free fall from ${height} m, modelled)`} color="var(--text)" /></Panel>
      </div>
      <Panel title="The fall" right={
        <span className="no-print" style={{ display: "flex", gap: 8 }}>
          <button className="ghost" onClick={() => play(1)} disabled={!have}>replay</button>
          <button className="ghost" onClick={() => play(4)} disabled={!have}>slow ×4</button>
        </span>}>
        <svg className="svgbox" viewBox={`0 0 ${W} ${H + 120}`} role="img" aria-label="fall clock">
          {/* height against time */}
          <path d={`${curve} L${x(tl.landMs)},${yH(0)} L${x(0)},${yH(0)} Z`} fill="#9db6dc14" />
          <path d={curve} fill="none" stroke="#7c766a" strokeWidth={2} />
          <line x1={x(0)} y1={yH(0)} x2={W - RIGHT} y2={yH(0)} stroke="#eee5e0" strokeWidth={2} />
          <text x={x(0) - 10} y={yH(0) + 5} fill="#b6ad9f" fontSize={13} textAnchor="end">ground</text>
          <text x={x(0) - 10} y={yH(height) + 5} fill="#b6ad9f" fontSize={13} textAnchor="end">{fmt(height, 2)} m</text>
          {/* where the wire was when the line went dead */}
          {have && ok && (
            <g>
              <line x1={x(tl.openMs!)} y1={yH(tl.heightAtDeadM!)} x2={x(tl.openMs!)} y2={yH(0)} stroke="var(--dead)" strokeDasharray="3 4" />
              <circle cx={x(tl.openMs!)} cy={yH(tl.heightAtDeadM!)} r={6} fill="none" stroke="var(--dead)" strokeWidth={2} />
              <text x={x(tl.openMs!) + 12} y={yH(tl.heightAtDeadM!) + 24} fill="var(--dead)" fontSize={14} fontWeight={700}>
                line dead here, {fmt(tl.heightAtDeadM, 1)} m up
              </text>
            </g>
          )}
          {/* the wire now */}
          {have && <line x1={x(Math.min(t, tl.landMs))} y1={yH(hNow) - 3} x2={x(Math.min(t, tl.landMs))} y2={yH(hNow) + 3}
            stroke={dead ? "var(--dead)" : "var(--alarm)"} strokeWidth={10} strokeLinecap="round" />}
          {have && <circle cx={x(Math.min(t, tl.landMs))} cy={yH(hNow)} r={9} fill={dead ? "var(--dead)" : "var(--alarm)"}>
            {!dead && <animate attributeName="opacity" values="1;0.4;1" dur="0.4s" repeatCount="indefinite" />}
          </circle>}
          {have && (() => {
            const px = x(Math.min(t, tl.landMs));
            const nearEnd = px > W - 220;
            return (
              <text x={nearEnd ? px - 14 : px + 14} y={yH(hNow) - 14} textAnchor={nearEnd ? "end" : "start"}
                fill={dead ? "var(--dead)" : "#f4d3cf"} fontSize={15} fontWeight={700}>
                {t >= tl.landMs ? (dead ? "landed on a dead line" : "landed live") : `${dead ? "dead" : "live"} · ${fmt(hNow, 1)} m`}
              </text>
            );
          })()}
          {/* the timeline bar */}
          <g transform={`translate(0 ${H + 10})`}>
            <rect x={x(0)} y={20} width={x(span) - x(0)} height={34} rx={2} fill="#262722" />
            <rect x={x(0)} y={20} width={Math.max(0, x(Math.min(t, tl.openMs ?? t)) - x(0))} height={34} rx={2} fill="#e0736b55" />
            {tl.openMs != null && t > tl.openMs && (
              <rect x={x(tl.openMs)} y={20} width={Math.max(0, x(Math.min(t, tl.landMs)) - x(tl.openMs))} height={34} fill="#9db6dc55" />
            )}
            {ticks.map((ms) => (
              <g key={ms}>
                <line x1={x(ms)} y1={56} x2={x(ms)} y2={ms % 500 === 0 ? 66 : 61} stroke="#8a8375" />
                {ms % 500 === 0 && <text x={x(ms)} y={82} fill="#b6ad9f" fontSize={12} textAnchor="middle">{ms} ms</text>}
              </g>
            ))}
            <line x1={x(0)} y1={14} x2={x(0)} y2={56} stroke="#eee5e0" strokeWidth={3} />
            <text x={x(0) - 10} y={42} fill="#eee5e0" fontSize={14} fontWeight={700} textAnchor="end">wire parts</text>
            {have && <Marker x={x(tl.decisionMs)} label={`decision ${fmt(tl.decisionMs, 0)} ms`} color="var(--accent)" up anchor="start" />}
            {tl.openMs != null && <Marker x={x(tl.openMs)} label={`current zero ${fmt(tl.openMs, 0)} ms`} color="var(--dead)" anchor="start" />}
            <Marker x={x(tl.landMs)} label={`lands ${fmt(tl.landMs, 0)} ms`} color="var(--text)" up anchor="end" />
          </g>
        </svg>
        <div className="muted" style={{ fontSize: 13, marginTop: 6 }}>
          Decision and breaker times come from the relay and the breaker IED{slow > 1 ? `; replay ${slow}× slower than real time` : ""}.
          Landing time is a free-fall model from the conductor height; a hinged fall from one end takes longer.
          Free fall from {height} m takes {fmt(fallTimeMs(height), 0)} ms.
        </div>
      </Panel>
    </>
  );
}

function Marker({ x, label, color, up, anchor = "middle" }: { x: number; label: string; color: string; up?: boolean; anchor?: "start" | "middle" | "end" }) {
  const dx = anchor === "start" ? -2 : anchor === "end" ? 2 : 0;
  return (
    <g>
      <line x1={x} y1={up ? 4 : 18} x2={x} y2={56} stroke={color} strokeWidth={3} />
      <text x={x + dx} y={up ? 0 : 108} fill={color} fontSize={14} fontWeight={700} textAnchor={anchor}>{label}</text>
    </g>
  );
}
