// Each inner page's first screen carries a small drawing of its own subject in the fourth column,
// drawn at true size from the same data the page reads further down.
import site from '../data/site.json';
import claims from '../data/claims.json';

const NS = 'http://www.w3.org/2000/svg';
function el(tag: string, a: Record<string, string | number>, p: Element, text?: string) {
  const e = document.createElementNS(NS, tag);
  for (const [k, v] of Object.entries(a)) e.setAttribute(k, String(v));
  if (text !== undefined) e.textContent = text;
  p.appendChild(e);
  return e;
}

type Draw = (svg: SVGSVGElement, W: number) => number;

const coverage: Draw = (svg, W) => {
  const c = site.coverage.ieee123 as { lines: [number, number, number, number, string][]; nodes: number[][]; station: number[] };
  const xs = c.lines.flatMap((l) => [l[0], l[2]]), ys = c.lines.flatMap((l) => [l[1], l[3]]);
  const x0 = Math.min(...xs), x1 = Math.max(...xs), y0 = Math.min(...ys), y1 = Math.max(...ys);
  const k = (W - 16) / (x1 - x0);
  const H = Math.round((y1 - y0) * k) + 16;
  const X = (x: number) => 8 + (x - x0) * k, Y = (y: number) => 8 + (y - y0) * k;
  for (const [ax, ay, bx, by, st] of c.lines) el('line', { x1: X(ax), y1: Y(ay), x2: X(bx), y2: Y(by), class: `cv ${st}` }, svg);
  for (const [nx, ny] of c.nodes) el('circle', { cx: X(nx), cy: Y(ny), r: 5, class: 'node' }, svg);
  el('rect', { x: X(c.station[0]) - 6, y: Y(c.station[1]) - 6, width: 12, height: 12, class: 'stn' }, svg);
  return H;
};

const trials: Draw = (svg, W) => {
  const f = site.faults as Record<string, Record<'isolated' | 'monolith', { dead: number; trials: number }>>;
  const keys = Object.keys(f);
  const n = Math.max(...keys.map((k) => f[k].isolated.trials));
  const cell = (W - 2) / n;
  let y = 0;
  for (const [build, name] of [['isolated', 'Separate processes'], ['monolith', 'One process']] as const) {
    let live = 0;
    el('text', { x: 0, y: y + 13, class: 'cap' }, svg, name);
    y += 22;
    keys.forEach((k) => {
      const r = f[k][build];
      for (let i = 0; i < r.trials; i++) {
        const dead = i < r.dead;
        if (!dead) live++;
        el('rect', { x: i * cell, y, width: Math.max(1, cell - 1.2), height: Math.max(1, cell - 1.2), class: dead ? 'sq' : 'sq live' }, svg);
      }
      y += cell;
    });
    el('text', { x: 0, y: y + 16, class: 'cap q' }, svg, `${live} landed live`);
    y += 34;
  }
  return y - 10;
};

const cases: Draw = (svg, W) => {
  const words: Record<string, string> = { air: 'dead in the air', ok: 'holds, correctly', missed: 'still missed', false_trip: 'still false-trips' };
  const cs = site.storm.cases as { id: string; fixed: boolean; outcome_now: string }[];
  const h = 40, gap = 5, rows = Math.ceil(cs.length / 2), tw = (W - gap) / 2;
  cs.forEach((c, i) => {
    const x = i < rows ? 0 : tw + gap, y = (i % rows) * (h + gap);
    el('rect', { x: x + 0.5, y: y + 0.5, width: tw - 1, height: h, class: c.fixed ? 'tile fixed' : 'tile open' }, svg);
    el('text', { x: x + 10, y: y + 17, class: c.fixed ? 'tt on' : 'tt' }, svg, c.id);
    el('text', { x: x + 10, y: y + 33, class: c.fixed ? 'ts on' : 'ts' }, svg, words[c.outcome_now] || c.outcome_now.replace('_', ' '));
  });
  return rows * (h + gap) - gap + 1;
};

const gate: Draw = (svg, W) => {
  const ps = site.processes as { name: string; prio: number }[];
  const h = 34, gap = 8, bw = Math.min(W - 70, 190);
  ps.forEach((p, i) => {
    const y = i * (h + gap), lock = p.name === 'lockoutd';
    el('rect', { x: 0.5, y: y + 0.5, width: bw, height: h, class: lock ? 'pbox on' : 'pbox' }, svg);
    el('text', { x: 10, y: y + 22, class: lock ? 'pt on' : 'pt' }, svg, `${p.name} · ${p.prio}`);
    if (lock) {
      const cy = y + h / 2;
      el('path', { d: `M${bw + 1},${cy} H${W - 30}`, class: 'wire' }, svg);
      el('rect', { x: W - 30, y: cy - 12, width: 24, height: 24, class: 'bkr' }, svg);
      el('text', { x: W - 1, y: cy + 30, 'text-anchor': 'end', class: 'cap q' }, svg, '52 · F1');
    }
  });
  return ps.length * (h + gap) - gap + 1;
};

