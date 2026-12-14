import type { ReactNode } from "react";
import { PHASES, phaseList } from "../words";

export function Panel({ title, children, right, className }: { title?: string; children: ReactNode; right?: ReactNode;
  className?: string }) {
  return (
    <section className={`panel ${className ?? ""}`}>
      {(title || right) && (
        <div style={{ display: "flex", justifyContent: "space-between", alignItems: "baseline" }}>
          {title && <h2>{title}</h2>}
          {right}
        </div>
      )}
      {children}
    </section>
  );
}

export function Stat({ value, unit, label, color }: { value: ReactNode; unit?: string; label: string; color?: string }) {
  return (
    <div className="stat">
      <div className="v num" style={color ? { color } : undefined}>
        {value}
        {unit && <small>{unit}</small>}
      </div>
      <div className="k">{label}</div>
    </div>
  );
}

export function Phase({ p }: { p: (typeof PHASES)[number] }) {
  return <span className={`phase ${p}`}>{p}</span>;
}

export function Phases({ mask }: { mask: number }) {
  const ps = phaseList(mask);
  if (!ps.length) return <span className="muted">-</span>;
  return (
    <span style={{ display: "inline-flex", gap: 4 }}>
      {ps.map((p) => <Phase key={p} p={p} />)}
    </span>
  );
}

export function Badge({ kind, children }: { kind: "ok" | "warn" | "alarm" | "info" | "mute"; children: ReactNode }) {
  return <span className={`badge ${kind}`}>{children}</span>;
}

export function ScreenTitle({ title, sub, right }: { title: string; sub?: ReactNode; right?: ReactNode }) {
  return (
    <div className="screen-title">
      <h1>{title}</h1>
      {sub && <span className="sub">{sub}</span>}
      {right && <span style={{ marginLeft: "auto" }}>{right}</span>}
    </div>
  );
}

export const PHASE_STROKE = ["var(--pa)", "var(--pb)", "var(--pc)"];
export const PHASE_HALO = ["var(--pa-hi)", "var(--pb-hi)", "var(--pc-hi)"];

export function fmt(x: number | null | undefined, digits = 0): string {
  if (x == null || !Number.isFinite(x)) return "–";
  return x.toLocaleString("en-GB", { minimumFractionDigits: digits, maximumFractionDigits: digits });
}
