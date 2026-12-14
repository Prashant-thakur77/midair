import { useFeeder, useSite } from "../App";
import { Phase, fmt } from "../components/Common";
import { FeederMap } from "../components/FeederMap";
import { useLive } from "../live";
import { LABEL_TEXT, lockCauseText, lockStateText, phaseList, tripLabel } from "../words";
import { useTopology } from "./Network";

/** The crew ticket: one page for the phone, printable. */
export function Ticket() {
  const live = useLive();
  const site = useSite();
  const [feeder] = useFeeder();
  const fs = live.state?.feeders.find((f) => f.feeder === feeder);
  const sf = site?.feeders.find((f) => f.feeder === feeder);
  const topo = useTopology(sf?.model);
  const lock = fs?.lock;
  const fl = live.state?.labels?.feeders.find((f) => f.feeder === feeder);
  const label = tripLabel(fl);
  const spans = label?.likely_spans ?? [];
  const blocked = !lock || lock.state !== "closed";
  const since = lock?.since_ms ? new Date(lock.since_ms) : null;
  return (
    <div className="ticket">
      <div style={{ display: "flex", justifyContent: "space-between", alignItems: "baseline" }}>
        <h1>Crew ticket · F{feeder}</h1>
        <span style={{ fontSize: 13, color: "#666" }}>{site?.substation}</span>
      </div>
      <div style={{ color: "#444" }}>{sf?.name}</div>
      {blocked ? <div className="stop">DO NOT RE-ENERGISE</div> : <div className="go">Feeder closed after a passed line check</div>}
      <dl>
        <dt>State</dt><dd>{lock ? lockStateText(lock.state) : "lockoutd not reachable: treat as locked"}</dd>
        {lock && lock.state !== "closed" && <><dt>Reason</dt><dd>{lockCauseText(lock.cause)}</dd></>}
        {lock && lock.phases > 0 && <><dt>Phase</dt><dd style={{ display: "flex", gap: 6 }}>{phaseList(lock.phases).map((p) => <Phase key={p} p={p} />)}</dd></>}
        {since && <><dt>Since</dt><dd>{since.toLocaleString("en-GB")}</dd></>}
        {lock && <><dt>Evidence</dt><dd>record #{lock.evidence_id}</dd></>}
        <dt>Line check</dt><dd>{lock?.linecheck_pass ? "passed" : lock?.state === "close_pending_test" ? "running" : "not passed"}</dd>
        <dt>Crew confirmed</dt><dd>{lock?.tokens ?? 0} of 2</dd>
      </dl>
      <h2 style={{ fontSize: 16, margin: "16px 0 6px" }}>Where to look</h2>
      {spans.length ? (
        <>
          <ol style={{ margin: "0 0 8px", paddingLeft: 22 }}>
            {spans.map((s) => (
              <li key={`${s.span}${s.phase}`} style={{ marginBottom: 4 }}>
                span <b>{s.span}</b>, phase <b>{s.phase}</b> <span style={{ color: "#666", fontSize: 14 }}>(would remove {fmt(s.lost_frac * 100, 0)}% of the phase's load)</span>
              </li>
            ))}
          </ol>
          <div className="advice">
            Advice from the on-device labeller ({LABEL_TEXT[label!.label ?? ""] ?? label!.label}, {fmt((label!.probabilities?.[label!.label ?? ""] ?? 0) * 100, 0)}%): it matches the current the break removed
            against the feeder's load map. It does not decide anything; patrol the line.
          </div>
        </>
      ) : <div style={{ color: "#555" }}>No span suggestion for this event. Patrol from the substation outward.</div>}
      {topo && spans.length > 0 && (
        <div style={{ background: "#0a0e13", borderRadius: 10, marginTop: 12, padding: 6 }}>
          <FeederMap topo={topo} height={260} spanStyle={() => ({ color: "#33404f", width: 3 })} breakerClosed={lock?.breaker_closed ?? null}
            markers={spans.map((s, i) => ({ span: s.span, text: `${i + 1}. ${s.span}`, color: i === 0 ? "#ffb020" : "#c99a3a" }))} />
        </div>
      )}
      <div className="photo">Photo of the site (attach on the phone)</div>
      <p style={{ fontSize: 14, color: "#444" }}>
        Close only from the control room, with two crew numbers and PINs. The feeder closes only after the line check sees every phase at the far end.
      </p>
      <button className="btn no-print" style={{ width: "100%" }} onClick={() => window.print()}>Print</button>
    </div>
  );
}
