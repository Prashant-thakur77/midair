import { boot, gsap, reduced } from './shell';
import { drawLadder } from './parts';
import site from '../data/site.json';

const NS = 'http://www.w3.org/2000/svg';
function el<K extends keyof SVGElementTagNameMap>(tag: K, a: Record<string, string | number>, p: Element, text?: string) {
  const e = document.createElementNS(NS, tag);
  for (const k in a) e.setAttribute(k, String(a[k]));
  if (text) e.textContent = text;
  p.appendChild(e);
  return e;
}
const CHECK = (s: string) => site.lockout.checks.find((c) => c.check.startsWith(s))?.check;

// ---- the gate ----
type Req = { who: string; ask: string; row: number; pass: 'breaker' | 'lockoutd' | 'gate' | 'policy'; say: string; check?: string };
const REQS: Req[] = [
  { who: 'feederd', ask: 'TRIP', row: 0, pass: 'breaker', check: CHECK('fault: feederd trips'), say: `Accepted. The lock is synced to disk, the trip message goes out and the hardwired line drops.` },
  { who: 'crewd · crew', ask: 'TRIP', row: 1, pass: 'gate', check: CHECK('refuse: trip from a crew'), say: `Refused at the gate. A screen can ask to close; it can never trip or force anything.` },
  { who: 'crewd · crew', ask: 'CLOSE', row: 1, pass: 'lockoutd', check: CHECK('close: two crew but no breaker IED'), say: 'Held by lockoutd. A close needs two different crew members, a relay that is not blind, a healthy breaker IED, then a line check that passes.' },
  { who: 'crewd · observer', ask: 'CLOSE', row: 2, pass: 'gate', check: CHECK('refuse: close from an observer'), say: `Refused at the gate. The role is read from the kernel, not from the request.` },
  { who: 'linecheck', ask: 'PROBE', row: 3, pass: 'gate', check: CHECK('refuse: probe energise from linecheck'), say: `Refused at the gate. The line check may only energise when lockoutd asked for a test.` },
  { who: 'labeller', ask: 'OPEN', row: 4, pass: 'policy', say: 'Refused before it starts. The labeller\'s security type may not open /dev/breaker at all, and it has no connection to lockoutd.' },
];
const callers = ['feederd', 'crewd · crew', 'crewd · observer', 'linecheck', 'labeller'];
const art = document.querySelector<SVGSVGElement>('[data-gate-art]')!;
const out = document.querySelector<HTMLElement>('[data-gate-out]')!;
const acts = document.querySelector<HTMLElement>('.gate-acts')!;
const W = 760, H = 300, rowY = (i: number) => 40 + i * 52, GX = 330, LX = 470, BX = 640;
art.setAttribute('viewBox', `0 0 ${W} ${H}`);
callers.forEach((c, i) => {
  const y = rowY(i);
  el('rect', { x: 10, y: y - 16, width: 170, height: 32, class: 'box' }, art);
  el('text', { x: 22, y: y + 5 }, art, c);
  el('line', { x1: 180, y1: y, x2: GX, y2: 150, class: i === 4 ? 'wire cut' : 'wire' }, art);
});
el('rect', { x: GX, y: 30, width: 34, height: 240, class: 'gate-door' }, art);
el('text', { x: GX + 17, y: 22, 'text-anchor': 'middle', class: 'q' }, art, '/dev/breaker/F1');
el('text', { x: GX + 17, y: 290, 'text-anchor': 'middle', class: 'q' }, art, 'secpol + role');
el('line', { x1: GX + 34, y1: 150, x2: LX, y2: 150, class: 'wire' }, art);
el('rect', { x: LX, y: 120, width: 110, height: 60, class: 'box strong' }, art);
el('text', { x: LX + 55, y: 146, 'text-anchor': 'middle' }, art, 'lockoutd');
el('text', { x: LX + 55, y: 166, 'text-anchor': 'middle', class: 'q' }, art, 'lock file');
el('line', { x1: LX + 110, y1: 150, x2: BX, y2: 150, class: 'wire' }, art);
el('rect', { x: BX, y: 118, width: 64, height: 64, class: 'box' }, art);
el('text', { x: BX + 32, y: 156, 'text-anchor': 'middle', class: 'big' }, art, '52');
const pkt = el('rect', { x: -6, y: -6, width: 12, height: 12, class: 'pkt', opacity: 0 }, art);
const stop = el('g', { opacity: 0, class: 'stop' }, art);
el('path', { d: 'M-9 -9 L9 9 M9 -9 L-9 9' }, stop);

