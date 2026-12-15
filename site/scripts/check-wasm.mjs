// Run the detector built to WebAssembly (site/wasm/build.sh) on every record the site exports, in every
// relay mode, and check that it reaches the host build's decision on the same sample.
// Usage: node site/scripts/check-wasm.mjs   (writes evidence/wasm/parity.json; exits 1 on any mismatch)
import fs from 'node:fs'; import zlib from 'node:zlib'; import path from 'node:path';
const ROOT = path.resolve(path.dirname(new URL(import.meta.url).pathname), '../..');
const dir = path.join(ROOT, 'site/public/relay');
const runs = [];
const man = JSON.parse(fs.readFileSync(path.join(dir, 'records.json'), 'utf8'));
const inst = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(dir, 'mdetect.wasm'))), {});
const X = inst.exports; X._initialize?.();
const cstr = (p) => { const m = new Uint8Array(X.memory.buffer); let e = p; while (m[e]) e++; return new TextDecoder().decode(m.subarray(p, e)); };
let bad = 0;
for (const r of man.records) {
  const b = zlib.gunzipSync(fs.readFileSync(path.join(dir, r.file)));
  const dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
  const n = dv.getUint32(0, true), nv = dv.getUint32(4, true);
  const rows = new Int32Array(X.memory.buffer, X.rows_ptr(), n * 8);
  const map = [0, 1, 2, 4, 5, 6];
  for (let c = 0; c < 6; c++) { let v = 0, d = 0; const o = 8 + c * n * 4; for (let i = 0; i < n; i++) { d += dv.getInt32(o + i * 4, true); v += d; rows[i * 8 + map[c]] = v; } }
  for (let i = 0; i < n; i++) { rows[i * 8 + 3] = 0; rows[i * 8 + 7] = 0; }
  let o = 8 + 6 * n * 4;
  for (let i = 0; i < nv; i++, o += 28) X.put_msg(i, dv.getFloat64(o, true), dv.getUint32(o + 8, true), dv.getUint32(o + 12, true), dv.getInt32(o + 16, true), dv.getInt32(o + 20, true), dv.getInt32(o + 24, true));
  r.farend_phases.forEach((ph, i) => X.set_node(i, ph, r.farend_vthr[i]));
  // the page's far-end link cases: as recorded, every message 50 ms late, nothing after the break
  const msgs = []; for (let i = 0, o = 8 + 6 * n * 4; i < nv; i++, o += 28) msgs.push([dv.getFloat64(o, true), dv.getUint32(o + 8, true), dv.getUint32(o + 12, true), dv.getInt32(o + 16, true), dv.getInt32(o + 20, true), dv.getInt32(o + 24, true)]);
  const LINK = { working: (m) => m, late50: (m) => m.map(([t, ...x]) => [t + 0.05, ...x]), lost: (m) => m.filter(([t]) => t < r.t_evt_s) };
  for (const [m, spec] of Object.entries(r.modes)) {
    X.defaults();
    const nb = new Uint8Array(X.memory.buffer, X.name_ptr(), 64);
    for (const [k, v] of Object.entries(spec.settings)) { nb.fill(0); nb.set(new TextEncoder().encode(k)); if (X.set_setting(v) !== 0) { console.log('bad setting', k); bad++; } }
    for (const [link, h] of Object.entries(spec.runs)) {
      const mm = LINK[link](msgs); mm.forEach((v, i) => X.put_msg(i, ...v));
      const t0 = performance.now(); const rc = X.run(n, mm.length, r.farend_phases.length); const ms = performance.now() - t0;
      const trip = !!X.r_trip(0);
      const ok = rc === 0 && trip === h.trip && (!trip || (cstr(X.cause_name(X.r_cause(0))) === h.cause && X.r_decision(0) === h.sample_decision && X.r_event(0) === h.sample_event)) && X.r_samples() === h.samples;
      if (!ok) bad++;
      runs.push({ record: r.id, mode: m, link, match: ok, trip, cause: trip ? cstr(X.cause_name(X.r_cause(0))) : null, sample_decision: trip ? X.r_decision(0) : null, host: h, samples: X.r_samples() });
      console.log(ok ? 'ok  ' : 'FAIL', r.id, m, link, trip ? `${cstr(X.cause_name(X.r_cause(0)))} @${X.r_decision(0)}` : 'no trip', 'host', h.trip ? `${h.cause} @${h.sample_decision}` : 'no trip', `${X.r_samples()} samples ${ms.toFixed(1)} ms`);
    }
  }
}
const wasm = fs.readFileSync(path.join(dir, 'mdetect.wasm'));
const sha = (await import('node:crypto')).createHash('sha256').update(wasm).digest('hex');
fs.mkdirSync(path.join(ROOT, 'evidence/wasm'), { recursive: true });
fs.writeFileSync(path.join(ROOT, 'evidence/wasm/parity.json'), JSON.stringify({ wasm_sha256: sha, wasm_bytes: wasm.length, split: man.split, runs: runs.length, matched: runs.filter((r) => r.match).length, results: runs }, null, 1) + '\n');
console.log(`${runs.filter((r) => r.match).length} of ${runs.length} runs match the host build`);
process.exit(bad ? 1 : 0);
