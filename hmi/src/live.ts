// The live connection to crewd: one WebSocket, reconnecting, shared by every
// screen through a small store (useSyncExternalStore).
import { useSyncExternalStore } from "react";
import type { CloseResult, EventsMsg, Site, StateMsg, Topology, WaveMsg } from "./types";

export interface LiveSnapshot {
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

export function send(m: object) {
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
  if (!ws) connect();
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

export const loadSite = () => fetchJson<Site>("/site.json");
export const loadTopology = (model: string) => fetchJson<Topology>(`/feeders/${model}.json`);
