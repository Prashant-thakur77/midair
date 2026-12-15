import { useEffect, useState, useSyncExternalStore, type ReactNode } from "react";
import { BASE, REPLAY, loadSite, replayFrom, useLive } from "./live";
import type { Site, StateMsg } from "./types";
import { Network } from "./screens/Network";
import { FallClock } from "./screens/FallClock";
import { Phasors } from "./screens/Phasors";
import { Events } from "./screens/Events";
import { Lockout } from "./screens/Lockout";
import { Ticket } from "./screens/Ticket";
import { Evidence } from "./screens/Evidence";
import { Coverage } from "./screens/Coverage";

// ---- a small router over the History API (crewd serves index.html for these paths) ----
const routeListeners = new Set<() => void>();
window.addEventListener("popstate", () => routeListeners.forEach((l) => l()));

// the replay build lives under BASE: routes are written without it
const here = () => location.pathname.slice(BASE.length) + location.search;

export function navigate(path: string) {
  if (path !== here()) {
    history.pushState(null, "", BASE + path);
    routeListeners.forEach((l) => l());
  }
}

function useRoute(): string {
  return useSyncExternalStore((l) => {
    routeListeners.add(l);
    return () => routeListeners.delete(l);
  }, here);
}

export function Link({ to, children, className }: { to: string; children: ReactNode; className?: string }) {
  return (
    <a href={BASE + to} className={className} onClick={(e) => {
      if (e.metaKey || e.ctrlKey || e.shiftKey || e.button !== 0) return;
      e.preventDefault();
      navigate(to);
    }}>{children}</a>
  );
}

// ---- the selected feeder (?f=N), shared by every screen ----
export function useFeeder(): [number, (f: number) => void] {
  const route = useRoute();
  const f = Number(new URLSearchParams(route.split("?")[1] ?? "").get("f")) || 1;
  return [f, (n: number) => navigate(`${location.pathname.slice(BASE.length)}?f=${n}`)];
}

export function useSite(): Site | null {
  const [site, setSite] = useState<Site | null>(null);
  useEffect(() => {
    loadSite().then(setSite).catch(() => setSite(null));
  }, []);
  return site;
}

const icon = (d: string) => (
  <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth={2} strokeLinecap="round"
    strokeLinejoin="round"><path d={d} /></svg>
);

const SCREENS = [
  { path: "/network", name: "Network", icon: icon("M3 12h4l3-8 4 16 3-8h4") },
  { path: "/fall", name: "Fall clock", icon: icon("M12 2v6M12 22a8 8 0 1 0 0-16 8 8 0 0 0 0 16zM12 14l3-3") },
  { path: "/phasors", name: "Phasors & waves", icon: icon("M12 12l7-7M12 12l-7 4M12 12l2 9M3 12a9 9 0 1 0 18 0 9 9 0 0 0-18 0") },
  { path: "/events", name: "Events", icon: icon("M4 6h16M4 12h16M4 18h10") },
  { path: "/lockout", name: "Lockout", icon: icon("M6 11V7a6 6 0 0 1 12 0v4M5 11h14v10H5z") },
  { path: "/ticket", name: "Crew ticket", icon: icon("M4 4h16v16H4zM8 9h8M8 13h8M8 17h5") },
  { path: "/evidence", name: "Evidence", icon: icon("M9 12l2 2 4-4M12 3l8 4v5c0 5-3.5 8-8 9-4.5-1-8-4-8-9V7z") },
  { path: "/coverage", name: "Coverage map", icon: icon("M3 6l6-3 6 3 6-3v15l-6 3-6-3-6 3z") },
];

function feederStatus(state: StateMsg | null, f: number): string {
  const fs = state?.feeders.find((x) => x.feeder === f);
  if (!fs) return "unknown";
  if (fs.lock?.blind) return "blind";
  return fs.lock?.state ?? "unknown";
}

function fmtT(t: number) {
  return `${Math.floor(t / 60)}:${String(Math.floor(t % 60)).padStart(2, "0")}`;
}

