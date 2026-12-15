import { useState } from "react";
import { Link, useFeeder } from "../App";
import { Badge, Panel, Phases, ScreenTitle, Stat, fmt } from "../components/Common";
import { REPLAY, requestClose, useLive } from "../live";
import { lockCauseText, lockStateText } from "../words";
import { lockBadge } from "./Network";

function Rule({ ok, text, detail }: { ok: boolean | null; text: string; detail?: string }) {
  return (
    <li style={{ display: "flex", gap: 12, alignItems: "baseline", padding: "8px 0", borderBottom: "1px solid #2c2d27" }}>
      <span style={{ fontWeight: 900, width: 22, color: ok == null ? "var(--faint)" : ok ? "var(--ok)" : "var(--alarm)" }}>
        {ok == null ? "·" : ok ? "✓" : "✗"}
      </span>
      <span style={{ flex: 1 }}>{text}</span>
      {detail && <span className="muted">{detail}</span>}
    </li>
  );
}

function CrewForm({ n, feeder, disabled }: { n: number; feeder: number; disabled: boolean }) {
  const [crew, setCrew] = useState("");
  const [pin, setPin] = useState("");
  const ok = /^\d{1,9}$/.test(crew) && /^\d{4,8}$/.test(pin);
  return (
    <form onSubmit={(e) => {
      e.preventDefault();
      if (!ok) return;
      requestClose(feeder, Number(crew), pin);
      setPin("");
    }}>
      <h2 style={{ fontSize: 13, textTransform: "uppercase", letterSpacing: "0.12em", color: "var(--muted)" }}>Crew member {n}</h2>
      <div className="grid" style={{ gridTemplateColumns: "1fr 1fr", gap: 10 }}>
        <input className="field num" inputMode="numeric" placeholder="crew number" value={crew} onChange={(e) => setCrew(e.target.value.trim())} autoComplete="off" />
        <input className="field num" inputMode="numeric" type="password" placeholder="PIN" value={pin} onChange={(e) => setPin(e.target.value.trim())} autoComplete="off" />
      </div>
      <button className="btn" style={{ marginTop: 10, width: "100%" }} disabled={!ok || disabled}>Confirm close of F{feeder}</button>
    </form>
  );
}

export function Lockout() {
  const live = useLive();
  const [feeder] = useFeeder();
  const fs = live.state?.feeders.find((f) => f.feeder === feeder);
  const lock = fs?.lock;
  const relay = fs?.relay;
  const results = live.closeResults.filter((r) => r.feeder === feeder);
  const sinceS = lock && lock.since_ms ? (live.state!.wall_ms - lock.since_ms) / 1000 : null;
  const canAsk = !!lock && lock.state !== "closed";
  return (
    <>
      <ScreenTitle title="Lockout" sub={`F${feeder}: the lock lives in lockoutd and survives a crash, a reboot and a power cut`} right={lockBadge(fs)} />
      {!lock ? <div className="empty">lockoutd is not reachable. The feeder stays as it is; nothing here can change that.</div> : (
        <div className="grid split" style={{ gridTemplateColumns: "1fr 1fr" }}>
          <div className="grid" style={{ alignContent: "start" }}>
            <Panel title="Why it is locked">
              {lock.state === "closed" ? <div style={{ fontSize: 20 }}>Closed. Nothing to release.</div> : (
                <>
                  <div style={{ fontSize: 24, fontWeight: 800 }}>{lockStateText(lock.state)}</div>
                  <div style={{ fontSize: 18, marginTop: 6 }}>{lockCauseText(lock.cause)} <Phases mask={lock.phases} /></div>
                  <div className="muted" style={{ marginTop: 8 }}>
                    {sinceS != null && `for ${sinceS < 120 ? `${fmt(sinceS, 0)} s` : `${fmt(sinceS / 60, 0)} min`} · `}
                    evidence #{lock.evidence_id} · {lock.trips} trip{lock.trips === 1 ? "" : "s"}, {lock.closes} close{lock.closes === 1 ? "" : "s"} recorded
                  </div>
                  <div style={{ marginTop: 10 }}><Link to={`/ticket?f=${feeder}`}>crew ticket for the phone</Link></div>
                </>
              )}
            </Panel>
            <Panel title="A close happens only when all of these hold">
              <ul style={{ listStyle: "none", padding: 0, margin: 0, fontSize: 16 }}>
                <Rule ok={lock.state !== "closed"} text="the feeder is tripped or locked" />
                <Rule ok={lock.tokens >= 2} text="two different crew members confirmed within 60 s" detail={`${lock.tokens} of 2`} />
                <Rule ok={lock.state === "closed" ? null : lock.linecheck_pass} text="the line check passed in the last 10 s (the far end sees every phase)" />
                <Rule ok={!lock.blind} text="the feeder's relay is not blind" />
                <Rule ok={relay?.alive ?? false} text="the feeder's relay process is running" />
                <Rule ok={lock.breaker_healthy} text="the breaker IED is answering and healthy" />
              </ul>
            </Panel>
            <div className="grid g3">
              <Panel><Stat value={lock.tokens} label="crew confirmations" /></Panel>
              <Panel><Stat value={fmt(lock.blind_ms_total, 0)} unit="ms" label="blind time, total" /></Panel>
              <Panel><Stat value={lock.fire_season ? "on" : "off"} label="fire-season mode" /></Panel>
            </div>
          </div>
          <div className="grid" style={{ alignContent: "start" }}>
            <Panel title="Two-person release">
              <p className="muted" style={{ marginTop: 0 }}>Each crew member enters their own number and PIN. lockoutd then runs the line check and closes only if it passes.</p>
              {REPLAY ? (
                <p style={{ margin: 0 }}>In this recording two crew members ask to close F1 near its end; lockoutd&rsquo;s answers appear below as they came. Asking again needs the real relay: run <code>scripts/demo-host.sh --stay</code> and open its control room.</p>
              ) : (
                <div className="grid" style={{ gap: 18 }}>
                  <CrewForm n={1} feeder={feeder} disabled={!canAsk} />
                  <CrewForm n={2} feeder={feeder} disabled={!canAsk} />
                </div>
              )}
            </Panel>
            <Panel title="Answers from lockoutd">
              {results.length === 0 ? <div className="muted">No request from this screen yet.</div> : (
                <ul style={{ listStyle: "none", padding: 0, margin: 0 }}>
                  {results.map((r, i) => (
                    <li key={i} style={{ padding: "10px 0", borderBottom: "1px solid #2c2d27" }}>
                      <div style={{ display: "flex", gap: 8, alignItems: "center" }}>
                        <Badge kind={r.result === "accepted" ? "ok" : r.result === "tokens" || (r.result === "linecheck" && r.state === "close_pending_test") ? "info" : "alarm"}>{r.result.replace(/_/g, " ")}</Badge>
                        {r.crew != null && <span className="muted">crew {r.crew}</span>}
                        <span className="faint num" style={{ marginLeft: "auto" }}>{r.at ? new Date(r.at).toLocaleTimeString("en-GB") : ""}</span>
                      </div>
                      <div style={{ marginTop: 6, fontSize: 16 }}>{r.words}</div>
                    </li>
                  ))}
                </ul>
              )}
            </Panel>
          </div>
        </div>
      )}
    </>
  );
}
