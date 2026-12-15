// How it works: a one-line diagram whose parts light up as the steps scroll past.
import { boot, gsap, reduced } from './shell';
import { mountMotif } from './motif';

boot();
mountMotif();

const NS = 'http://www.w3.org/2000/svg';
function el<K extends keyof SVGElementTagNameMap>(tag: K, attrs: Record<string, string | number>, parent: Element, text?: string) {
  const e = document.createElementNS(NS, tag);
  for (const k in attrs) e.setAttribute(k, String(attrs[k]));
  if (text) e.textContent = text;
  parent.appendChild(e);
  return e;
}

const svg = document.querySelector<SVGSVGElement>('[data-ol]');
const label = document.querySelector<HTMLElement>('[data-step-label]');
if (svg) {
  // station (left), feeder along the top, far-end node (right), crew screen (bottom)
  const g = el('g', {}, svg);
  // process bus box and relay processes
  el('rect', { x: 20, y: 150, width: 300, height: 300, class: 'ink fill' }, g);
  el('text', { x: 30, y: 168, class: 'q' }, g, 'STATION · RELAY (QNX 8.0)');
  const procs: [string, number, number, string][] = [
    ['samplerd 52', 40, 190, '2'], ['edged 46', 180, 190, '3'], ['feederd 50', 40, 260, '4'], ['lockoutd 54', 180, 260, '5,6,8'],
    ['recorder 20', 26, 380, '7'], ['labeller 8', 123, 380, '7'], ['crewd 12', 220, 380, '7,8'], ['linecheck 40', 40, 320, '8'],
  ];
  for (const [name, x, y, s] of procs) {
    const w = name.startsWith('recorder') || name.startsWith('labeller') || name.startsWith('crewd') ? 94 : 124;
    const b = el('g', { 'data-s': s }, g);
    el('rect', { x, y, width: w, height: 36, class: 'ink fill box' }, b);
    el('text', { x: x + 8, y: y + 22 }, b, name);
  }
  el('line', { x1: 20, y1: 362, x2: 320, y2: 362, class: 'hair', 'stroke-dasharray': '4 3' }, g);
  el('text', { x: 30, y: 440, class: 'q' }, g, 'cores 1-3 above · core 0 below');
  // breaker and bus
  el('line', { x1: 380, y1: 60, x2: 380, y2: 150, class: 'ink' }, g);
  el('rect', { x: 340, y: 20, width: 80, height: 10, class: 'ink', fill: 'currentColor' }, g);
  el('text', { x: 430, y: 30, class: 'q' }, g, 'station bus');
  const bkr = el('rect', { x: 365, y: 80, width: 30, height: 30, class: 'ink bkr-closed', 'data-bkr': '1' }, g);
  el('text', { x: 358, y: 78, 'text-anchor': 'end' }, g, '52 · F1');
  el('path', { d: 'M318,278 L365,100', class: 'hair', 'data-s': '5,6' }, g);
  const pkt = el('rect', { x: 0, y: 0, width: 10, height: 6, class: 'pkt', opacity: 0 }, g);
  // feeder: from the breaker out along the top to the far end, with poles and the break
  el('path', { d: 'M395,95 L700,95', class: 'ink', 'data-feeder': '1' }, g);
  for (const x of [450, 520, 590, 660]) el('line', { x1: x, y1: 95, x2: x, y2: 135, class: 'hair' }, g);
  el('text', { x: 548, y: 155, class: 'q' }, g, 'span 11–12');
  const brk = el('g', { 'data-s': '1,6', opacity: 0.25 }, g);
  el('path', { d: 'M548,85 l12,20 M560,85 l-12,20', class: 'ink hl' }, brk);
  // far-end node beyond the break
  const fe = el('g', { 'data-s': '3', 'data-p': '3' }, g);
  el('circle', { cx: 690, cy: 200, r: 18, class: 'ink fill' }, fe);
  el('line', { x1: 690, y1: 95, x2: 690, y2: 182, class: 'hair' }, fe);
  el('text', { x: 708, y: 240, 'text-anchor': 'end' }, fe, 'far-end node');
  el('text', { x: 708, y: 256, 'text-anchor': 'end', class: 'q' }, fe, 'sees – B C');
  el('path', { d: 'M672,205 C560,240 400,210 304,206', class: 'hair', 'stroke-dasharray': '3 4', 'data-s': '3' }, g);
  // samples arrow from the station box
  el('path', { d: 'M380,140 C380,182 160,170 102,188', class: 'hair', 'stroke-dasharray': '3 4', 'data-s': '2' }, g);
  // crew screen
  const crew = el('g', { 'data-s': '7,8' }, g);
  el('rect', { x: 420, y: 340, width: 270, height: 150, class: 'ink fill' }, crew);
  el('text', { x: 432, y: 360, class: 'q' }, crew, 'CONTROL ROOM');
  el('text', { x: 432, y: 392 }, crew, 'F1  LOCKED · tagged');
  el('text', { x: 432, y: 414 }, crew, 'close: 2 crew + line check');
  el('text', { x: 432, y: 436, class: 'q' }, crew, 'ticket: span 11–12 (advice)');
  el('path', { d: 'M304,398 L420,410', class: 'hair', 'data-s': '7,8' }, g);

  const parts = svg.querySelectorAll<SVGElement>('[data-s]');
  // On a phone the drawing is shown at true size and the view moves to the part each step is about.
  const full = { x: 0, y: 0, w: 720, h: 520 };
  const vb = { ...full };
  const applyVb = () => svg.setAttribute('viewBox', `${vb.x} ${vb.y} ${vb.w} ${vb.h}`);
  const focus = (n: number) => {
    const cw = svg.clientWidth, ch = svg.clientHeight;
    let to = full;
    if (cw && cw < 600) {
      const lit = Array.from(parts).filter((p) => (p.dataset.s || '').split(',').includes(String(n)));
      if (n === 1 || n === 6) lit.push(brk as unknown as SVGElement, bkr as unknown as SVGElement);
      let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
      lit.forEach((p) => { const b = (p as unknown as SVGGraphicsElement).getBBox(); x0 = Math.min(x0, b.x); y0 = Math.min(y0, b.y); x1 = Math.max(x1, b.x + b.width); y1 = Math.max(y1, b.y + b.height); });
      // never shrink text below 12px (13px drawn at 0.93); when the lit parts are wider than the view, show their start whole
      const k = Math.min(1, Math.max(0.93, Math.min(cw / (x1 - x0 + 40), ch / (y1 - y0 + 40))));
      const w = cw / k, h = ch / k;
      // too wide to show whole: centre on the step's own part (the first lit one) rather than cut a box in half at the edge
      const prim = lit.find((p) => (p.dataset.p || '').split(',').includes(String(n))) || lit[0];
      const pb = prim ? (prim as unknown as SVGGraphicsElement).getBBox() : { x: x0, y: y0, width: 0, height: 0 };
      const mx = x1 - x0 + 40 <= w ? (x0 + x1) / 2 : pb.x + pb.width / 2, my = y1 - y0 + 40 <= h ? (y0 + y1) / 2 : pb.y + pb.height / 2;
      let cx = Math.min(Math.max(mx, w / 2), 720 - w / 2);
      const cy = Math.min(Math.max(my, h / 2), 520 - h / 2); // starting point for the vertical search below
      // slide the view so its side edges fall between boxes and labels, never through one
      const solid = Array.from(svg.querySelectorAll<SVGGraphicsElement>('rect.box, text')).map((e) => e.getBBox()).filter((b) => b.width > 0 && b.width < w - 8);
      const cuts = (x: number) => solid.reduce((n, b) => n + ((b.x < x - w / 2 && b.x + b.width > x - w / 2) || (b.x < x + w / 2 && b.x + b.width > x + w / 2) ? 1 : 0), 0);
      let best = cx, bestCost = 1e9;
      for (let x = w / 2; x <= 720 - w / 2 + 0.1; x += 4) {
        const hides = pb.x < x - w / 2 || pb.x + pb.width > x + w / 2 ? 1e6 : 0; // the step's own part stays whole
        const cost = hides + cuts(x) * 1000 + Math.abs(x - cx);
        if (cost < bestCost) { bestCost = cost; best = x; }
      }
      cx = best;
      // the same for the top and bottom edges
      const solidY = Array.from(svg.querySelectorAll<SVGGraphicsElement>('rect.box, text')).map((e) => e.getBBox()).filter((b) => b.height > 0 && b.height < h - 8 && b.x + b.width > cx - w / 2 && b.x < cx + w / 2);
      const cutsY = (y: number) => solidY.reduce((n, b) => n + ((b.y < y - h / 2 && b.y + b.height > y - h / 2) || (b.y < y + h / 2 && b.y + b.height > y + h / 2) ? 1 : 0), 0);
      let bestY = cy, costY = 1e9;
      for (let y = h / 2; y <= 520 - h / 2 + 0.1; y += 4) {
        const hides = pb.y < y - h / 2 || pb.y + pb.height > y + h / 2 ? 1e6 : 0;
        const cost = hides + cutsY(y) * 1000 + Math.abs(y - cy);
        if (cost < costY) { costY = cost; bestY = y; }
      }
      to = { x: cx - w / 2, y: bestY - h / 2, w, h };
    }
    if (reduced) { Object.assign(vb, to); applyVb(); } else gsap.to(vb, { ...to, duration: 0.6, ease: 'power2.inOut', onUpdate: applyVb });
  };
  const set = (n: number) => {
    if (label) label.textContent = `Step ${n} of 8`;
    parts.forEach((p) => {
      const on = (p.dataset.s || '').split(',').includes(String(n));
      p.style.opacity = on ? '1' : '0.42';
      if (p.querySelector('rect.box')) p.classList.toggle('on', on);
      if (p.tagName === 'path') p.classList.toggle('hl', on);
    });
    brk.setAttribute('opacity', n >= 1 ? '1' : '0.25');
    bkr.setAttribute('class', `ink ${n >= 6 && n < 9 ? 'bkr-open' : 'bkr-closed'}`);
    svg.querySelector('[data-feeder]')?.setAttribute('class', n >= 6 ? 'hair' : 'ink');
    focus(n);
    if (n === 5 && !reduced) {
      gsap.killTweensOf(pkt);
      const path = svg.querySelector<SVGPathElement>('path[d="M318,278 L365,100"]')!;
      const L = path.getTotalLength(); const o = { t: 0 };
      gsap.to(o, { t: 1, duration: 0.6, repeat: 2, ease: 'power2.in', onUpdate: () => { const pt = path.getPointAtLength(o.t * L); pkt.setAttribute('x', String(pt.x - 5)); pkt.setAttribute('y', String(pt.y - 3)); pkt.setAttribute('opacity', '1'); }, onComplete: () => pkt.setAttribute('opacity', '0') });
    }
  };
  set(1);
  const steps = document.querySelectorAll<HTMLElement>('[data-step]');
  const io = new IntersectionObserver((es) => {
    es.forEach((e) => {
      if (!e.isIntersecting) return;
      steps.forEach((s) => s.classList.toggle('on', s === e.target));
      set(Number((e.target as HTMLElement).dataset.step));
    });
  // on a phone the diagram is pinned over the top of the screen, so the step being read is the one just below it
  }, { rootMargin: matchMedia('(max-width: 900px)').matches ? '-58% 0px -36% 0px' : '-45% 0px -45% 0px' });
  steps.forEach((s) => io.observe(s));
  steps[0]?.classList.add('on');
}