const bench: Draw = (svg, W) => {
  // honest about status: only the host build runs today; the QNX images wait on the SDP (see the status table below)
  const units: [string, string, boolean][] = [['Development machine', 'host build · runs today', true], ['QEMU', 'QNX 8.0 image · pending', false], ['Raspberry Pi 5', 'QNX 8.0 image · pending', false]];
  const h = 64, gap = 40;
  units.forEach(([a, b, ok], i) => {
    const y = i * (h + gap);
    el('rect', { x: 0.5, y: y + 0.5, width: W - 1, height: h, class: ok ? 'pbox' : 'pbox pend' }, svg);
    el('rect', { x: 12, y: y + 14, width: 44, height: 30, class: ok ? 'scr' : 'scr pend' }, svg);
    el('path', { d: `M26,${y + 50} h16`, class: 'wire thin' }, svg);
    el('text', { x: 70, y: y + 28, class: 'pt' }, svg, a);
    el('text', { x: 70, y: y + 46, class: 'cap q' }, svg, b);
    if (i < units.length - 1) {
      el('path', { d: `M${W / 2},${y + h + 1} V${y + h + gap}`, class: 'wire thin dash' }, svg);
      el('text', { x: W / 2 + 10, y: y + h + gap / 2 + 5, class: 'cap q' }, svg, 'same source');
    }
  });
  return units.length * (h + gap) - gap + 1;
};


// The fall drawn to scale in time, top to bottom: break, trip and open all fit in the first few percent of it.
const scale: Draw = (svg, W) => {
  const r = site.demo.slots.find((s) => s.kind === 'break')!;
  const ms = (v: number) => Math.round((v - r.t_break_s!) * 1000);
  const trip = ms(r.trip_rx_s!), open = ms(r.open_s!), land = ms(r.t_land_s!);
  const top = 6, Hs = 330, x = 10, bw = 14;
  const Y = (t: number) => top + (t / land) * Hs;
  el('rect', { x, y: Y(0), width: bw, height: Hs, class: 'tbar' }, svg);
  el('rect', { x, y: Y(open), width: bw, height: Hs - (Y(open) - top), class: 'tbar dead' }, svg);
  el('rect', { x, y: Y(0), width: bw, height: Y(open) - Y(0), class: 'tbar live' }, svg);
  const mark = (t: number, a: string, b: string, cls = '', dy = 0) => {
    el('path', { d: `M${x + bw},${Y(t)} h6 L${x + bw + 18},${Y(t) + dy}`, class: 'wire thin' }, svg);
    el('text', { x: x + bw + 24, y: Y(t) + 4 + dy, class: `pt ${cls}` }, svg, a);
    el('text', { x: W - 1, y: Y(t) + 4 + dy, 'text-anchor': 'end', class: 'cap q' }, svg, b);
  };
  mark(0, 'Phase A parts', 'T+0 ms', '', -4);
  mark(trip, 'Trip sent', `T+${trip} ms`, '', 14);
  mark(open, 'Breaker open', `T+${open} ms`, 'bl', 30);
  mark(land, 'Wire lands', `T+${land} ms`);
  el('text', { x: x + bw + 24, y: (Y(open) + Y(land)) / 2 + 30, class: 'cap bl' }, svg, `dead for the last ${claims['demo.host.dead_before_ground']}`);
  el('text', { x: x + bw + 24, y: (Y(open) + Y(land)) / 2 + 48, class: 'cap q' }, svg, 'of the fall');
  return top + Hs + 8;
};