let tl: gsap.core.Timeline | null = null;
function send(r: Req, btn: HTMLButtonElement) {
  acts.querySelectorAll('button').forEach((b) => b.setAttribute('aria-pressed', String(b === btn)));
  out.innerHTML = `${r.say}${r.check ? `<span class="chk">✓ check: ${r.check}</span>` : ''}`;
  out.className = `gate-out ${r.pass === 'breaker' ? 'ok' : r.pass === 'lockoutd' ? 'hold' : 'no'}`;
  tl?.kill();
  const y0 = rowY(r.row);
  pkt.setAttribute('class', `pkt ${r.pass === 'breaker' ? 'ok' : r.pass === 'lockoutd' ? 'hold' : 'no'}`);
  const end = r.pass === 'policy' ? { x: 180, y: y0 } : r.pass === 'gate' ? { x: GX, y: 150 } : r.pass === 'lockoutd' ? { x: LX + 55, y: 150 } : { x: BX + 32, y: 150 };
  if (reduced) {
    gsap.set(pkt, { attr: { x: end.x - 6, y: end.y - 6 }, opacity: 1 });
    gsap.set(stop, { attr: { transform: `translate(${end.x - 14},${end.y})` }, opacity: r.pass === 'gate' || r.pass === 'policy' ? 1 : 0 });
    return;
  }
  tl = gsap.timeline();
  gsap.set(stop, { opacity: 0 });
  tl.set(pkt, { attr: { x: 174, y: y0 - 6 }, opacity: 1 });
  if (r.pass !== 'policy') tl.to(pkt, { attr: { x: GX - 6, y: 144 }, duration: 0.32, ease: 'power1.in' });
  if (r.pass === 'lockoutd' || r.pass === 'breaker') tl.to(pkt, { attr: { x: LX + 49 }, duration: 0.18, ease: 'none' });
  if (r.pass === 'breaker') tl.to(pkt, { attr: { x: BX + 26 }, duration: 0.14, ease: 'none' });
  if (r.pass === 'gate' || r.pass === 'policy')
    tl.set(stop, { attr: { transform: `translate(${end.x - 14},${end.y})` }, opacity: 1 }).to(pkt, { opacity: 0, duration: 0.09 });
}
REQS.forEach((r) => {
  const b = document.createElement('button');
  b.type = 'button';
  b.innerHTML = `<span>${r.who}</span><span class="mono">${r.ask}</span>`;
  b.addEventListener('click', () => send(r, b));
  acts.appendChild(b);
});

// ---- priorities and cores ----
drawLadder(document.querySelector<SVGSVGElement>('[data-ladder]')!);
const cores = document.querySelector<HTMLElement>('[data-cores]')!;
for (let c = 0; c <= 3; c++) {
  const box = document.createElement('div');
  const on = site.processes.filter((p) => (p.cores === '0' ? c === 0 : c >= 1));
  box.className = `core ${c === 0 ? 'svc' : ''}`;
  box.innerHTML = `<span class="label">core ${c} · ${c === 0 ? 'services' : 'protection'}</span>` + on.map((p) => `<span class="p"><span>${p.name}</span><span>${p.prio}</span></span>`).join('');
  cores.appendChild(box);
}

// ---- if it dies ----
const DOES: Record<string, [string, string]> = {
  lockoutd: ['/dev/breaker, the lock file, the trip message and the hardwired trip line, the close rules', 'SLM restarts it. Every trip output is asserted at boot before the lock file is read; a feeder with no valid record starts locked. A trip decided meanwhile waits in feederd and is resent.'],
  samplerd: ['raw Ethernet receive with a kernel filter, sample decode, one ring per feeder', 'Every feeder goes blind until SLM restarts it.'],
  feederd: ['phasors, overcurrent, the break detector, trip requests; one per feeder', 'Only that feeder goes blind. lockoutd sees the connection drop, marks it BLIND, refuses closes, and in fire season trips it.'],
  edged: ['far-end node set-up and how fresh each node\'s report is', 'The detector keeps its last far-end set-up.'],
  linecheck: ['the test before a close, only when lockoutd asks', 'No close is possible: it fails safe.'],
  recorder: ['eight seconds of history per feeder; a record of every trip', 'No new records. Protection is not affected.'],
  crewd: ['the control-room screen and crew close requests', 'The screen goes dark. Protection is not affected.'],
  labeller: ['an on-device model that labels the event and the likely span for the crew', 'No labels. Protection is not affected.'],
};
const tb = document.querySelector<HTMLElement>('[data-procs]')!;
for (const p of site.processes) {
  const tr = document.createElement('tr');
  if (p.name === 'lockoutd') tr.className = 'us';
  const [does, dies] = DOES[p.name] ?? ['', ''];
  tr.innerHTML = `<td class="mono">${p.name}</td><td class="n">${p.prio}</td><td>${does}</td><td>${dies}</td>`;
  tb.appendChild(tr);
}

// ---- where QNX does the work ----
const api = document.querySelector<HTMLElement>('[data-api]')!;
for (const g of site.where_qnx) {
  const sec = document.createElement('div');
  sec.className = 'api-g';
  sec.innerHTML = `<h3>${g.group} <span class="label">${g.rows.length}</span></h3>` +
    g.rows.map((r) => `<div class="api"><code>${r.api}</code><span>${r.for}</span><span class="w">${r.where.join('<br>')}</span></div>`).join('');
  api.appendChild(sec);
}

boot();
