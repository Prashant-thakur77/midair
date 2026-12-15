import type { FarendNode, Topology } from "../types";
import { PHASES } from "../words";

export interface SpanStyle {
  color: string;
  width?: number;
  dash?: string;
  glow?: boolean;
  title?: string;
}

interface Props {
  topo: Topology;
  height?: number;
  spanStyle: (edge: Topology["edges"][number]) => SpanStyle;
  breakerClosed?: boolean | null;
  farend?: FarendNode[] | null;
  markers?: { span: string; text: string; color: string }[];
  showNames?: boolean;
}

const PAD = 40;

export function FeederMap({ topo, height = 520, spanStyle, breakerClosed, farend, markers = [], showNames }: Props) {
  const [x0, y0, x1, y1] = topo.bounds;
  const w = Math.max(x1 - x0, 1);
  const h = Math.max(y1 - y0, 1);
  const W = 1000;
  const H = Math.max(360, Math.min(900, (W * h) / w));
  const s = Math.min((W - 2 * PAD) / w, (H - 2 * PAD) / h);
  // symbols and text keep their on-screen size when a tall diagram is shrunk to fit `height`
  const k = Math.max(1, H / height);
  const ox = (W - w * s) / 2;
  const oy = (H - h * s) / 2;
  const P = (b: string): [number, number] | null => {
    const p = topo.buses[b];
    return p ? [ox + (p[0] - x0) * s, H - oy - (p[1] - y0) * s] : null;
  };
  const relay = P(topo.relay_bus);
  const mid = (a: [number, number], b: [number, number]): [number, number] => [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2];
  return (
    <svg className="svgbox" viewBox={`0 0 ${W} ${H}`} style={{ maxHeight: height }} role="img"
      aria-label={`${topo.name} single-line diagram`}>
      <defs>
        <filter id="glow" x="-50%" y="-50%" width="200%" height="200%">
          <feGaussianBlur stdDeviation="4" result="b" />
          <feMerge><feMergeNode in="b" /><feMergeNode in="SourceGraphic" /></feMerge>
        </filter>
      </defs>
      {topo.edges.map((e) => {
        const a = P(e.bus1), b = P(e.bus2);
        if (!a || !b) return null;
        if (!e.span) {
          if (e.kind === "transformer" || e.kind === "regulator") {
            const m = mid(a, b);
            return (
              <g key={e.name}>
                <line x1={a[0]} y1={a[1]} x2={b[0]} y2={b[1]} stroke="#55564c" strokeWidth={2 * k} />
                <circle cx={m[0] - 4 * k} cy={m[1]} r={6 * k} fill="none" stroke="#b6ad9f" strokeWidth={1.5 * k} />
                <circle cx={m[0] + 4 * k} cy={m[1]} r={6 * k} fill="none" stroke="#b6ad9f" strokeWidth={1.5 * k} />
              </g>
            );
          }
          return <line key={e.name} x1={a[0]} y1={a[1]} x2={b[0]} y2={b[1]} stroke="#55564c" strokeWidth={2 * k}
            strokeDasharray="5 4" />;
        }
        const st = spanStyle(e);
        return (
          <g key={e.name}>
            <title>{st.title ?? `span ${e.name}, phases ${e.phases.map((p) => PHASES[p - 1]).join("")}`}</title>
            <line x1={a[0]} y1={a[1]} x2={b[0]} y2={b[1]} stroke={st.color} strokeWidth={(st.width ?? 4) * k}
              strokeDasharray={st.dash} strokeLinecap="round" filter={st.glow ? "url(#glow)" : undefined} />
            {showNames && (
              <text x={mid(a, b)[0] + 4} y={mid(a, b)[1] - 5} fill="#9a9285" fontSize={11 * k}>{e.name}</text>
            )}
          </g>
        );
      })}
      {Object.entries(topo.loads_kw).map(([bus, kw]) => {
        const p = P(bus);
        if (!p) return null;
        const r = Math.max(2.5, Math.min(7, Math.sqrt(kw) / 6)) * k;
        return <circle key={`ld-${bus}`} cx={p[0]} cy={p[1]} r={r} fill="#35362f" stroke="#8a8375" />;
      })}
      {topo.farends.map((fe, i) => {
        const p = P(fe.bus);
        if (!p) return null;
        const n = farend?.[i];
        const ring = !n ? "#8a8375" : n.fresh ? "var(--ok)" : "var(--alarm)";
        return (
          <g key={`fe-${i}`}>
            <title>{`far-end node ${i} at bus ${fe.bus}: ${n ? (n.fresh ? `fresh, ${n.age_ms.toFixed(0)} ms` : "stale") : "no data"}`}</title>
            <circle cx={p[0]} cy={p[1]} r={17 * k} fill="#151612" stroke={ring} strokeWidth={3 * k} />
            {fe.phases.map((ph, k) => {
              const present = n ? (n.present >> (ph - 1)) & 1 : 0;
              const ang = (-90 + k * (360 / fe.phases.length)) * (Math.PI / 180);
              const cx = p[0] + (fe.phases.length > 1 ? 7 * k * Math.cos(ang) : 0);
              const cy = p[1] + (fe.phases.length > 1 ? 7 * k * Math.sin(ang) : 0);
              return <circle key={ph} cx={cx} cy={cy} r={4.2 * k}
                fill={present ? ["var(--pa-hi)", "var(--pb-hi)", "var(--pc-hi)"][ph - 1] : "#2a2b25"}
                stroke={present ? "none" : "var(--alarm)"} strokeWidth={1.2 * k} />;
            })}
            <text x={p[0]} y={p[1] + 32 * k} fill="#b6ad9f" fontSize={12 * k} textAnchor="middle">N{i}</text>
          </g>
        );
      })}
      {markers.map((m, i) => {
        const e = topo.edges.find((x) => x.name === m.span);
        const a = e && P(e.bus1), b = e && P(e.bus2);
        if (!a || !b) return null;
        const c = mid(a, b);
        return (
          <g key={`mk-${i}`}>
            <circle cx={c[0]} cy={c[1]} r={14 * k} fill="none" stroke={m.color} strokeWidth={2.5 * k}>
              <animate attributeName="r" values={`${12 * k};${20 * k};${12 * k}`} dur="1.6s" repeatCount="indefinite" />
              <animate attributeName="opacity" values="1;0.35;1" dur="1.6s" repeatCount="indefinite" />
            </circle>
            <rect x={c[0] + 18 * k} y={c[1] - 26 * k} rx={2 * k} width={(m.text.length * 7.4 + 14) * k} height={22 * k} fill="#151612"
              stroke={m.color} strokeWidth={k} />
            <text x={c[0] + 25 * k} y={c[1] - 11 * k} fill={m.color} fontSize={13 * k} fontWeight={700}>{m.text}</text>
          </g>
        );
      })}
      {relay && (
        <g>
          <title>{`feeder breaker: ${breakerClosed == null ? "unknown" : breakerClosed ? "closed" : "open"}`}</title>
          <rect x={relay[0] - 13 * k} y={relay[1] - 13 * k} width={26 * k} height={26 * k} rx={3 * k}
            fill={breakerClosed ? "var(--alarm)" : breakerClosed === false ? "#151612" : "#35362f"}
            stroke={breakerClosed === false ? "var(--ok)" : "#eee5e0"} strokeWidth={3 * k} />
          <text x={relay[0]} y={relay[1] - 22 * k} fill="#eee5e0" fontSize={13 * k} fontWeight={700} textAnchor="middle">
            52{breakerClosed === undefined ? "" : breakerClosed === null ? " ?" : breakerClosed ? " CLOSED" : " OPEN"}
          </text>
        </g>
      )}
    </svg>
  );
}