// A rating plate, as riveted to the side of a relay: the figures are read from the claims when the site is built.
const plate: Draw = (svg, W) => {
  const rows: [string, string][] = [
    ['Trip sent', claims['demo.host.trip_ms']],
    ['Breaker open', claims['demo.host.open_ms']],
    ['Wire lands', claims['demo.host.land_ms']],
    ['Feeders', `${site.demo.slots.length} in the demo`],
    ['Rig', 'low voltage only'],
  ];
  const h = 64 + rows.length * 26 + 34;
  el('rect', { x: 0.5, y: 0.5, width: W - 1, height: h, rx: 6, class: 'plate' }, svg);
  for (const [cx, cy] of [[12, 12], [W - 12, 12], [12, h - 11], [W - 12, h - 11]]) el('circle', { cx, cy, r: 3.5, class: 'rivet' }, svg);
  el('text', { x: 24, y: 32, class: 'pl-h' }, svg, 'MIDAIR');
  el('text', { x: W - 24, y: 32, 'text-anchor': 'end', class: 'cap q' }, svg, 'DS-1');
  el('text', { x: 24, y: 50, class: 'cap q' }, svg, 'feeder relay · prototype');
  el('path', { d: `M16,60 H${W - 16}`, class: 'wire thin' }, svg);
  rows.forEach(([a, b], i) => {
    const y = 82 + i * 26;
    el('text', { x: 24, y, class: 'cap' }, svg, a);
    el('text', { x: W - 24, y, 'text-anchor': 'end', class: 'pt' }, svg, b);
  });
  el('text', { x: 24, y: h - 16, class: 'cap q' }, svg, 'host run · not certified');
  return h + 1;
};

// The hazard log as a rack of tags, the way hazards are tagged on site: H1, the wire on the ground still live, is the red one.
const hazards: Draw = (svg, W) => {
  const hz = site.hazards as Record<string, string>[];
  const cols = 5, gap = 8, tw = (W - gap * (cols - 1)) / cols, th = 30;
  hz.forEach((r, i) => {
    const x = (i % cols) * (tw + gap), y = Math.floor(i / cols) * (th + gap + 8) + 8;
    const first = i === 0;
    el('circle', { cx: x + tw / 2, cy: y - 3, r: 3, class: 'rivet' }, svg);
    el('rect', { x: x + 0.5, y: y + 0.5, width: tw - 1, height: th, rx: 2, class: first ? 'htag hot' : 'htag' }, svg);
    el('text', { x: x + tw / 2, y: y + 20, 'text-anchor': 'middle', class: first ? 'pt on' : 'pt' }, svg, r['#'] || `H${i + 1}`);
  });
  const rows = Math.ceil(hz.length / cols);
  return rows * (th + gap + 8) + 4;
};


// Tools: the fall time at six heights, each bar to scale; the red head is the run's time to open, the blue rest is the wire falling dead.
const margin: Draw = (svg, W) => {
  const r = site.demo.slots.find((s) => s.kind === 'break')!;
  const open = (r.open_s! - r.t_break_s!);
  const hs = [4, 6, 8, 10, 12, 14], g = 9.81, tMax = Math.sqrt((2 * 15) / g);
  const lx = 40, rx = W - 52, row = 26, top = 4;
  const X = (t: number) => lx + (t / tMax) * (rx - lx);
  hs.forEach((h, i) => {
    const y = top + i * row, t = Math.sqrt((2 * h) / g);
    el('text', { x: lx - 8, y: y + 13, 'text-anchor': 'end', class: 'cap q' }, svg, `${h} m`);
    el('rect', { x: lx, y: y + 3, width: X(t) - lx, height: 12, class: 'tbar dead' }, svg);
    el('rect', { x: lx, y: y + 3, width: X(open) - lx, height: 12, class: 'tbar live' }, svg);
    el('text', { x: W - 1, y: y + 13, 'text-anchor': 'end', class: 'cap' }, svg, `${t.toFixed(2)} s`);
  });
  const yb = top + hs.length * row + 4;
  el('path', { d: `M${lx},${yb} H${rx}`, class: 'wire thin' }, svg);
  el('text', { x: lx, y: yb + 18, class: 'cap bl' }, svg, `open at ${Math.round(open * 1000)} ms`);
  el('text', { x: rx, y: yb + 18, 'text-anchor': 'end', class: 'cap q' }, svg, 'fall time');
  return yb + 26;
};

const DRAW: Record<string, Draw> = { coverage, trials, cases, gate, bench, scale, plate, hazards, margin };

export function mountMotif() {
  const box = document.querySelector<HTMLElement>('[data-motif]');
  if (!box) return;
  const draw = DRAW[box.dataset.motif || ''];
  if (!draw) return;
  const svg = document.createElementNS(NS, 'svg') as SVGSVGElement;
  svg.setAttribute('class', 'motif');
  box.prepend(svg);
  const strip = document.querySelector<HTMLElement>('.ph-strip');
  const render = () => {
    if (strip) box.style.top = `${strip.offsetTop + strip.offsetHeight + 32}px`;
    const W = Math.floor(box.getBoundingClientRect().width);
    if (W < 120) return;
    svg.innerHTML = '';
    const H = draw(svg, W);
    svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
    svg.setAttribute('width', String(W));
    svg.setAttribute('height', String(H));
  };
  render();
  let t = 0;
  window.addEventListener('resize', () => { clearTimeout(t); t = window.setTimeout(render, 150); });
}
