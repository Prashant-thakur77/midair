// Shared drawings built from the evidence data: trial dots, storm cases, the priority ladder, coverage maps.
import site from '../data/site.json';

const NS = 'http://www.w3.org/2000/svg';
function el<K extends keyof SVGElementTagNameMap>(tag: K, attrs: Record<string, string | number>, parent?: Element) {
  const e = document.createElementNS(NS, tag);
  for (const k in attrs) e.setAttribute(k, String(attrs[k]));
  parent?.appendChild(e);
  return e;
}

// "49/50" -> 49 filled squares, the rest hatched as misses
export function fillDots(scope: HTMLElement) {
  scope.querySelectorAll<HTMLElement>('[data-dots]').forEach((d) => {
    const raw = (d.dataset.dots === 'a' ? scope.dataset.a : scope.dataset.b) || '0/0';
    const [hit, n] = raw.split('/').map(Number);
    d.innerHTML = '';
    for (let i = 0; i < n; i++) {
      const s = document.createElement('i');
      s.className = i < hit ? 'd' : 'miss';
      d.appendChild(s);
    }
  });
}

export function fillCases(box: HTMLElement, href = '/storm-maker/') {
  box.innerHTML = '';
  for (const c of site.storm.cases) {
    const a = document.createElement('a');
    a.href = `${href}#${c.id}`;
    a.className = c.fixed ? 'fixed' : 'fail';
    a.innerHTML = `<span>${c.id}</span><span class="vh"> ${c.family.replace(/_/g, ' ')}, </span><span class="st">${c.fixed ? 'fixed' : 'still fails'}</span>`;
    box.appendChild(a);
  }
}

export function drawLadder(svg: SVGSVGElement) {
  const ps = site.processes;
  const W = Math.round(Math.max(360, Math.min(640, svg.clientWidth || 640))), row = 34, top = 18, left = 96, max = 60;
  svg.setAttribute('viewBox', `0 0 ${W} ${top + ps.length * row + 30}`);
  svg.innerHTML = '';
  ps.forEach((p, i) => {
    const y = top + i * row;
    const w = ((W - left - 120) * p.prio) / max;
    const t = el('text', { x: 0, y: y + 15 }, svg); t.textContent = p.name;
    el('rect', { x: left, y: y + 4, width: w, height: 14, class: p.name === 'lockoutd' ? 'bar-l' : p.cores === '0' ? 'bar-s' : 'bar-p' }, svg);
    const v = el('text', { x: left + w + 8, y: y + 15 }, svg); v.textContent = `${p.prio}`;
    const c = el('text', { x: W - 4, y: y + 15, 'text-anchor': 'end', class: 'q' }, svg); c.textContent = `core ${p.cores}`;
    el('line', { x1: 0, x2: W, y1: y + row - 6, y2: y + row - 6, class: 'ink', opacity: 0.25 }, svg);
  });
  const prot = ps.filter((p) => p.cores !== '0').length;
  const yb = top + prot * row - 6;
  el('line', { x1: 0, x2: W, y1: yb, y2: yb, class: 'ink', 'stroke-dasharray': '4 3' }, svg);
  const l = el('text', { x: W - 4, y: top + ps.length * row + 18, 'text-anchor': 'end', class: 'q' }, svg);
  l.textContent = 'SCHED_FIFO priority · qnx/common/rt.h';
}

// Held-out coverage map, redrawn as a one-line: covered spans in ink, blind spans hatched in red.
export function drawCoverage(svg: SVGSVGElement, name: 'ieee34' | 'ieee123') {
  const m = site.coverage[name] as unknown as { lines: [number, number, number, number, string][]; nodes: [number, number][]; station: [number, number] | null };
  const xs = m.lines.flatMap((l) => [l[0], l[2]]), ys = m.lines.flatMap((l) => [l[1], l[3]]);
  const x0 = Math.min(...xs) - 20, x1 = Math.max(...xs) + 20, y0 = Math.min(...ys) - 20, y1 = Math.max(...ys) + 20;
  svg.setAttribute('viewBox', `${x0} ${y0} ${x1 - x0} ${y1 - y0}`);
  svg.innerHTML = '';
  for (const [ax, ay, bx, by, kind] of m.lines) {
    el('line', { x1: ax, y1: ay, x2: bx, y2: by, class: `cv ${kind}` }, svg);
  }
  for (const [cx, cy] of m.nodes) if (cx < x1 && cy < y1) el('circle', { cx, cy, r: 8, class: 'cv-node' }, svg);
  if (m.station) el('rect', { x: m.station[0] - 8, y: m.station[1] - 8, width: 16, height: 16, class: 'cv-station' }, svg);
}
