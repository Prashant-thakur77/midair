// Tools for engineers as mountable pieces: fall-time margin, far-end node planner, event records and the
// relay's own code in the browser. The Tools page and the workspace app mount the same pieces.
import { gsap, reduced } from './shell';
import site from '../data/site.json';
import claims from '../data/claims.json';
import records from '../data/records.json';


const NS = 'http://www.w3.org/2000/svg';
function el<K extends keyof SVGElementTagNameMap>(tag: K, a: Record<string, string | number>, p: Element, text?: string) {
  const e = document.createElementNS(NS, tag);
  for (const k in a) e.setAttribute(k, String(a[k]));
  if (text !== undefined) e.textContent = text;
  p.appendChild(e);
  return e;
}
const G = 9.81, FT = 0.3048;
const C = claims as Record<string, string>;

// ---------------------------------------------------------------- 07.1 fall-time margin
export function mountMargin() {
  if (!document.querySelector('[data-margin]')) return;
  const root = document.querySelector<HTMLElement>('[data-margin]')!;
  const run = site.demo.slots.find((s) => s.kind === 'break')!;
  const runH = (G * (run.t_land_s! - run.t_break_s!) ** 2) / 2; // the run's own height, unrounded
  const P50 = parseFloat(C['heldout.ieee34.full.p50_ms']);
  const st = { h: runH, relay: P50, link: 4, cyc: 3, hz: 50, unit: 'm' as 'm' | 'ft' };
  const q = new URLSearchParams(location.search);
  const num = (k: string, d: number) => (q.has(k) && Number.isFinite(Number(q.get(k))) ? Number(q.get(k)) : d);
  st.h = num('h', st.h); st.relay = num('r', st.relay); st.link = num('l', st.link); st.cyc = num('c', st.cyc); st.hz = q.get('f') === '60' ? 60 : 50;
  if (q.get('u') === 'ft') st.unit = 'ft';

  const outN = root.querySelector<HTMLElement>('[data-out-n]')!;
  const outS = root.querySelector<HTMLElement>('[data-out-s]')!;
  const bar = root.querySelector<HTMLElement>('[data-bar]')!;
  const dl = root.querySelector<HTMLElement>('[data-out-dl]')!;
  const sweep = root.querySelector<SVGSVGElement>('[data-sweep]')!;
  const unitSel = root.querySelector<HTMLSelectElement>('[data-unit]')!;
  const hzSel = root.querySelector<HTMLSelectElement>('[data-hz]')!;
  const fields = root.querySelectorAll<HTMLInputElement>('input[data-k]');

  const shown = (k: string) => (k === 'h' && st.unit === 'ft' ? st.h / FT : (st as unknown as Record<string, number>)[k]);
  const fmtH = (m: number) => (st.unit === 'ft' ? `${(m / FT).toFixed(1)} ft` : `${m.toFixed(2)} m`);
  const total = () => st.relay + st.link + (st.cyc * 1000) / st.hz;
  const fall = (h: number) => Math.sqrt((2 * h) / G) * 1000;

  function sync() {
    fields.forEach((f) => {
      const k = f.dataset.k!;
      if (document.activeElement === f) return;
      const v = shown(k);
      f.value = String(k === 'h' ? Math.round(v * 100) / 100 : v);
      if (k === 'h' && f.type === 'range') { f.min = st.unit === 'ft' ? '6' : '2'; f.max = st.unit === 'ft' ? '65' : '20'; f.step = st.unit === 'ft' ? '0.5' : '0.1'; }
    });
    unitSel.value = st.unit; hzSel.value = String(st.hz);
    const tf = fall(st.h), tt = total(), m = tf - tt;
    const brk = (st.cyc * 1000) / st.hz;
    outN.textContent = m >= 0 ? `${Math.round(m)} ms to spare` : `${Math.round(-m)} ms too late`;
    outN.className = `calc-n ${m >= 0 ? 'ours' : 'hot'}`;
    outS.textContent = m >= 0
      ? `From ${fmtH(st.h)} the wire lands at ${Math.round(tf)} ms; the breaker is open at ${Math.round(tt)} ms. Dead before it lands.`
      : `From ${fmtH(st.h)} the wire lands at ${Math.round(tf)} ms, before the breaker opens at ${Math.round(tt)} ms. It lands live.`;
    const span = Math.max(tf, tt);
    const seg = (cls: string, w: number, label: string) => { const pc = (100 * Math.max(0, w)) / span; return `<span class="${cls}" style="width:${pc}%" title="${label}">${pc > 9 ? `<b>${label}</b>` : ''}</span>`; };
    bar.innerHTML = seg('r', st.relay, 'relay') + seg('l', st.link, 'network') + seg('b', brk, 'breaker') + (m > 0 ? seg('s', m, 'spare') : '') +
      `<i class="land" style="left:${(100 * tf) / span}%"><b>lands ${Math.round(tf)} ms</b></i>`;
    const hMin = (G * (tt / 1000) ** 2) / 2;
    dl.innerHTML = [
      ['Fall time √(2h/g)', `${Math.round(tf)} ms`],
      ['Relay decision', `${st.relay.toFixed(1)} ms`],
      ['Trip message', `${st.link.toFixed(1)} ms`],
      ['Breaker opening', `${brk.toFixed(1)} ms (${st.cyc} cycles at ${st.hz} Hz)`],
      ['Breaker open at', `${Math.round(tt)} ms`],
      ['Lowest height it beats', hMin > 20 ? `${fmtH(hMin)}, past the sweep` : fmtH(hMin)],
    ].map(([a, b]) => `<div><dt>${a}</dt><dd>${b}</dd></div>`).join('');
    drawSweep(tt);
  }

  function drawSweep(tt: number) {
    const W = Math.max(280, Math.round(sweep.clientWidth || 480)), H = 170, L = 44, R = 12, T = 14, B = 30;
    sweep.setAttribute('viewBox', `0 0 ${W} ${H}`);
    sweep.innerHTML = '';
    const h0 = 2, h1 = 20, ys = [h0, h1].map((h) => fall(h) - tt);
    const lo = Math.min(-200, ys[0]), hi = Math.max(400, ys[1]);
    const X = (h: number) => L + ((h - h0) / (h1 - h0)) * (W - L - R);
    const Y = (v: number) => T + (1 - (v - lo) / (hi - lo)) * (H - T - B);
    el('line', { x1: L, x2: W - R, y1: Y(0), y2: Y(0), class: 'zero' }, sweep);
    el('text', { x: L - 6, y: Y(0) + 4, 'text-anchor': 'end' }, sweep, '0');
    el('text', { x: L - 6, y: T + 10, 'text-anchor': 'end' }, sweep, `+${Math.round(hi)}`);
    el('text', { x: L - 6, y: H - B, 'text-anchor': 'end' }, sweep, `${Math.round(lo)}`);
    let d = '';
    for (let h = h0; h <= h1 + 1e-9; h += 0.25) d += `${d ? 'L' : 'M'}${X(h).toFixed(1)},${Y(fall(h) - tt).toFixed(1)}`;
    // above the zero line the margin is MIDAIR's result (blue); below it the wire lands live (enamel)
    const defs = el('defs', {}, sweep);
    const cpA = el('clipPath', { id: 'sw-above' }, defs); el('rect', { x: 0, y: 0, width: W, height: Y(0) }, cpA);
    const cpB = el('clipPath', { id: 'sw-below' }, defs); el('rect', { x: 0, y: Y(0), width: W, height: H }, cpB);
    el('path', { d, class: 'curve', 'clip-path': 'url(#sw-above)' }, sweep);
    el('path', { d, class: 'curve late', 'clip-path': 'url(#sw-below)' }, sweep);
    for (const h of [5, 10, 15, 20]) {
      el('line', { x1: X(h), x2: X(h), y1: H - B, y2: H - B + 5, class: 'tick' }, sweep);
      el('text', { x: X(h), y: H - 8, 'text-anchor': h === h1 ? 'end' : 'middle' }, sweep, st.unit === 'ft' ? `${Math.round(h / FT)} ft` : `${h} m`);
    }
    const hc = Math.min(h1, Math.max(h0, st.h));
    el('circle', { cx: X(hc), cy: Y(fall(hc) - tt), r: 5, class: fall(hc) - tt >= 0 ? 'dot' : 'dot late' }, sweep);
    el('text', { x: L + 4, y: Y(0) - 6, class: 'q' }, sweep, W < 420 ? 'margin, ms · above: dead in the air' : 'margin, ms · above the line: dead before it lands');
  }

  const set = (k: string, v: number) => {
    if (!Number.isFinite(v)) return;
    if (k === 'h') st.h = st.unit === 'ft' ? v * FT : v;
    else (st as unknown as Record<string, number>)[k] = v;
    sync();
  };
  fields.forEach((f) => f.addEventListener('input', () => set(f.dataset.k!, Number(f.value))));
  fields.forEach((f) => f.addEventListener('change', () => sync()));
  unitSel.addEventListener('change', () => { st.unit = unitSel.value as 'm' | 'ft'; sync(); });
  hzSel.addEventListener('change', () => { st.hz = Number(hzSel.value); sync(); });
  root.querySelectorAll<HTMLButtonElement>('[data-preset]').forEach((b) => b.addEventListener('click', () => {
    st.relay = b.dataset.preset === 'midair' ? P50 : 300;
    sync();
  }));
  const copyBtn = root.querySelector<HTMLButtonElement>('[data-copy-link]')!;
  copyBtn.addEventListener('click', async () => {
    const u = new URL(location.href);
    u.search = new URLSearchParams({ h: st.h.toFixed(2), r: String(st.relay), l: String(st.link), c: String(st.cyc), f: String(st.hz), u: st.unit }).toString();
    u.hash = 'margin';
    history.replaceState(null, '', u);
    try { await navigator.clipboard.writeText(u.href); copyBtn.textContent = 'Link copied'; } catch { copyBtn.textContent = 'Link is in the address bar'; }
    setTimeout(() => (copyBtn.textContent = 'Copy a link to these numbers'), 1600);
  });
  let rt = 0;
  window.addEventListener('resize', () => { clearTimeout(rt); rt = window.setTimeout(() => drawSweep(total()), 150); });
  sync();
}

