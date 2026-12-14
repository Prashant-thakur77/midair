// Messages from crewd (qnx/crewd/crewd.c). Field names follow the C side.

export type Triple = [number, number, number];

export interface Decision {
  trip: boolean;
  cause: string;
  phases: number; // bit 0 = A, 1 = B, 2 = C
  sample_event: number;
  sample_decision: number;
  decision_ms: number;
  margin: number;
  path: string[];
}

export interface Measures {
  i_change: Triple; // (I now - I before) / I before, per phase
  v_pu: Triple;
  farend_lost_frac: number;
  ms_since_event?: number;
  farend_data?: boolean;
}

export interface Relay {
  feeder: number;
  alive: boolean;
  age_ms: number;
  state: "warmup" | "normal" | "event" | "holdoff" | "tripped" | "open" | "unknown";
  mode: number;
  i_rms: Triple;
  v_rms: Triple;
  i_ang: Triple;
  v_ang: Triple;
  i012: Triple;
  samples: number;
  lost_samples: number;
  deadline_misses: number;
  max_latency_us: number;
  farend_nodes: number;
  n_events: number;
  trip_seq: number;
  evidence_id: number;
  settings_crc: string;
  last_event: Decision;
  trip: Decision;
  measures: Measures;
}

export interface Lock {
  state: "closed" | "tripped" | "locked" | "close_pending_test" | "unknown";
  blind: boolean;
  breaker_closed: boolean;
  breaker_healthy: boolean;
  tokens: number;
  linecheck_pass: boolean;
  cause: number;
  phases: number;
  fire_season: boolean;
  span_hint: number;
  evidence_id: number;
  since_ms: number;
  blind_ms_total: number;
  trips: number;
  closes: number;
}

export interface FarendNode {
  node: number;
  phases: number;
  present: number;
  fresh: boolean;
  age_ms: number;
  rms_v: Triple;
}

export interface FeederState {
  feeder: number;
  relay: Relay | null;
  lock: Lock | null;
  farend: FarendNode[] | null;
  last_trip: Decision | null; // kept by crewd: the relay clears its own when re-armed
  last_trip_wall_ms: number | null;
  timing: { trip_mono_ms: number | null; breaker_open_after_trip_ms: number | null };
}

export interface LikelySpan {
  span: string;
  phase: "A" | "B" | "C";
  lost_frac: number;
}

export interface FeederLabel {
  feeder: number;
  span_table: string | null;
  labelled: boolean;
  count?: number;
  n_events?: number;
  trip_seq?: number;
  evidence_id?: number;
  tripped?: boolean;
  cause?: string;
  phases?: number;
  label?: string;
  probabilities?: Record<string, number>;
  lost_frac?: number;
  likely_spans?: LikelySpan[];
  /** the label made for the newest trip, kept when later events replace the newest label */
  last_trip?: Omit<FeederLabel, "feeder" | "span_table" | "last_trip"> | null;
}

export interface Labels {
  advice_only: true;
  model: string;
  classes: string[];
  feeders: FeederLabel[];
}

export interface StateMsg {
  type: "state";
  seq: number;
  wall_ms: number;
  lockoutd: boolean;
  edged_age_ms: number;
  events_version: number;
  feeders: FeederState[];
  labels: Labels | null;
}

export interface EventEntry {
  feeder: number;
  dir: string;
  time: string;
  cause: string;
}

export interface EventsMsg {
  type: "events";
  version: number;
  events: EventEntry[];
}

export interface WaveMsg {
  type: "wave";
  feeder: number;
  fs: number;
  end: number;
  i_scale: number;
  v_scale: number;
  ch: { ia: number[]; ib: number[]; ic: number[]; va: number[]; vb: number[]; vc: number[] };
}

export interface CloseResult {
  type: "close_result";
  feeder: number;
  crew?: number;
  result: string;
  code: number;
  state?: string;
  words: string;
  at?: number;
}

export interface EventRecord {
  feeder: number;
  kind: string;
  platform: string;
  record: string;
  fs: number;
  decision: Omit<Decision, "decision_ms"> & { decision_ms?: number };
  measures?: Measures;
  settings_crc: string;
  samples: number;
  pre_samples: number;
  post_samples: number;
  lost_in_record: number;
  digital: string[];
}

export interface SiteFeeder {
  feeder: number;
  name: string;
  model: string; // feeder drawing in /feeders/<model>.json
  physical: boolean;
  height_m: number; // conductor height for the fall model
}

export interface Site {
  substation: string;
  feeders: SiteFeeder[];
}

export interface Topology {
  name: string;
  relay_line: string;
  relay_bus: string;
  relay_bus2: string | null;
  bounds: [number, number, number, number];
  buses: Record<string, [number, number]>;
  edges: { name: string; bus1: string; bus2: string; phases: number[]; kind: string; span: boolean }[];
  farends: { bus: string; phases: number[] }[];
  loads_kw: Record<string, number>;
  covered: Record<string, boolean>;
}
