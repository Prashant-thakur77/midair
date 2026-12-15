import { useEffect, useState } from "react";
import { useFeeder } from "../App";
import { Badge, Panel, Phases, ScreenTitle, fmt } from "../components/Common";
import { useLive, at } from "../live";
import type { EventEntry, EventRecord } from "../types";
import { causeText, decisionSentence, isBreak, recordTime } from "../words";

export function Events() {
  const live = useLive();
  const [feeder] = useFeeder();
  const [all, setAll] = useState(false);
  const list = (live.events?.events ?? []).filter((e) => all || e.feeder === feeder);
  const [sel, setSel] = useState<EventEntry | null>(null);
  const [rec, setRec] = useState<EventRecord | null>(null);
  const [err, setErr] = useState<string | null>(null);
  const current = sel && list.find((e) => e.dir === sel.dir) ? sel : list[0] ?? null;
  // the recorder gives sample numbers; the decision time follows from them and the sampling rate
  const dec = rec ? { ...rec.decision, decision_ms: rec.decision.decision_ms ??
    ((rec.decision.sample_decision - rec.decision.sample_event) * 1000) / rec.fs } : null;
  useEffect(() => {
    setRec(null);
    setErr(null);
    if (!current) return;
    fetch(at(`/events/${current.dir}/event.json`))
      .then((r) => (r.ok ? r.json() : Promise.reject(new Error(`${r.status}`))))
      .then(setRec)
      .catch((e) => setErr(String(e)));
  }, [current?.dir]);
  return (
    <>
      <ScreenTitle title="Events" sub={all ? "every feeder" : `F${feeder}`}
        right={<label className="muted" style={{ cursor: "pointer" }}><input type="checkbox" checked={all} onChange={(e) => setAll(e.target.checked)} /> all feeders</label>} />
      <div className="grid split" style={{ gridTemplateColumns: "1fr 1.3fr" }}>
        <Panel title={`Records (${list.length})`}>
          {list.length === 0 ? <div className="empty">No record yet. The recorder writes one for every trip and every event verdict.</div> : (
            <table className="t">
              <thead><tr><th>time</th><th>feeder</th><th>verdict</th></tr></thead>
              <tbody>
                {list.map((e) => (
                  <tr key={e.dir} className={`click ${current?.dir === e.dir ? "sel" : ""}`} onClick={() => setSel(e)}>
                    <td className="num" title={`${e.time} UTC`}>{recordTime(e.time)}</td>
                    <td>F{e.feeder}</td>
                    <td>{e.cause === "event" ? <Badge kind="mute">event, no trip</Badge>
                      : <Badge kind={isBreak(e.cause) ? "alarm" : "warn"}>{causeText(e.cause)}</Badge>}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          )}
        </Panel>
        <Panel title="Decision">
          {!current ? <div className="muted">Select a record.</div> : err ? <div className="empty">Could not read the record: {err}</div> : !rec ? <div className="muted">Loading…</div> : (
            <div>
              <div style={{ display: "flex", gap: 12, alignItems: "center", marginBottom: 12 }}>
                <span style={{ fontSize: 22, fontWeight: 800 }}>{rec.decision.trip ? causeText(rec.decision.cause) : "No trip"}</span>
                <Phases mask={rec.decision.phases} />
              </div>
              <p style={{ fontSize: 19, lineHeight: 1.5, margin: "0 0 16px" }}>{decisionSentence(dec!, rec.measures)}</p>
              <div style={{ display: "flex", flexWrap: "wrap", gap: 6, marginBottom: 16 }}>
                {rec.decision.path.map((p) => <Badge key={p} kind="info">{p}</Badge>)}
              </div>
              <table className="t">
                <tbody>
                  <tr><td className="muted">decision after the event</td><td className="num">{fmt(dec!.decision_ms, 2)} ms ({rec.decision.sample_decision - rec.decision.sample_event} samples at {rec.fs} Hz)</td></tr>
                  <tr><td className="muted">margin</td><td className="num">{fmt(rec.decision.margin, 3)}</td></tr>
                  {rec.measures && <tr><td className="muted">current change A, B, C</td><td className="num">{rec.measures.i_change.map((v) => `${v >= 0 ? "+" : ""}${fmt(v * 100, 0)}%`).join("  ")}</td></tr>}
                  {rec.measures && <tr><td className="muted">voltage A, B, C</td><td className="num">{rec.measures.v_pu.map((v) => `${fmt(v, 3)} pu`).join("  ")}</td></tr>}
                  <tr><td className="muted">record</td><td className="num">{fmt(rec.pre_samples / rec.fs, 1)} s before, {fmt(rec.post_samples / rec.fs, 1)} s after; {rec.digital.length} digital channels</td></tr>
                  <tr><td className="muted">settings</td><td className="num">CRC {rec.settings_crc}</td></tr>
                  {rec.lost_in_record > 0 && <tr><td className="muted">samples not captured</td><td className="num">{rec.lost_in_record} (before the recorder attached or on a gap)</td></tr>}
                </tbody>
              </table>
              <div style={{ display: "flex", gap: 10, marginTop: 16 }} className="no-print">
                <a className="btn" style={{ padding: "10px 16px", borderRadius: 2, background: "var(--accent)", color: "#151612", fontWeight: 800 }} href={at(`/events/${current.dir}/record.cfg`)} download>COMTRADE .cfg</a>
                <a className="ghost" style={{ padding: "9px 14px" }} href={at(`/events/${current.dir}/record.dat`)} download>COMTRADE .dat</a>
                <a className="ghost" style={{ padding: "9px 14px" }} href={at(`/events/${current.dir}/event.json`)} target="_blank" rel="noreferrer">event.json</a>
              </div>
            </div>
          )}
        </Panel>
      </div>
    </>
  );
}