// ---------------------------------------------------------------- 07.2 far-end node planner
export function mountPlanner() {
  if (!document.querySelector('[data-plan]')) return;
  type Line = [number, number, number, number, string];
  const root = document.querySelector<HTMLElement>('[data-plan]')!;
  const svg = root.querySelector<SVGSVGElement>('[data-plan-svg]')!;
  const pct = root.querySelector<HTMLElement>('[data-plan-pct]')!;
  const pdl = root.querySelector<HTMLElement>('[data-plan-dl]')!;
  const agree = root.querySelector<HTMLElement>('[data-plan-agree]')!;
  const MAXN = site.limits.farend_nodes_per_feeder;
  let feeder: 'ieee34' | 'ieee123' = 'ieee34';
  let chosen = new Set<string>();
  let lines: Line[] = [], par = new Map<string, [string, number] | null>(), len: number[] = [];
  let station = '';
  let tested: string[] = [];
  const key = (x: number, y: number) => `${Math.round(x * 10) / 10},${Math.round(y * 10) / 10}`;
  const xy = (k: string) => k.split(',').map(Number) as [number, number];

  function load() {
    const m = site.coverage[feeder] as unknown as { lines: Line[]; nodes: [number, number][]; station: [number, number] };
    lines = m.lines;
    len = lines.map((l) => Math.hypot(l[2] - l[0], l[3] - l[1]));
    const adj = new Map<string, [string, number][]>();
    lines.forEach((l, i) => {
      const a = key(l[0], l[1]), b = key(l[2], l[3]);
      if (!adj.has(a)) adj.set(a, []); if (!adj.has(b)) adj.set(b, []);
      adj.get(a)!.push([b, i]); adj.get(b)!.push([a, i]);
    });
    const near = (x: number, y: number) => [...adj.keys()].reduce((best, k) => { const [a, b] = xy(k); const d = (a - x) ** 2 + (b - y) ** 2; return d < best[1] ? [k, d] as [string, number] : best; }, ['', Infinity] as [string, number])[0];
    station = adj.has(key(...m.station)) ? key(...m.station) : near(...m.station);
    par = new Map([[station, null]]);
    const queue = [station];
    while (queue.length) { const u = queue.shift()!; for (const [v, i] of adj.get(u) || []) if (!par.has(v)) { par.set(v, [u, i]); queue.push(v); } }
    tested = m.nodes.map(([x, y]) => (par.has(key(x, y)) ? key(x, y) : near(x, y)));
    chosen = new Set(tested);
    // how this rule compares with the measured map, for the placement that was tested
    const cov = coveredBy(new Set(tested));
    let n = 0, ok = 0;
    lines.forEach((l, i) => { if (l[4] === 'air' || l[4] === 'blind') { n++; if ((l[4] === 'air') === cov.has(i)) ok++; } });
    agree.textContent = `For the placement that was tested, this rule matches the measured map on ${ok} of ${n} spans that had simulated breaks.`;
    draw();
  }
  function coveredBy(nodes: Set<string>) {
    const cov = new Set<number>();
    nodes.forEach((k) => { let p = par.get(k); while (p) { cov.add(p[1]); p = par.get(p[0]); } });
    return cov;
  }
  function draw() {
    const xs = lines.flatMap((l) => [l[0], l[2]]), ys = lines.flatMap((l) => [l[1], l[3]]);
    const x0 = Math.min(...xs) - 24, x1 = Math.max(...xs) + 24, y0 = Math.min(...ys) - 24, y1 = Math.max(...ys) + 24;
    svg.setAttribute('viewBox', `${x0} ${y0} ${x1 - x0} ${y1 - y0}`);
    // at full size on a phone the box takes the feeder's own shape, so no empty band sits under it
    svg.style.aspectRatio = matchMedia('(max-width: 700px)').matches ? `${x1 - x0} / ${y1 - y0}` : '';
    svg.innerHTML = '';
    const cov = coveredBy(chosen);
    lines.forEach((l, i) => el('line', { x1: l[0], y1: l[1], x2: l[2], y2: l[3], class: `cv ${par.has(key(l[0], l[1])) || par.has(key(l[2], l[3])) ? (cov.has(i) ? 'air' : 'blind') : 'untested'}` }, svg));
    const [sx, sy] = xy(station);
    el('rect', { x: sx - 9, y: sy - 9, width: 18, height: 18, class: 'cv-station' }, svg);
    let n = 0;
    for (const k of par.keys()) {
      if (k === station) continue;
      n++;
      const [x, y] = xy(k);
      const on = chosen.has(k);
      const g = el('g', { class: `spot${on ? ' on' : ''}`, tabindex: 0, role: 'button', 'aria-pressed': String(on), 'aria-label': `Place ${n}${on ? ', node placed' : ''}`, 'data-spot': k }, svg);
      el('circle', { cx: x, cy: y, r: 18, class: 'hit' }, g);
      el('circle', { cx: x, cy: y, r: on ? 9 : 4, class: on ? 'cv-node' : 'pt' }, g);
      const toggle = () => { if (chosen.has(k)) chosen.delete(k); else chosen.add(k); draw(); (svg.querySelector(`[data-spot="${k}"]`) as SVGElement | null)?.focus(); };
      g.addEventListener('click', toggle);
      g.addEventListener('keydown', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); toggle(); } });
    }
    const reach = lines.map((_, i) => i).filter((i) => par.has(key(lines[i][0], lines[i][1])) || par.has(key(lines[i][2], lines[i][3])));
    const tot = reach.reduce((s, i) => s + len[i], 0), got = [...cov].reduce((s, i) => s + len[i], 0);
    pct.textContent = `${Math.round((100 * got) / tot)}%`;
    pdl.innerHTML = [
      ['Far-end nodes', `${chosen.size}${chosen.size > MAXN ? ` · the relay takes ${MAXN} per feeder` : ''}`],
      ['Spans covered', `${cov.size} of ${reach.length}`],
      ['Spans still blind', `${reach.length - cov.size}`],
    ].map(([a, b]) => `<div><dt>${a}</dt><dd>${b}</dd></div>`).join('');
    pdl.classList.toggle('over', chosen.size > MAXN);
  }
  function suggest() {
    const cov = coveredBy(chosen);
    let best = '', gain = 0;
    for (const k of par.keys()) {
      if (k === station || chosen.has(k)) continue;
      let g = 0, p = par.get(k);
      while (p) { if (!cov.has(p[1])) g += len[p[1]]; p = par.get(p[0]); }
      if (g > gain) { gain = g; best = k; }
    }
    if (!best) return;
    chosen.add(best);
    draw();
    const dot = [...svg.querySelectorAll<SVGGElement>('.spot.on')].find((g) => { const c = g.querySelector('circle')!; return key(Number(c.getAttribute('cx')), Number(c.getAttribute('cy'))) === best; });
    if (dot && !reduced) gsap.fromTo(dot, { scale: 2.2, transformOrigin: 'center' }, { scale: 1, duration: 0.42, ease: 'expo.out' });
    showNodes(dot ? [dot] : []);
  }
  // on a phone the map scrolls sideways: bring the placed nodes (or the new one) into view, and the map on screen
  function showNodes(only: Element[] = []) {
    const fig = svg.closest<HTMLElement>('.dwg.scroll') || svg.parentElement!;
    const dots = only.length ? only : [...svg.querySelectorAll('.spot.on')];
    const behavior = reduced ? 'auto' : 'smooth';
    const fr = fig.getBoundingClientRect();
    if (fr.top < 0 || fr.bottom > innerHeight) fig.scrollIntoView({ block: 'nearest', behavior });
    if (!dots.length || fig.scrollWidth <= fig.clientWidth) return;
    const rs = dots.map((d) => d.getBoundingClientRect());
    const l = Math.min(...rs.map((r) => r.left)), r = Math.max(...rs.map((r) => r.right));
    fig.scrollTo({ left: fig.scrollLeft + (l + r) / 2 - (fr.left + fr.width / 2), behavior });
  }
  root.querySelectorAll<HTMLButtonElement>('[data-feeder]').forEach((b) => b.addEventListener('click', () => {
    feeder = b.dataset.feeder as 'ieee34' | 'ieee123';
    root.querySelectorAll('[data-feeder]').forEach((x) => x.setAttribute('aria-checked', String(x === b)));
    load();
  }));
  root.querySelector('[data-plan="suggest"]')!.addEventListener('click', suggest);
  root.querySelector('[data-plan="tested"]')!.addEventListener('click', () => { chosen = new Set(tested); draw(); showNodes(); });
  root.querySelector('[data-plan="clear"]')!.addEventListener('click', () => { chosen = new Set(); draw(); });
  load();
}

