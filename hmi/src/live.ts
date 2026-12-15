// The live connection to crewd: one WebSocket, reconnecting, shared by every
// screen through a small store (useSyncExternalStore).
import { useSyncExternalStore } from "react";
import type { CloseResult, EventsMsg, Site, StateMsg, Topology, WaveMsg } from "./types";

export interface ReplayInfo {
  t: number;              // seconds into the recording
  length: number;
  caption: string;
  ended: boolean;
  recorded: string;       // UTC time of the recording
  commit: string;
}

export interface LiveSnapshot {
  replay?: ReplayInfo;
  connected: boolean;
  state: StateMsg | null;
  events: EventsMsg | null;
  waves: Record<number, WaveMsg>;
  closeResults: CloseResult[];
  lastMsgAt: number;
}

let snap: LiveSnapshot = { connected: false, state: null, events: null, waves: {}, closeResults: [], lastMsgAt: 0 };
const listeners = new Set<() => void>();
let ws: WebSocket | null = null;

// The replay build (npm run build:replay) is served from a sub-path and plays a session recorded
// from the real relay (tools/record_hmi_session.py) instead of opening a WebSocket.
export const REPLAY = import.meta.env.VITE_REPLAY === "1";
export const BASE = import.meta.env.BASE_URL.replace(/\/$/, "");
export const at = (path: string) => BASE + path;
let watching = 0;
let retry = 500;

function set(p: Partial<LiveSnapshot>) {
  snap = { ...snap, ...p };
  listeners.forEach((l) => l());
}

function url(): string {
  const proto = location.protocol === "https:" ? "wss:" : "ws:";
  return `${proto}//${location.host}/ws`;
}

function connect() {
  ws = new WebSocket(url());
  ws.onopen = () => {
    retry = 500;
    set({ connected: true });
    if (watching) send({ type: "watch", feeder: watching });
  };
  ws.onmessage = (ev) => {
    let m: { type?: string };
    try {
      m = JSON.parse(ev.data as string);
    } catch {
      return;
    }
    const now = Date.now();
    if (m.type === "state") set({ state: m as StateMsg, lastMsgAt: now });
    else if (m.type === "events") set({ events: m as EventsMsg, lastMsgAt: now });
    else if (m.type === "wave") {
      const w = m as WaveMsg;
      set({ waves: { ...snap.waves, [w.feeder]: w }, lastMsgAt: now });
    } else if (m.type === "close_result")
      set({ closeResults: [{ ...(m as CloseResult), at: now }, ...snap.closeResults].slice(0, 20), lastMsgAt: now });
  };
  ws.onclose = () => {
    set({ connected: false });
    ws = null;
    setTimeout(connect, retry);
    retry = Math.min(retry * 2, 5000);
  };
  ws.onerror = () => ws?.close();
}

type Session = { recorded_utc: string; commit: string; length_s: number; captions: [number, string][]; msgs: [number, { type?: string }][] };
let session: Session | null = null;
let replayTimer = 0;

function deliver(m: { type?: string }) {
  const now = Date.now();
  if (m.type === "state") set({ state: m as StateMsg, lastMsgAt: now });
  else if (m.type === "events") set({ events: m as EventsMsg, lastMsgAt: now });
  else if (m.type === "wave") {
    const w = m as WaveMsg;
    set({ waves: { ...snap.waves, [w.feeder]: w }, lastMsgAt: now });
  } else if (m.type === "close_result")
    set({ closeResults: [{ ...(m as CloseResult), at: now }, ...snap.closeResults].slice(0, 20), lastMsgAt: now });
}

export function replayFrom(t0 = 0) {
  if (!session) return;
  const S = session;
  clearTimeout(replayTimer);
  // rebuild the state at t0 from the start, then play on in real time
  snap = { ...snap, state: null, events: null, waves: {}, closeResults: [] };
  let i = 0;
  for (; i < S.msgs.length && S.msgs[i][0] <= t0; i++) deliver(S.msgs[i][1]);
  const start = performance.now() - t0 * 1000;
  const caption = (t: number) => {
    let c = "";
    for (const [ct, text] of S.captions) if (ct <= t) c = text;
    return c;
  };
  const info = (t: number, ended: boolean): ReplayInfo =>
    ({ t, length: S.length_s, caption: caption(t), ended, recorded: S.recorded_utc, commit: S.commit });
  const step = () => {
    const t = (performance.now() - start) / 1000;
    while (i < S.msgs.length && S.msgs[i][0] <= t) deliver(S.msgs[i++][1]);
    const ended = t >= S.length_s;
    set({ connected: true, replay: info(Math.min(t, S.length_s), ended), lastMsgAt: Date.now() });
    if (!ended) replayTimer = window.setTimeout(step, 100);
  };
  step();
}

function startReplay() {
  fetch(at("/session.json")).then((r) => r.json()).then((s: Session) => {
    session = s;
    replayFrom(0);
  }).catch(() => set({ connected: false }));
}

export function send(m: object) {
  if (REPLAY) return;
  if (ws && ws.readyState === WebSocket.OPEN) ws.send(JSON.stringify(m));
}

export function watch(feeder: number) {
  watching = feeder;
  send({ type: "watch", feeder });
}

export function requestClose(feeder: number, crew: number, pin: string) {
  send({ type: "close", feeder, crew, pin });
}

function subscribe(l: () => void) {
  listeners.add(l);
  if (REPLAY) {
    if (!session && !replayTimer) { replayTimer = -1; startReplay(); }
  } else if (!ws) connect();
  return () => listeners.delete(l);
}

export function useLive(): LiveSnapshot {
  return useSyncExternalStore(subscribe, () => snap);
}

// ---- static data: site description and feeder drawings ----

const cache = new Map<string, Promise<unknown>>();

export function fetchJson<T>(path: string): Promise<T> {
  if (!cache.has(path))
    cache.set(path, fetch(path).then((r) => {
      if (!r.ok) throw new Error(`${path}: ${r.status}`);
      return r.json();
    }).catch((e) => {
      cache.delete(path);
      throw e;
    }));
  return cache.get(path) as Promise<T>;
}

export const loadSite = () => fetchJson<Site>(at("/site.json"));
export const loadTopology = (model: string) => fetchJson<Topology>(at(`/feeders/${model}.json`));
