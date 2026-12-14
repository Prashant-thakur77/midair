// Everything the HMI says in words: causes, lock reasons, and the relay's
// decision path as a sentence a protection engineer can check.
import type { Decision, FeederLabel, Measures } from "./types";

export const PHASES = ["A", "B", "C"] as const;

export function phaseList(mask: number): (typeof PHASES)[number][] {
  return PHASES.filter((_, i) => (mask >> i) & 1);
}

export function phaseText(mask: number): string {
  const p = phaseList(mask);
  if (p.length === 0) return "no phase";
  if (p.length === 1) return `phase ${p[0]}`;
  return `phases ${p.slice(0, -1).join(", ")} and ${p[p.length - 1]}`;
}

const CAUSE: Record<string, string> = {
  none: "no trip",
  break_farend: "broken conductor, confirmed by the far end",
  break_single: "broken conductor, single-ended",
  break_deadline: "undecided at the deadline (fire season)",
  hif_ground: "conductor arcing on the ground",
  oc50: "phase overcurrent, instantaneous",
  oc51: "phase overcurrent, time delayed",
  oc50n: "earth fault, instantaneous",
  oc51n: "earth fault, time delayed",
  negseq_46bc: "negative-sequence broken-conductor element",
  event: "event, no trip",
};

export function causeText(cause: string): string {
  return CAUSE[cause] ?? cause.replace(/_/g, " ");
}

export function isBreak(cause: string): boolean {
  return cause.startsWith("break_");
}

// lockoutd lock causes: md_cause numbers, plus its own (lock_core.h)
const MD_CAUSES = ["none", "break_farend", "break_single", "break_deadline", "hif_ground", "oc50", "oc51", "oc50n",
  "oc51n", "negseq_46bc"];

export function lockCauseText(cause: number): string {
  if (cause === 100) return "no valid lock record at start-up: unknown is locked";
  if (cause === 101) return "the feeder's relay went blind in fire season";
  if (cause === 102) return "the line check found a phase missing at the far end";
  return causeText(MD_CAUSES[cause] ?? `cause ${cause}`);
}

export function lockStateText(state: string): string {
  switch (state) {
    case "closed": return "Closed";
    case "tripped": return "Tripped";
    case "locked": return "Locked out";
    case "close_pending_test": return "Line check running";
    default: return "Unknown";
  }
}

const pct = (x: number) => `${Math.round(Math.abs(x) * 100)}%`;

/** The decision path in words, e.g. "Phase B current fell 61%, voltage stayed
 *  normal, the far end lost phase B. Decided 18 ms after the event: break." */
export function decisionSentence(d: Decision, m?: Measures): string {
  const parts: string[] = [];
  const has = (p: string) => d.path.includes(p);
  const drops = PHASES.filter((_, i) => has(`drop_${"abc"[i]}`));
  for (const ph of drops) {
    const i = PHASES.indexOf(ph);
    const ch = m ? m.i_change[i] : NaN;
    parts.push(Number.isFinite(ch) && ch < 0 ? `phase ${ph} current fell ${pct(ch)}` : `phase ${ph} current fell`);
  }
  if (has("no_drop")) parts.push("no phase current fell");
  if (has("v_healthy")) parts.push("voltage stayed normal");
  if (has("v_dip")) parts.push("voltage dipped");
  if (has("three_phase")) parts.push("all three phases changed together");
  if (has("burst")) parts.push("a current burst came first");
  if (has("fault_rise")) parts.push("the missing phase had risen in current first, as a fault cleared by a fuse does");
  else if (has("oc_recent")) parts.push("overcurrent was seen just before");
  if (has("farend_lost")) {
    const lost = d.phases ? phaseText(d.phases) : "a phase";
    parts.push(m && m.farend_lost_frac > 0 ? `the far end lost ${lost} (${pct(m.farend_lost_frac)} of its live phases)`
      : `the far end lost ${lost}`);
  }
  if (has("farend_present")) parts.push("the far end still saw every phase");
  if (has("farend_stale")) parts.push("far-end data was stale");
  if (has("single_ended")) parts.push("decided from the station end alone");
  if (has("hif")) parts.push("arcing harmonics on the ground");
  if (has("deadline")) parts.push("no verdict by the deadline");
  let s = parts.length ? parts.join(", ") : "no detail recorded";
  s = s[0].toUpperCase() + s.slice(1);
  const verdict = d.trip ? causeText(d.cause) : "no trip";
  return `${s}. Decided ${d.decision_ms.toFixed(d.decision_ms < 10 ? 1 : 0)} ms after the event: ${verdict}.`;
}

export const LABEL_TEXT: Record<string, string> = {
  break: "broken conductor",
  load_change: "load change",
  fuse: "fuse operation",
  motor_start: "motor start",
  capacitor: "capacitor switching",
  der_trip: "DER trip",
  other: "other",
};

/** The labeller's advice for the newest trip: the newest label if it is a trip, else the trip label it kept. */
export function tripLabel(fl: FeederLabel | undefined | null) {
  if (!fl?.labelled) return null;
  if (fl.tripped) return fl;
  return fl.last_trip?.labelled && fl.last_trip.tripped ? fl.last_trip : null;
}

/** Record names carry the trigger time in UTC ("20261214T202154.340"); show it in the screen's local time like the header clock. */
export function recordTime(t: string): string {
  const m = /^(\d{4})(\d{2})(\d{2})T(\d{2})(\d{2})(\d{2})(\.\d+)?/.exec(t);
  if (!m) return t;
  const ms = m[7] ? Math.round(parseFloat(m[7]) * 1000) : 0;
  const d = new Date(Date.UTC(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6], ms));
  const p = (n: number, w = 2) => String(n).padStart(w, "0");
  return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}.${p(d.getMilliseconds(), 3)}`;
}