// ---------------------------------------------------------------- 07.3 the relay's own code, in the browser
type RelayRun = { trip: boolean; cause?: string; sample_event?: number; sample_decision?: number; decision_ms?: number; path?: string[]; samples: number };
type RelayRec = { kind: string; id: string; file: string; fs: number; t_evt_s: number; n: number; nv: number; farend_phases: number[]; farend_vthr: number[]; fall_ms: number | null;
  modes: Record<string, { settings: Record<string, number>; runs: Record<string, RelayRun> }> };
type Wasm = { memory: WebAssembly.Memory; _initialize?: () => void; rows_ptr(): number; rows_max(): number; msgs_max(): number; name_ptr(): number; defaults(): void; set_setting(v: number): number;
  put_msg(i: number, t: number, node: number, present: number, r0: number, r1: number, r2: number): void; set_node(i: number, ph: number, thr: number): void; run(n: number, nv: number, nodes: number): number;
  r_trip(w: number): number; r_cause(w: number): number; r_event(w: number): number; r_decision(w: number): number; r_path(w: number): number; r_samples(): number; cause_name(c: number): number; path_name(b: number): number;
  lb_run_replay(): number; lb_prob(i: number): number; lb_lost(): number; lb_name(i: number): number };

function makeWr() {
  const root = document.querySelector<HTMLElement>('[data-wr]');
  if (!root) return { record: (_i: number) => {} };
  const out = root.querySelector<HTMLElement>('[data-wr-out]')!;
  const runBtn = root.querySelector<HTMLButtonElement>('[data-wr-run]')!;
  let man: { records: RelayRec[] } | null = null;
  let X: Wasm | null = null;
  const loaded = new Map<string, { rows: Int32Array; msgs: number[][] }>();
  let recI = 0, mode = 'full', link = 'working', busy = false, started = false;
  const fmt = (v: number) => v.toLocaleString('en-US');
  const ms = (s: number, r: RelayRec) => Math.round((s / r.fs - r.t_evt_s) * 100000) / 100;
  const cstr = (p: number) => { const m = new Uint8Array(X!.memory.buffer); let e = p; while (m[e]) e++; return new TextDecoder().decode(m.subarray(p, e)); };

  async function bytes(url: string) {
    const b = new Uint8Array(await (await fetch(url)).arrayBuffer());
    if (b[0] !== 0x1f || b[1] !== 0x8b) return b; // already unpacked on the way
    const s = new Blob([b]).stream().pipeThrough(new DecompressionStream('gzip'));
    return new Uint8Array(await new Response(s).arrayBuffer());
  }
  async function ensure(r: RelayRec) {
    if (!X) {
      const buf = await (await fetch('/relay/mdetect.wasm')).arrayBuffer();
      const { instance } = await WebAssembly.instantiate(buf, {});
      X = instance.exports as unknown as Wasm;
      X._initialize?.();
    }
    if (loaded.has(r.id)) return loaded.get(r.id)!;
    const b = await bytes(`/relay/${r.file}`);
    const dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
    const n = dv.getUint32(0, true), nv = dv.getUint32(4, true);
    const rows = new Int32Array(n * 8);
    const slot = [0, 1, 2, 4, 5, 6]; // In and Vn stay zero: the relay never reads them
    for (let c = 0; c < 6; c++) { let v = 0, d = 0; const o = 8 + c * n * 4; for (let i = 0; i < n; i++) { d += dv.getInt32(o + i * 4, true); v += d; rows[i * 8 + slot[c]] = v; } }
    const msgs: number[][] = [];
    for (let i = 0, o = 8 + 6 * n * 4; i < nv; i++, o += 28) msgs.push([dv.getFloat64(o, true), dv.getUint32(o + 8, true), dv.getUint32(o + 12, true), dv.getInt32(o + 16, true), dv.getInt32(o + 20, true), dv.getInt32(o + 24, true)]);
    const rec = { rows, msgs };
    loaded.set(r.id, rec);
    return rec;
  }

  const MODE_NAME: Record<string, string> = { full: 'MIDAIR', single: 'MIDAIR, station only', base_51: 'The 51/51N baseline', base_46bc: 'The I2/I1 baseline' };
  const CAUSE: Record<string, string> = { break_farend: 'a broken conductor, confirmed by the far end', break_single: 'a broken conductor, from the station currents alone', break_deadline: 'undecided at the deadline (fire season)', negseq_46bc: 'the I2/I1 broken-conductor element', oc51: 'time overcurrent', oc50: 'instantaneous overcurrent', oc51n: 'residual time overcurrent', oc50n: 'residual instantaneous overcurrent', hif_ground: 'a conductor arcing on the ground' };

  function line(r: RelayRec, dec: number | null) {
    const fall = r.fall_ms!;
    const W = Math.round(Math.min(640, Math.max(300, out.clientWidth || 640))), H = 64, L = 4, R = 4;
    const end = Math.max(fall, dec ?? 0) * 1.04;
    const X0 = (t: number) => L + (t / end) * (W - L - R);
    const near = dec != null && X0(fall) - X0(dec) < 150;
    let g = `<line class="ax" x1="${L}" x2="${W - R}" y1="30" y2="30"/><line class="fall" x1="${X0(0)}" x2="${X0(fall)}" y1="30" y2="30"/>`;
    g += `<text x="${L}" y="56">wire parts, 0</text>`;
    g += `<line class="land" x1="${X0(fall)}" x2="${X0(fall)}" y1="18" y2="42"/><text class="land-t" x="${X0(fall)}" y="56" text-anchor="end">lands +${fmt(Math.round(fall))} ms</text>`;
    if (dec != null) g += `<line class="dec" x1="${X0(dec)}" x2="${X0(dec)}" y1="14" y2="46"/><text class="dec-t" x="${X0(dec)}" y="10" text-anchor="${near ? 'end' : 'start'}" dx="${near ? -4 : 4}">decided +${dec} ms</text>`;
    return `<svg class="wr-line" viewBox="0 0 ${W} ${H}" role="img" aria-label="The fall from break to landing, with the decision marked">${g}</svg>`;
  }

  async function run() {
    if (!man || busy) return;
    const r = man.records[recI];
    busy = true; runBtn.disabled = true;
    if (!loaded.has(r.id)) out.innerHTML = `<p class="calc-n wr-idle">&hellip;</p><p class="calc-s">Loading the record and the relay.</p>`;
    let rec;
    try { rec = await ensure(r); } catch {
      out.innerHTML = `<p class="calc-n hot">No run</p><p class="calc-s">This browser could not load or unpack the record. The host build&rsquo;s answers are in evidence/wasm/parity.json.</p>`;
      busy = false; runBtn.disabled = false; return;
    }
    const x = X!;
    new Int32Array(x.memory.buffer, x.rows_ptr(), rec.rows.length).set(rec.rows);
    r.farend_phases.forEach((ph, i) => x.set_node(i, ph, r.farend_vthr[i]));
    const spec = r.modes[mode];
    x.defaults();
    const enc = new TextEncoder();
    for (const [k, v] of Object.entries(spec.settings)) {
      const nb = new Uint8Array(x.memory.buffer, x.name_ptr(), 64); nb.fill(0); nb.set(enc.encode(k));
      x.set_setting(v);
    }
    const msgs = link === 'lost' ? rec.msgs.filter((m) => m[0] < r.t_evt_s) : link === 'late50' ? rec.msgs.map(([t, ...m]) => [t + 0.05, ...m]) : rec.msgs;
    msgs.forEach((m, i) => x.put_msg(i, m[0], m[1], m[2], m[3], m[4], m[5]));
    const t0 = performance.now();
    const rc = x.run(r.n, msgs.length, r.farend_phases.length);
    const took = performance.now() - t0;
    const trip = rc === 0 && !!x.r_trip(0);
    const cause = trip ? cstr(x.cause_name(x.r_cause(0))) : '';
    const sDec = trip ? x.r_decision(0) : 0;
    const dec = trip ? ms(sDec, r) : null;
    const path: string[] = [];
    const bits = x.r_path(trip ? 0 : 2);
    for (let b = 0; b < 17; b++) if (bits & (1 << b)) path.push(cstr(x.path_name(b)));
    const samples = x.r_samples();
    const h = spec.runs[link];
    const same = rc === 0 && trip === h.trip && samples === h.samples && (!trip || (cause === h.cause && sDec === h.sample_decision));
    const isBreak = r.kind === 'break';
    let big: string, cls: string, say: string;
    if (trip) {
      big = `+${dec} ms`; cls = isBreak ? 'ok' : 'hot';
      say = isBreak ? `${MODE_NAME[mode]} trips on ${CAUSE[cause] ?? cause}, ${dec} ms after the wire parted and ${fmt(Math.round(r.fall_ms! - dec!))} ms before it lands.` : `${MODE_NAME[mode]} trips on a motor start: a false trip.`;
    } else {
      big = 'No trip'; cls = isBreak ? 'hot' : 'ok';
      say = !isBreak ? `${MODE_NAME[mode]} does not trip, as it should: a motor start is not a broken wire.`
        : mode === 'base_51' ? 'The wire lands live. A broken wire takes load off the feeder, so an overcurrent relay sees nothing to trip on.'
        : mode === 'full' && link === 'lost' ? 'The wire lands live. Once the link went quiet the far-end nodes went stale, and the far-end method does not trip on a phase no fresh node measures. Station only trips this record. A fallback to it is a setting; tuning on the development feeder, where the link never failed, found it changed nothing, so it ships off.'
        : 'The wire lands live.';
    }
    if (mode === 'full' && link === 'late50' && trip) say += ' The far-end method waits for the far end: every millisecond the link adds, the decision waits too.';
    out.innerHTML = `<p class="calc-n ${cls}">${big}</p><p class="calc-s">${say}</p>`
      + (isBreak && r.fall_ms ? line(r, dec) : '')
      + `<dl class="wr-facts"><dt>read</dt><dd>${fmt(samples)} of ${fmt(r.n)} samples${trip ? ', stopped at the trip' : ''}</dd><dt>in this browser</dt><dd>${took < 1 ? '&lt; 1' : took.toFixed(1)} ms</dd><dt>path</dt><dd>${path.join(' → ') || '—'}</dd></dl>`
      + `<p class="wr-match${same ? '' : ' no'}">${same ? `Same answer as the host build${h.trip ? `: same cause, decided on the same sample (${fmt(h.sample_decision!)})` : ', with the same number of samples read'}.` : 'This run differs from the host build. Please tell us: that should never happen.'}</p>`;
    showLabel(x, isBreak);
    busy = false; runBtn.disabled = false;
    started = true;
    runBtn.textContent = 'Run it again';
  }

  const lbBox = root.querySelector<HTMLElement>('[data-wr-lb]');
  const LB_NAME: Record<string, string> = { break: 'a broken conductor', load_change: 'a load change', fuse: 'a fuse operating', motor_start: 'a motor start', capacitor: 'a capacitor switching', der_trip: 'a generator tripping off', other: 'something else' };
  function showLabel(x: Wasm, isBreak: boolean) {
    if (!lbBox) return;
    const cls = typeof x.lb_run_replay === 'function' ? x.lb_run_replay() : -1;
    if (cls < 0) { lbBox.hidden = true; return; }
    const rows = Array.from({ length: 7 }, (_, i) => ({ k: cstr(x.lb_name(i)), p: x.lb_prob(i) })).sort((a, b) => b.p - a.p);
    const top = rows[0];
    const right = (top.k === 'break') === isBreak && (isBreak || top.k === 'motor_start');
    let say = `It reads this as ${LB_NAME[top.k] ?? top.k} (${Math.round(top.p * 100)}%).`;
    if (top.k === 'break') say += ` Estimated share of the phase current lost: ${Math.round(x.lb_lost() * 100)}%, which ranks the likely spans on the crew ticket.`;
    say += right ? ' That matches the record.' : ' That does not match the record: one reason it is advice only.';
    lbBox.querySelector<HTMLElement>('[data-wr-lb-say]')!.textContent = say;
    lbBox.querySelector<HTMLElement>('[data-wr-lb-bars]')!.innerHTML = rows.map((r) =>
      `<div class="lb-row${r === top ? ' top' : ''}"><span class="lb-k">${(LB_NAME[r.k] ?? r.k).replace(/^an? /, '')}</span><span class="lb-bar"><i style="width:${(r.p * 100).toFixed(1)}%"></i></span><span class="lb-v">${(r.p * 100).toFixed(1)}%</span></div>`).join('');
    lbBox.hidden = false;
  }

  async function start() {
    if (!man) { try { man = await (await fetch('/relay/records.json')).json(); } catch { out.innerHTML = '<p class="calc-n hot">No run</p><p class="calc-s">The record list did not load.</p>'; return; } }
    await run();
  }
  runBtn.addEventListener('click', start);
  const pick = (attr: string, set: (v: string) => void) => root.querySelectorAll<HTMLButtonElement>(`[${attr}]`).forEach((b) => b.addEventListener('click', () => {
    root.querySelectorAll(`[${attr}]`).forEach((x) => x.setAttribute('aria-checked', String(x === b)));
    set(b.getAttribute(attr)!);
    if (started) run();
  }));
  pick('data-wr-mode', (v) => { mode = v; });
  pick('data-wr-link', (v) => { link = v; });
  return { record: (i: number) => { recI = i; if (started) run(); } };
}

