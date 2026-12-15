import { useEffect, useState } from "react";
import { Panel, ScreenTitle, Stat, fmt } from "../components/Common";
import { FeederMap } from "../components/FeederMap";
import { fetchJson, at } from "../live";
import { useTopology } from "./Network";

interface SpanCov { covered: boolean; breaks: number; air: number; ground: number; missed: number; air_rate: number | null }
interface FeederCov {
  spans: Record<string, SpanCov>;
  covered: { span_phases: number; breaks: number; air: number; air_rate: number | null };
  blind_zone: { span_phases: number; breaks: number; air: number; air_rate: number | null };
  covered_share_of_span_phases: number;
}
interface CoverageFile { split: string; mode: string; source: string; feeders: Record<string, FeederCov> }

const COL = { high: "#8fd09b", low: "#d9a54a", blind: "#e0736b", none: "#4a4b42" };

export function spanColor(vals: (SpanCov | undefined)[]): string {
  const one = (v?: SpanCov) => {
    if (!v) return COL.none;
    if (!v.breaks) return v.covered ? COL.none : COL.blind;
    const r = v.air_rate ?? 0;
    return r >= 0.9 ? COL.high : r > 0 ? COL.low : COL.blind;
  };
  const cs = vals.map(one);
  return cs.includes(COL.blind) ? COL.blind : cs.includes(COL.low) ? COL.low : cs.includes(COL.high) ? COL.high : COL.none;
}

export function Coverage() {
  const [cov, setCov] = useState<CoverageFile | null>(null);
  const [err, setErr] = useState(false);
  const [name, setName] = useState<string>("ieee34");
  useEffect(() => {
    fetchJson<CoverageFile>(at("/evidence/coverage/coverage.json")).then(setCov).catch(() => setErr(true));
  }, []);
  const topo = useTopology(name);
  const fc = cov?.feeders[name];
  return (
    <>
      <ScreenTitle title="Coverage map" sub={cov ? `held-out feeders, MIDAIR ${cov.mode} mode, from ${cov.source}` : "where a falling wire is made dead before it lands"}
        right={<span style={{ display: "flex", gap: 8 }}>{Object.keys(cov?.feeders ?? { ieee34: 0, ieee123: 0 }).map((n) => (
          <button key={n} className="ghost" style={n === name ? { borderColor: "var(--accent)", color: "var(--accent)" } : undefined} onClick={() => setName(n)}>{n.toUpperCase()}</button>))}</span>} />
      {err && <div className="empty">The coverage file is not on this unit (evidence/coverage/coverage.json, written by host/eval/coverage.py).</div>}
      {fc && (
        <div className="grid g4" style={{ marginBottom: 16 }}>
          <Panel><Stat value={`${fc.covered.span_phases}/${fc.covered.span_phases + fc.blind_zone.span_phases}`} label="span-phases a far-end node can see" /></Panel>
          <Panel><Stat value={`${fc.covered.air}/${fc.covered.breaks}`} label="test breaks there made dead before landing" color="var(--ok)" /></Panel>
          <Panel><Stat value={fc.blind_zone.span_phases} label="span-phases in the blind zone" color="var(--alarm)" /></Panel>
          <Panel><Stat value={`${fc.blind_zone.air}/${fc.blind_zone.breaks}`} label="test breaks in the blind zone made dead before landing" color="var(--alarm)" /></Panel>
        </div>
      )}
      <Panel title={`${name.toUpperCase()} by span`}>
        {topo && fc ? (
          <FeederMap topo={topo} height={640} showNames={name === "ieee34"}
            spanStyle={(e) => {
              const vals = e.phases.map((p) => fc.spans[`${e.name}:${p}`]);
              const t = vals.map((v, i) => `${"ABC"[e.phases[i] - 1]}: ${v ? (v.breaks ? `${v.air}/${v.breaks} dead before landing` : "no test break") : "?"}${v && !v.covered ? " (blind)" : ""}`).join(", ");
              return { color: spanColor(vals), width: 5, title: `span ${e.name}: ${t}` };
            }} />
        ) : <div className="empty">Loading…</div>}
        <div className="legend">
          <span><i style={{ background: COL.high }} />dead before landing in at least 90% of test breaks</span>
          <span><i style={{ background: COL.low }} />sometimes</span>
          <span><i style={{ background: COL.blind }} />blind zone: no far-end node sees this phase</span>
          <span><i style={{ background: COL.none }} />no test break</span>
        </div>
        {fc && <p className="muted" style={{ marginBottom: 0 }}>
          {fmt(fc.covered_share_of_span_phases * 100, 0)}% of this feeder's span-phases have a far-end node beyond them. The blind zone is shown, not hidden: a break there was not made dead in time in these tests. More far-end nodes, or a single-ended method that works alone, are what would shrink it.
        </p>}
      </Panel>
    </>
  );
}
