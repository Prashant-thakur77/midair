import { useEffect, useState } from "react";
import { Link, useFeeder, useSite } from "../App";
import { Badge, Panel, Phases, ScreenTitle, Stat, fmt } from "../components/Common";
import { FeederMap, type SpanStyle } from "../components/FeederMap";
import { loadTopology, useLive } from "../live";
import type { FeederState, Topology } from "../types";
import { causeText, lockCauseText, lockStateText, tripLabel } from "../words";

export function lockBadge(fs: FeederState | undefined) {
  const l = fs?.lock;
  if (!l) return <Badge kind="mute">lockoutd not reachable</Badge>;
  if (l.blind) return <Badge kind="warn">relay blind</Badge>;
  if (l.state === "closed") return <Badge kind="ok">{lockStateText(l.state)}</Badge>;
  if (l.state === "close_pending_test") return <Badge kind="warn">{lockStateText(l.state)}</Badge>;
  return <Badge kind="alarm">{lockStateText(l.state)}</Badge>;
}

export function useTopology(model: string | undefined): Topology | null {
  const [t, setT] = useState<Topology | null>(null);
  useEffect(() => {
    if (model) loadTopology(model).then(setT).catch(() => setT(null));
  }, [model]);
  return t;
}

export function Network() {
  const live = useLive();
  const site = useSite();
  const [feeder] = useFeeder();
  const fs = live.state?.feeders.find((f) => f.feeder === feeder);
  const sf = site?.feeders.find((f) => f.feeder === feeder);
  const topo = useTopology(sf?.model);
  const label = tripLabel(live.state?.labels?.feeders.find((f) => f.feeder === feeder));
  const relay = fs?.relay;
  const lock = fs?.lock;
  const energised = lock?.breaker_closed ?? null;
  const fresh = fs?.farend?.filter((n) => n.fresh).length ?? 0;
  const nodes = fs?.farend?.length ?? 0;
  const notClosed = lock && lock.state !== "closed";
  const spanStyle = (): SpanStyle => energised
    ? { color: "var(--accent)", width: 4 }
    : { color: "#4a4b42", width: 4, dash: energised === false ? "2 6" : undefined };
  const markers = notClosed && label
    ? (label.likely_spans ?? []).map((s, i) => ({ span: s.span, text: `${i + 1}. span ${s.span}, phase ${s.phase} (advice)`,
      color: i === 0 ? "var(--warn)" : "#c49a52" }))
    : [];
  return (
    <>
      <ScreenTitle title={`F${feeder} ${sf?.name ?? ""}`} sub={sf ? `${sf.physical ? "physical rig" : "simulated"} feeder, ${sf.model.toUpperCase()} model` : undefined}
        right={lockBadge(fs)} />
      {notClosed && lock && (
        <div className="big-alarm" style={{ marginBottom: 16 }}>
          <span>⚠</span>
          <span>{lockStateText(lock.state)}: {lockCauseText(lock.cause)} <Phases mask={lock.phases} /></span>
          <span style={{ marginLeft: "auto" }}>
            <Link to={`/lockout?f=${feeder}`} className="badge alarm">open lockout panel</Link>
          </span>
        </div>
      )}
      <div className="grid g4" style={{ marginBottom: 16 }}>
        <Panel><Stat value={relay ? (relay.alive ? relay.state : "not running") : "no relay"} label="relay process" color={relay?.alive ? undefined : "var(--alarm)"} /></Panel>
        <Panel><Stat value={energised == null ? "?" : energised ? "closed" : "open"} label="breaker (from the breaker IED)" color={energised ? "var(--alarm)" : "var(--ok)"} /></Panel>
        <Panel><Stat value={`${fresh}/${nodes}`} label="far-end nodes fresh (under 20 ms old)" color={nodes && fresh < nodes ? "var(--warn)" : undefined} /></Panel>
        <Panel><Stat value={relay ? fmt(Math.max(...relay.i_rms), 0) : "-"} unit="A" label="highest phase current" /></Panel>
      </div>
      <div className="grid split" style={{ gridTemplateColumns: "2.2fr 1fr" }}>
        <Panel title="Single-line diagram" right={<span className="muted" style={{ fontSize: 13 }}>{topo ? `${topo.edges.filter((e) => e.span).length} spans, relay at ${topo.relay_bus}` : ""}</span>}>
          {topo ? <FeederMap topo={topo} spanStyle={spanStyle} breakerClosed={energised} farend={fs?.farend} markers={markers} />
            : <div className="empty">No drawing for this feeder.</div>}
          <div className="legend">
            <span><i style={{ background: "var(--accent)" }} />energised span</span>
            <span><i style={{ background: "#4a4b42" }} />de-energised</span>
            <span><i style={{ background: "var(--ok)", height: 10, width: 10, borderRadius: 5 }} />far-end node fresh</span>
            <span><i style={{ background: "var(--alarm)", height: 10, width: 10, borderRadius: 5 }} />stale</span>
            <span><i style={{ background: "var(--warn)" }} />likely span (labeller, advice only)</span>
          </div>
        </Panel>
        <div className="grid" style={{ alignContent: "start" }}>
          <Panel title="Phase currents and voltages">
            <table className="t">
              <thead><tr><th>phase</th><th>current</th><th>voltage</th></tr></thead>
              <tbody>
                {[0, 1, 2].map((p) => (
                  <tr key={p}>
                    <td><Phases mask={1 << p} /></td>
                    <td className="num">{relay ? `${fmt(relay.i_rms[p], 1)} A` : "-"}</td>
                    <td className="num">{relay ? `${fmt(relay.v_rms[p] / 1000, 2)} kV` : "-"}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </Panel>
          <Panel title="Last trip">
            {fs?.last_trip ? (
              <div>
                <div style={{ fontSize: 18, fontWeight: 700 }}>{causeText(fs.last_trip.cause)} <Phases mask={fs.last_trip.phases} /></div>
                <div className="muted" style={{ marginTop: 6 }}>decided {fmt(fs.last_trip.decision_ms, 1)} ms after the event{fs.last_trip_wall_ms ? `, at ${new Date(fs.last_trip_wall_ms).toLocaleTimeString("en-GB")}` : ""}</div>
                <div style={{ marginTop: 10 }}><Link to={`/fall?f=${feeder}`}>fall clock</Link> · <Link to={`/events?f=${feeder}`}>events and records</Link></div>
              </div>
            ) : relay && relay.n_events > 0 ? (
              <div>
                <div style={{ fontSize: 18, fontWeight: 700 }}>{causeText(relay.trip.trip ? relay.trip.cause : relay.last_event.cause)}</div>
                <div className="muted" style={{ marginTop: 6 }}>{relay.n_events} event{relay.n_events > 1 ? "s" : ""} since the relay started; {relay.trip.trip ? `tripped in ${fmt(relay.trip.decision_ms, 1)} ms` : "no trip"}.</div>
                <div style={{ marginTop: 10 }}><Link to={`/events?f=${feeder}`}>events and records</Link> · <Link to={`/fall?f=${feeder}`}>fall clock</Link></div>
              </div>
            ) : <div className="muted">No trip since crewd started.</div>}
          </Panel>
          <Panel title="Every feeder">
            <table className="t">
              <tbody>
                {live.state?.feeders.map((f) => (
                  <tr key={f.feeder}>
                    <td><Link to={`/network?f=${f.feeder}`}>F{f.feeder}</Link></td>
                    <td className="muted">{site?.feeders.find((s) => s.feeder === f.feeder)?.name ?? ""}</td>
                    <td style={{ textAlign: "right" }}>{lockBadge(f)}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </Panel>
        </div>
      </div>
    </>
  );
}