// ---------------------------------------------------------------- 07.3 event record viewer
export function mountRecords() {
  if (!document.querySelector('[data-rec]')) return;
  const wr = makeWr();
  type Rec = (typeof records.records)[number];
  const root = document.querySelector<HTMLElement>('[data-rec]')!;
  const svg = root.querySelector<SVGSVGElement>('[data-rec-svg]')!;
  const head = root.querySelector<HTMLElement>('[data-rec-head]')!;
  const read = root.querySelector<HTMLElement>('[data-rec-read]')!;
  let cur = 0;
  const PH = 'ABC';
  const tAt = (r: Rec, i: number) => r.t0_ms + (i * 1000) / r.fs_shown;

  function draw() {
    const r = records.records[cur] as Rec;
    const brokenPh = r.truth.kind === 'break' ? (r.truth.phase as number) - 1 : -1;
    head.innerHTML = r.kind === 'break'
      ? `<p><b>Conductor break</b> on phase ${PH[brokenPh]}, model line ${String(r.truth.span).replace(/^(\d{3})(\d{3})$/, '$1–$2')} of ${r.feeder.toUpperCase().replace('IEEE', 'IEEE ')} (drawn on the home page as span 11–12), ${Number(r.truth.height_m).toFixed(2)} m up. Detector: <b class="ours">trip, ${r.cause?.replace('_', ' ')}</b>, first saw it at +${r.seen_ms} ms and decided at +${r.decision_ms} ms. This is the break the home page replays; there the trip reaches the breaker at +${Math.round((site.demo.slots[0].trip_rx_s! - site.demo.slots[0].t_break_s!) * 1000)} ms.</p><p class="src">decision path: ${(r.path || []).join(' → ')}</p>`
      : `<p><b>Motor start</b> on ${r.feeder.toUpperCase().replace('IEEE', 'IEEE ')}: inrush on all three phases, no wire down. Detector: <b class="ours">no trip</b>, as it should.</p><p class="src">an event that must not trip</p>`;
    const W = Math.max(320, Math.round(svg.clientWidth || 900)), L = 58, R = 14;
    const n = r.i_a[0].length;
    const lanes: [number, number][] = [];
    r.farend_phases.forEach((mask, node) => { for (let p = 0; p < 3; p++) if (mask & (1 << p)) lanes.push([node, p]); });
    const PH1 = 150, PH2 = 150, LANE = 15, GAP = 34;
    const H = 30 + PH1 + GAP + PH2 + GAP + lanes.length * LANE + 44;
    svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
    svg.innerHTML = '';
    const X = (i: number) => L + (i / (n - 1)) * (W - L - R);
    // the broken phase is drawn like the others until the wire parts, and in enamel after it
    const X0 = L + ((0 - r.t0_ms) / (((n - 1) * 1000) / r.fs_shown)) * (W - L - R);
    const defs = el('defs', {}, svg);
    el('rect', { x: 0, y: 0, width: X0, height: 4000 }, el('clipPath', { id: 'rec-pre' }, defs));
    el('rect', { x: X0, y: 0, width: W, height: 4000 }, el('clipPath', { id: 'rec-post' }, defs));
    const split = (d: string, cls: string, broken: boolean) => {
      if (!broken) { el('path', { d, class: cls }, svg); return; }
      el('path', { d, class: cls, 'clip-path': 'url(#rec-pre)' }, svg);
      el('path', { d, class: `${cls} broken`, 'clip-path': 'url(#rec-post)' }, svg);
    };
    const panel = (y0: number, h: number, data: number[][], unit: string, title: string) => {
      const m = Math.max(...data.flat().map(Math.abs)) * 1.08 || 1;
      const Y = (v: number) => y0 + h / 2 - (v / m) * (h / 2);
      el('rect', { x: L, y: y0, width: W - L - R, height: h, class: 'frame' }, svg);
      el('line', { x1: L, x2: W - R, y1: y0 + h / 2, y2: y0 + h / 2, class: 'zero' }, svg);
      el('text', { x: L - 8, y: y0 + 12, 'text-anchor': 'end' }, svg, `${Math.round(m)}`);
      el('text', { x: L - 8, y: y0 + h / 2 + 4, 'text-anchor': 'end' }, svg, '0');
      el('text', { x: L, y: y0 - 8, class: 'q' }, svg, title);
      data.forEach((s, p) => {
        let d = '';
        s.forEach((v, i) => { d += `${i ? 'L' : 'M'}${X(i).toFixed(1)},${Y(v).toFixed(1)}`; });
        split(d, `wave p${p}`, p === brokenPh);
      });
      el('text', { x: W - R, y: y0 - 8, 'text-anchor': 'end', class: 'q' }, svg, unit);
    };
    const y1 = 30, y2 = y1 + PH1 + GAP, y3 = y2 + PH2 + GAP;
    panel(y1, PH1, r.i_a, 'A', 'phase currents');
    panel(y2, PH2, r.v_kv, 'kV', 'phase voltages at the station');
    // far-end voltage presence: high while present
    const narrow = W < 600;
    el('text', { x: L, y: y3 - 10, class: 'q' }, svg, narrow ? 'far-end presence' : 'far-end voltage presence, per node and phase');
    const tEnd = r.t0_ms + ((n - 1) * 1000) / r.fs_shown;
    const XT = (t: number) => L + ((t - r.t0_ms) / (tEnd - r.t0_ms)) * (W - L - R);
    lanes.forEach(([node, p], li) => {
      const y = y3 + li * LANE;
      const msgs = r.vpres.filter((v) => v[1] === node).map((v) => [v[0] * 1000, (v[2] >> p) & 1] as [number, number]);
      el('text', { x: L - 8, y: y + 10, 'text-anchor': 'end' }, svg, `N${node}${PH[p]}`);
      if (!msgs.length) return;
      let d = `M${L},${y + (msgs[0][1] ? 2 : 11)}`;
      msgs.forEach(([t, v]) => { const x = Math.max(L, Math.min(W - R, XT(t))); d += `H${x.toFixed(1)}V${y + (v ? 2 : 11)}`; });
      d += `H${W - R}`;
      split(d, 'lane', p === brokenPh);
    });
    // event markers
    const mk = (t: number, label: string, cls: string, left: boolean) => {
      const x = XT(t);
      el('line', { x1: x, x2: x, y1: y1, y2: H - 30, class: `mk ${cls}` }, svg);
      if (label) el('text', { x: left ? x - 4 : x + 4, y: H - 18, 'text-anchor': left ? 'end' : 'start', class: `mk-t ${cls}` }, svg, label);
    };
    mk(0, narrow ? (r.kind === 'break' ? 'break' : 'start') : r.kind === 'break' ? 'wire breaks' : 'motor starts', 'evt', true);
    if (r.seen_ms != null) mk(r.seen_ms, '', 'seen', false);
    if (r.decision_ms != null) mk(r.decision_ms, narrow ? `trip +${r.decision_ms}` : `trip decided +${r.decision_ms} ms`, 'dec', false);
    if (!narrow) el('text', { x: W - R, y: H - 18, 'text-anchor': 'end', class: 'q' }, svg, 'ms from the event');
    const step = narrow ? 50 : 20;
    for (let t = Math.ceil(r.t0_ms / step) * step; t <= tEnd; t += step) el('text', { x: XT(t), y: H - 2, 'text-anchor': 'middle', class: 'q' }, svg, `${t > 0 ? '+' : ''}${t}`);
    const cursor = el('line', { x1: -10, x2: -10, y1: y1, y2: H - 30, class: 'cur' }, svg);
    const hit = el('rect', { x: L, y: 0, width: W - L - R, height: H, fill: 'transparent' }, svg);
    const show = (cx: number) => {
      const b = svg.getBoundingClientRect();
      const ux = ((cx - b.left) / b.width) * W;
      const i = Math.max(0, Math.min(n - 1, Math.round(((ux - L) / (W - L - R)) * (n - 1))));
      cursor.setAttribute('x1', String(X(i))); cursor.setAttribute('x2', String(X(i)));
      const t = tAt(r, i);
      read.textContent = `t ${t >= 0 ? '+' : ''}${t.toFixed(0)} ms · Ia ${r.i_a[0][i].toFixed(1)} Ib ${r.i_a[1][i].toFixed(1)} Ic ${r.i_a[2][i].toFixed(1)} A · Va ${r.v_kv[0][i].toFixed(2)} Vb ${r.v_kv[1][i].toFixed(2)} Vc ${r.v_kv[2][i].toFixed(2)} kV`;
    };
    hit.addEventListener('pointermove', (e) => show(e.clientX));
    hit.addEventListener('pointerdown', (e) => show(e.clientX));
  }
  root.querySelectorAll<HTMLButtonElement>('[data-rec-i]').forEach((b) => b.addEventListener('click', () => {
    cur = Number(b.dataset.recI);
    root.querySelectorAll('[data-rec-i]').forEach((x) => x.setAttribute('aria-checked', String(x === b)));
    read.textContent = 'Move over the plot to read the samples.';
    draw();
    wr.record(cur);
  }));
  root.querySelector('[data-rec-csv]')!.addEventListener('click', () => {
    const r = records.records[cur] as Rec;
    const rows = ['t_ms,ia_a,ib_a,ic_a,va_kv,vb_kv,vc_kv'];
    for (let i = 0; i < r.i_a[0].length; i++) rows.push([tAt(r, i).toFixed(2), ...r.i_a.map((s) => s[i]), ...r.v_kv.map((s) => s[i])].join(','));
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([`# ${r.id} · ${records.note} · 1 kHz from the 4 kHz stream; t from the event\n` + rows.join('\n') + '\n'], { type: 'text/csv' }));
    a.download = `midair-${r.id}.csv`;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  });
  let rt = 0;
  window.addEventListener('resize', () => { clearTimeout(rt); rt = window.setTimeout(draw, 150); });
  draw();
}