// what the replay build shows above every screen: what this is, where the recording is, what is happening
function ReplayBar() {
  const live = useLive();
  const r = live.replay;
  if (!r) return <div className="replay-bar"><b>Recorded session</b><span className="muted">loading the recording&hellip;</span></div>;
  return (
    <div className="replay-bar">
      <b>Recorded session of the real relay</b>
      <span className="muted">every MIDAIR process, host build, simulated feeder &middot; recorded {r.recorded.replace("T", " ").replace("Z", " UTC")} &middot; commit {r.commit}</span>
      <span className="replay-t num">{fmtT(r.t)} / {fmtT(r.length)}</span>
      <span className="replay-cap">{r.caption}</span>
      <button className="ghost" onClick={() => replayFrom(0)}>{r.ended ? "Play again" : "Restart"}</button>
    </div>
  );
}

function Clock() {
  const [now, setNow] = useState(new Date());
  useEffect(() => {
    const t = setInterval(() => setNow(new Date()), 500);
    return () => clearInterval(t);
  }, []);
  return <span className="clock num">{now.toLocaleTimeString("en-GB")}</span>;
}

export function App() {
  const route = useRoute();
  const live = useLive();
  const site = useSite();
  const [feeder, setFeeder] = useFeeder();
  const path = route.split("?")[0];
  const n = live.state?.feeders.length ?? site?.feeders.length ?? 0;
  const stale = !REPLAY && live.connected && live.lastMsgAt > 0 && Date.now() - live.lastMsgAt > 2000;
  const locked = live.state?.feeders.filter((f) => f.lock && f.lock.state !== "closed").length ?? 0;
  useEffect(() => {
    if (path === "/") navigate("/network");
  }, [path]);
  let screen: ReactNode;
  if (path.startsWith("/fall")) screen = <FallClock />;
  else if (path.startsWith("/phasors")) screen = <Phasors />;
  else if (path.startsWith("/events")) screen = <Events />;
  else if (path.startsWith("/lockout")) screen = <Lockout />;
  else if (path.startsWith("/ticket")) screen = <Ticket />;
  else if (path.startsWith("/evidence")) screen = <Evidence />;
  else if (path.startsWith("/coverage")) screen = <Coverage />;
  else screen = <Network />;
  return (
    <div className={`shell${REPLAY ? " replay" : ""}`}>
      <header className="top">
        <div className="brand"><span className="dot" />MIDAIR</div>
        <div className="substation">{site?.substation ?? "substation"}</div>
        <div className="chips">
          {Array.from({ length: n }, (_, i) => i + 1).map((f) => {
            const st = feederStatus(live.state, f);
            return (
              <button key={f} className={`chip st-${st} ${f === feeder ? "sel" : ""}`} onClick={() => setFeeder(f)}
                title={`F${f}: ${st.replace(/_/g, " ")}`}>
                F{f}
              </button>
            );
          })}
        </div>
        <div className="spacer" />
        {locked > 0 && <span className="badge alarm">{locked} feeder{locked > 1 ? "s" : ""} not closed</span>}
        <div className="conn">
          <i style={{ background: live.connected && !stale ? "var(--ok)" : "var(--alarm)" }} />
          {REPLAY ? (live.replay?.ended ? "replay ended" : "replay") : live.connected ? (stale ? "no data" : "live") : "connecting"}
          {live.state && !live.state.lockoutd && <span className="badge alarm">lockoutd not reachable</span>}
        </div>
        {!REPLAY && <Clock />}
      </header>
      {REPLAY && <ReplayBar />}
      <nav className="side">
        {SCREENS.map((s) => (
          <Link key={s.path} to={`${s.path}?f=${feeder}`} className={path.startsWith(s.path) ? "on" : ""}>
            {s.icon}<span>{s.name}</span>
          </Link>
        ))}
        <div className="foot">Protection runs on the relay processes; this screen only reads, and asks lockoutd to close.</div>
      </nav>
      <main>{screen}</main>
    </div>
  );
}
