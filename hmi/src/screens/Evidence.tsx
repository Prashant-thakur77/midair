import { useEffect, useState } from "react";
import { Panel, ScreenTitle, fmt } from "../components/Common";
import { useLive, at } from "../live";
import EVIDENCE from "../evidence-files.json";

// Evidence files the repo's scripts write (evidence/...). On a unit, crewd
// serves whichever of them were installed with --evidence.
const FILES: { path: string; what: string }[] = EVIDENCE.files;

function useAvailable(): Record<string, boolean> {
  const [ok, setOk] = useState<Record<string, boolean>>({});
  useEffect(() => {
    FILES.forEach((f) =>
      fetch(at(`/evidence/${f.path}`), { method: "HEAD" }).then((r) => setOk((o) => ({ ...o, [f.path]: r.ok }))).catch(() => setOk((o) => ({ ...o, [f.path]: false }))));
  }, []);
  return ok;
}

export function Evidence() {
  const live = useLive();
  const avail = useAvailable();
  const fs = live.state?.feeders ?? [];
  return (
    <>
      <ScreenTitle title="Evidence" sub="live counters from every process, and the files every number comes from" />
      <Panel title="Live counters">
        <table className="t">
          <thead>
            <tr><th>feeder</th><th>relay</th><th>samples</th><th>lost samples</th><th>deadline misses</th><th>slowest sample</th><th>blind time</th><th>trips</th><th>closes</th><th>far-end nodes fresh</th></tr>
          </thead>
          <tbody>
            {fs.map((f) => (
              <tr key={f.feeder}>
                <td>F{f.feeder}</td>
                <td>{f.relay ? (f.relay.alive ? f.relay.state : <span style={{ color: "var(--alarm)" }}>not running</span>) : "-"}</td>
                <td className="num">{f.relay ? fmt(f.relay.samples) : "-"}</td>
                <td className="num" style={{ color: f.relay?.lost_samples ? "var(--warn)" : undefined }}>{f.relay ? fmt(f.relay.lost_samples) : "-"}</td>
                <td className="num" style={{ color: f.relay?.deadline_misses ? "var(--alarm)" : undefined }}>{f.relay ? fmt(f.relay.deadline_misses) : "-"}</td>
                <td className="num">{f.relay ? `${fmt(f.relay.max_latency_us, 0)} µs` : "-"}</td>
                <td className="num">{f.lock ? `${fmt(f.lock.blind_ms_total)} ms` : "-"}</td>
                <td className="num">{f.lock?.trips ?? "-"}</td>
                <td className="num">{f.lock?.closes ?? "-"}</td>
                <td className="num">{f.farend ? `${f.farend.filter((n) => n.fresh).length}/${f.farend.length}` : "-"}</td>
              </tr>
            ))}
          </tbody>
        </table>
        <div className="muted" style={{ fontSize: 13, marginTop: 8 }}>
          A deadline miss is a sample processed more than 1 ms after it arrived. Blind time is time with a feeder's relay process gone. edged refreshed {live.state && live.state.edged_age_ms >= 0 ? `${fmt(live.state.edged_age_ms, 0)} ms ago` : "never"}.
        </div>
      </Panel>
      <div style={{ height: 16 }} />
      <Panel title="Evidence files">
        <table className="t">
          <tbody>
            {FILES.map((f) => (
              <tr key={f.path}>
                <td>{avail[f.path] ? <a href={at(`/evidence/${f.path}`)} target="_blank" rel="noreferrer">{f.path}</a> : <span className="faint">{f.path}</span>}</td>
                <td className="muted">{f.what}</td>
                <td className="muted" style={{ textAlign: "right" }}>{avail[f.path] === false ? "not on this unit" : ""}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </Panel>
    </>
  );
}
