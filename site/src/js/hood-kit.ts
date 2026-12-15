// Under-the-hood pieces: the gate every breaker command passes, and the process tables. Mounted by
// the Under the hood page and by the workspace app.
import { gsap, reduced } from './shell';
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
export function mountGate() {
if (!document.querySelector('[data-gate]')) return;
// a test name in plain words: "refuse: trip from a crew connection" -> "Trip from a crew connection → refused"
const plain = (c: string) => {
  let t = c.replace(/^refusal \d+: /, '').replace(/ -> /g, ' → ');
  const m = /^(refuse|close|fault): (.*)$/.exec(t);
  if (m) t = m[1] === 'refuse' ? `${m[2]} → refused` : m[2];
  return t.charAt(0).toUpperCase() + t.slice(1);
};
const POLICY = (s: string) => site.policy.checks.find((c) => c.check.startsWith(s))?.check;
type Req = { who: string; ask: string; row: number; pass: 'breaker' | 'lockoutd' | 'gate' | 'policy'; say: string; check?: string; static?: boolean };
const REQS: Req[] = [
  { who: 'feederd', ask: 'TRIP', row: 0, pass: 'breaker', check: CHECK('fault: feederd trips'), say: `Accepted. The lock is synced to disk, the trip message goes out and the hardwired line drops.` },
  { who: 'crewd · crew', ask: 'TRIP', row: 1, pass: 'gate', check: CHECK('refuse: trip from a crew'), say: `Refused at the gate. A screen can ask to close; it can never trip or force anything.` },
  { who: 'crewd · crew', ask: 'CLOSE', row: 1, pass: 'lockoutd', check: CHECK('close: two crew but no breaker IED'), say: 'Held by lockoutd. Two crew members have agreed, but no healthy breaker IED has reported, so the close is refused and no line check is asked for. A close needs two different crew members, a relay that is not blind, a healthy breaker IED, then a line check that passes.' },
  { who: 'crewd · observer', ask: 'CLOSE', row: 2, pass: 'gate', check: CHECK('refuse: close from an observer'), say: `Refused at the gate. The role is read from the kernel, not from the request.` },
  { who: 'linecheck', ask: 'PROBE', row: 3, pass: 'gate', check: CHECK('refuse: probe energise from linecheck'), say: `Refused at the gate. The line check may only energise when lockoutd asked for a test.` },
  { who: 'labeller', ask: 'OPEN', row: 4, pass: 'policy', static: true, check: POLICY('refusal 1: labeller'), say: 'Refused before it starts. The labeller\'s security type may not open /dev/breaker at all, and it has no connection to lockoutd.' },
];
const callers = ['feederd', 'crewd · crew', 'crewd · observer', 'linecheck', 'labeller'];
const art = document.querySelector<SVGSVGElement>('[data-gate-art]')!;
const out = document.querySelector<HTMLElement>('[data-gate-out]')!;
const acts = document.querySelector<HTMLElement>('.gate-acts')!;
// Two drawings of the same gate: wide, and a compact one for phones drawn at true size (one unit = one pixel).
const compact = (art.parentElement?.clientWidth || 760) < 600;
// The compact drawing takes the width it is given (at least 300) and spreads any extra between the parts.
const W = compact ? Math.max(300, Math.floor(art.getBoundingClientRect().width)) : 760, H = 300, rowY = (i: number) => 40 + i * 52;
const extra = compact ? W - 300 : 0;
const CW = compact ? 124 : 170, GW = compact ? 18 : 34, LW = compact ? 76 : 110, BW = compact ? 38 : 64;
const GX = compact ? 148 + extra * 0.5 : 330, LX = compact ? GX + GW + 8 + extra * 0.25 : 470, BX = compact ? LX + LW + 8 + extra * 0.25 : 640;
art.classList.toggle('compact', compact);
art.setAttribute('viewBox', `0 0 ${W} ${H}`);
const callerWires: SVGLineElement[] = [];
callers.forEach((c, i) => {
  const y = rowY(i);
  el('rect', { x: 4, y: y - 16, width: CW, height: 32, class: 'box' }, art);
  el('text', { x: 12, y: y + 5 }, art, c);
  callerWires.push(el('line', { x1: CW + 4, y1: y, x2: GX, y2: 150, class: i === 4 ? 'wire cut' : 'wire' }, art) as SVGLineElement);
});
el('rect', { x: GX, y: 30, width: GW, height: 240, class: 'gate-door' }, art);
el('text', { x: compact ? GX : GX + GW / 2, y: 20, 'text-anchor': compact ? 'start' : 'middle', class: 'q' }, art, '/dev/breaker/F1');
el('text', { x: compact ? GX : GX + GW / 2, y: 290, 'text-anchor': compact ? 'start' : 'middle', class: 'q' }, art, 'secpol + role');
el('line', { x1: GX + GW, y1: 150, x2: LX, y2: 150, class: 'wire' }, art);
el('rect', { x: LX, y: 120, width: LW, height: 60, class: 'box strong' }, art);
el('text', { x: LX + LW / 2, y: 146, 'text-anchor': 'middle' }, art, 'lockoutd');
el('text', { x: LX + LW / 2, y: 166, 'text-anchor': 'middle', class: 'q' }, art, 'lock file');
el('line', { x1: LX + LW, y1: 150, x2: BX, y2: 150, class: 'wire' }, art);
el('rect', { x: BX, y: 118, width: BW, height: 64, class: 'box' }, art);
el('text', { x: BX + BW / 2, y: 158, 'text-anchor': 'middle', class: 'big' }, art, '52');
const pkt = el('rect', { x: -6, y: -6, width: 12, height: 12, class: 'pkt', opacity: 0 }, art);
const stop = el('g', { opacity: 0, class: 'stop' }, art);
el('path', { d: 'M-9 -9 L9 9 M9 -9 L-9 9' }, stop);

let tl: gsap.core.Timeline | null = null;
function send(r: Req, btn: HTMLButtonElement) {
  acts.querySelectorAll('button').forEach((b) => b.setAttribute('aria-pressed', String(b === btn)));
  out.innerHTML = `${r.say}${r.check ? `<span class="chk">✓ ${r.static ? 'static check of the policy file' : 'tested'}: ${plain(r.check)}</span>` : ''}`;
  out.className = `gate-out ${r.pass === 'breaker' ? 'ok' : r.pass === 'lockoutd' ? 'hold' : 'no'}`;
  tl?.kill();
  const y0 = rowY(r.row);
  // the caller's own wire lights, so a refusal is read against who asked
  callerWires.forEach((w, i) => w.classList.toggle('lit', i === r.row));
  // a refusal at the gate stops on that caller's wire, just short of the door
  const atGate = { x: CW + 4 + (GX - CW - 4) * 0.82, y: y0 + (150 - y0) * 0.82 };
  pkt.setAttribute('class', `pkt ${r.pass === 'breaker' ? 'ok' : r.pass === 'lockoutd' ? 'hold' : 'no'}`);
  const end = r.pass === 'policy' ? { x: CW + 4, y: y0 } : r.pass === 'gate' ? atGate : r.pass === 'lockoutd' ? { x: LX - 9, y: 150 } : { x: BX - 9, y: 150 }; // stops at the box's edge, never on its label
  if (reduced) {
    gsap.set(pkt, { attr: { x: end.x - 6, y: end.y - 6 }, opacity: 1 });
    gsap.set(stop, { attr: { transform: `translate(${end.x - 14},${end.y})` }, opacity: r.pass === 'gate' || r.pass === 'policy' ? 1 : 0 });
    return;
  }
  tl = gsap.timeline();
  gsap.set(stop, { opacity: 0 });
  tl.set(pkt, { attr: { x: CW - 2, y: y0 - 6 }, opacity: 1 });
  if (r.pass === 'gate') tl.to(pkt, { attr: { x: atGate.x - 6, y: atGate.y - 6 }, duration: 0.3, ease: 'power1.in' });
  else if (r.pass !== 'policy') tl.to(pkt, { attr: { x: GX - 6, y: 144 }, duration: 0.32, ease: 'power1.in' });
  if (r.pass === 'lockoutd') tl.to(pkt, { attr: { x: LX - 15 }, duration: 0.12, ease: 'none' });
  if (r.pass === 'breaker') tl.to(pkt, { attr: { x: BX - 15 }, duration: 0.3, ease: 'none' });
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

}

// ---- priorities, cores, what each process does, where QNX does the work ----
export function mountHoodTables() {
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

}
