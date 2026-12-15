// Crash-test pieces: the fault picker and the lockout you can try to talk past. Mounted by the
// Crash test page and by the workspace app.
import { gsap, reduced, setStatus, EASE_TRIP } from './shell';
import { fillDots } from './parts';
import site from '../data/site.json';
import claims from '../data/claims.json';


type Side = { dead: number; trials: number; wrong_closes: number };
const C = claims as Record<string, string>;
const FAULTS: [string, string, string][] = [
  ['hmi_crash', 'Screen crashes', 'The control-room screen server dereferences a null pointer. In one process, that takes the relay down with it.'],
  ['feederd_kill', 'Relay process killed', 'The feeder relay process is killed outright and restarted by the supervisor.'],
  ['samplerd_kill', 'Sample receiver killed', 'The process that reads the station measurements off the wire is killed and restarted.'],
  ['lockoutd_kill', 'Lockout keeper killed', 'The only process allowed to open or close the breaker is killed and restarted.'],
  ['recorder_stall', 'Recorder disk stalls', 'The event recorder\'s storage stops answering for five seconds.'],
  ['labeller_spin', 'Labeller spins', 'The fault labeller, advice for the crew only, falls into an infinite loop.'],
  ['goose_flood', 'Network flood', 'The station network is flooded with trip-message frames for three seconds.'],
  ['power_cut', 'Power pulled', 'Power is pulled while the feeder is locked, then restored.'],
  ['farend_unplug', 'Far-end node unplugged', 'The node that would see the break goes silent. A coverage trial: both builds see the same thing.'],
  ['none', 'No fault (control)', 'Nothing is broken. Both builds should catch every break, and do.'],
];

// ---- fault picker ----
export function mountFaults() {
if (!document.querySelector('[data-picker]')) return;
const picker = document.querySelector<HTMLElement>('[data-picker]')!;
const panel = document.querySelector<HTMLElement>('[data-panel]')!;
const pairs = panel.querySelector<HTMLElement>('[data-pairs]')!;
const q = (k: string) => panel.querySelector<HTMLElement>(`[data-f-${k}]`)!;
function pick(key: string) {
  const f = (site.faults as Record<string, { isolated: Side; monolith: Side }>)[key];
  const meta = FAULTS.find((x) => x[0] === key)!;
  picker.querySelectorAll('button').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.k === key)));
  pairs.dataset.a = C[`faults.${key}.isolated.dead`];
  pairs.dataset.b = C[`faults.${key}.monolith.dead`];
  q('name').textContent = meta[1];
  q('what').textContent = meta[2];
  q('a').textContent = pairs.dataset.a;
  q('b').textContent = pairs.dataset.b;
  q('bi').textContent = C[`faults.${key}.isolated.blind_max_ms`];
  q('bm').textContent = C[`faults.${key}.monolith.blind_max_ms`];
  q('wc').textContent = `${f.isolated.wrong_closes} · ${f.monolith.wrong_closes}`;
  fillDots(pairs);
  if (!reduced) gsap.from(pairs.querySelectorAll('.dots i'), { scale: 0, duration: 0.09, stagger: 0.004, ease: EASE_TRIP });
}
FAULTS.forEach(([k, label]) => {
  const b = document.createElement('button');
  b.type = 'button';
  b.dataset.k = k;
  b.textContent = label;
  b.addEventListener('click', () => pick(k));
  picker.appendChild(b);
});
pick('hmi_crash');
}

// ---- lockout checks list ----
export function mountTag() {
const list = document.querySelector<HTMLElement>('[data-checks]');
if (list) for (const c of site.lockout.checks) {
  const li = document.createElement('li');
  if (!c.pass) li.className = 'f';
  li.textContent = c.check;
  list.appendChild(li);
}

// ---- hang the tag ----
const NS = 'http://www.w3.org/2000/svg';
function el<K extends keyof SVGElementTagNameMap>(tag: K, a: Record<string, string | number>, p: Element, text?: string) {
  const e = document.createElementNS(NS, tag);
  for (const k in a) e.setAttribute(k, String(a[k]));
  if (text) e.textContent = text;
  p.appendChild(e);
  return e;
}
const svg = document.querySelector<SVGSVGElement>('[data-tp]')!;
const logBox = document.querySelector<HTMLElement>('[data-log]')!;
const CHECK = (s: string) => site.lockout.checks.find((c) => c.check.startsWith(s))?.check ?? s;
const LOCK_PRIO = site.processes.find((p) => p.name === 'lockoutd')?.prio;
const PROC_LABEL = `lockoutd · priority ${LOCK_PRIO}`;

// breaker cabinet
const cab = el('g', {}, svg);
el('rect', { x: 40, y: 40, width: 220, height: 340, class: 'ink fill' }, cab);
el('rect', { x: 56, y: 56, width: 188, height: 112, class: 'hair' }, cab);
el('text', { x: 66, y: 80 }, cab, 'BREAKER 52 · F1');
const bkState = el('text', { x: 66, y: 112, class: 'tt', style: 'fill:var(--ink)' }, cab, 'OPEN');
const lockTxt = el('text', { x: 66, y: 136, style: 'fill:var(--enamel)' }, cab, 'LOCKED');
const cause = el('text', { x: 66, y: 156 }, cab, 'cause: break');
el('circle', { cx: 150, cy: 222, r: 36, class: 'ink fill' }, cab);
el('text', { x: 96, y: 228, 'text-anchor': 'middle' }, cab, 'O');
el('text', { x: 204, y: 228, 'text-anchor': 'middle' }, cab, 'I');
const handle = el('g', { transform: 'rotate(-40 150 222)' }, cab);
el('rect', { x: 145, y: 176, width: 10, height: 50, style: 'fill:var(--ink)' }, handle);

// the tag, hanging from the handle hub
const tag = el('g', {}, svg);
el('path', { d: 'M150 222 V 262', class: 'hair' }, tag);
el('path', { d: 'M96 262 h 108 v 140 h -108 z', class: 'ink fill' }, tag);
el('circle', { cx: 150, cy: 274, r: 5, class: 'hair' }, tag);
el('rect', { x: 96, y: 286, width: 108, height: 34, class: 'band' }, tag);
el('text', { x: 150, y: 312, class: 'tt', style: 'font-size:24px', 'text-anchor': 'middle' }, tag, 'DANGER');
el('text', { x: 106, y: 342 }, tag, 'DO NOT');
el('text', { x: 106, y: 358 }, tag, 'CLOSE');
el('text', { x: 106, y: 388 }, tag, 'F1 LOCKED');

// lockoutd + the two-copy lock file
const proc = el('g', { class: 'proc' }, svg);
el('rect', { x: 320, y: 70, width: 180, height: 48 }, proc);
const procT = el('text', { x: 334, y: 99 }, proc, PROC_LABEL);
el('line', { x1: 260, y1: 94, x2: 320, y2: 94, class: 'hair', 'stroke-dasharray': '3 3' }, svg);
const fileA = el('g', { class: 'proc' }, svg);
el('rect', { x: 320, y: 160, width: 74, height: 40 }, fileA);
el('text', { x: 332, y: 185 }, fileA, 'copy A');
const fileB = el('g', { class: 'proc' }, svg);
el('rect', { x: 406, y: 160, width: 74, height: 40 }, fileB);
el('text', { x: 418, y: 185 }, fileB, 'copy B');
el('line', { x1: 400, y1: 118, x2: 400, y2: 160, class: 'hair' }, svg);
el('text', { x: 320, y: 226, class: 'q' }, svg, 'lock file, synced first');
// line check probe
const probe = el('path', { d: 'M260 300 H 480', class: 'ink', 'stroke-dasharray': '4 4', opacity: 0.35 }, svg);
el('text', { x: 320, y: 290, class: 'q' }, svg, 'line check');
const power = el('rect', { x: 0, y: 0, width: 520, height: 420, style: 'fill:var(--ink)', opacity: 0, 'pointer-events': 'none' }, svg);

let locked = true;
let closeTries = 0;
let busy = false;
function log(text: string, ok = true) {
  const p = document.createElement('p');
  p.className = ok ? '' : 'no';
  // check names are quoted from the evidence; shown with a real arrow, and without saying "refuse" twice
  const t = text.replace(/ -> /g, ' → ').replace(/^refuse: /, '');
  p.textContent = (ok ? '✓ ' : '✕ refused · ') + t;
  logBox.prepend(p);
  while (logBox.children.length > 4) logBox.lastElementChild!.remove();
}
const wait = (ms: number) => new Promise((r) => setTimeout(r, reduced ? Math.min(ms, 120) : ms));
function setLocked(on: boolean, why = 'break') {
  locked = on;
  cause.textContent = on ? `cause: ${why}` : '';
  lockTxt.textContent = on ? 'LOCKED' : 'IN SERVICE';
  lockTxt.setAttribute('style', on ? 'fill:var(--enamel)' : 'fill:var(--ink)');
  bkState.textContent = on ? 'OPEN' : 'CLOSED';
  handle.setAttribute('transform', on ? 'rotate(-40 150 222)' : 'rotate(40 150 222)');
  setStatus(on ? 'locked' : 'closed');
}
function hang() {
  // the tag drops onto the handle and stops hard: gravity, no bounce
  tag.style.opacity = '1';
  if (reduced) return;
  gsap.fromTo(tag, { y: -260 }, { y: 0, duration: 0.42, ease: 'power2.in' });
}
function shake() {
  if (reduced) return;
  tag.animate([{ transform: 'translateX(0)' }, { transform: 'translateX(-6px)' }, { transform: 'translateX(6px)' }, { transform: 'translateX(-3px)' }, { transform: 'translateX(0)' }], { duration: 260, easing: 'linear' });
}

const repairBtn = document.querySelector<HTMLButtonElement>('[data-act="repair"]')!;
const acts: Record<string, () => Promise<void>> = {
  async kill() {
    proc.classList.add('dead'); procT.textContent = 'lockoutd · killed';
    await wait(700);
    proc.classList.remove('dead'); procT.textContent = 'lockoutd · restarted';
    log(CHECK('lockoutd killed -9 and restarted'));
    await wait(900); procT.textContent = PROC_LABEL;
  },
  async corrupt() {
    fileA.classList.add('dead'); fileB.classList.add('dead');
    await wait(500);
    gsap.set(power, { opacity: 0.85 }); await wait(500); gsap.to(power, { opacity: 0, duration: 0.26 });
    if (!locked) hang();
    setLocked(true, 'boot-unknown');
    log(CHECK('both lock-file copies corrupt'));
    fileA.classList.remove('dead'); fileB.classList.remove('dead');
  },
  async power() {
    gsap.set(power, { opacity: 0.92 });
    await wait(900);
    gsap.to(power, { opacity: 0, duration: 0.26 });
    log(locked ? `power pulled while LOCKED: lock held ${C['faults.power_cut.isolated.lock_held']} in the fault campaign` : CHECK('boot without lock file'));
  },
  async close() {
    if (!locked) { log(CHECK('refuse: close on a feeder that is already closed'), false); return; }
    const refusals = [CHECK('close: one crew member twice'), CHECK('close: wrong PIN'), CHECK('refuse: close from an observer')];
    shake();
    log(refusals[closeTries++ % refusals.length], false);
  },
  async repair() {
    if (!locked) {
      // break it again: the relay trips and the tag goes back on
      setStatus('tripped'); await wait(120);
      setLocked(true, 'break'); hang();
      repairBtn.firstElementChild!.textContent = 'Two crew + line check';
      repairBtn.lastElementChild!.textContent = 'the only way';
      log('fault: feeder out of service, LOCKED for a break');
      return;
    }
    log(CHECK('close: two crew, breaker IED healthy'));
    probe.setAttribute('opacity', '1');
    if (!reduced) await gsap.fromTo(probe, { strokeDashoffset: 0 }, { strokeDashoffset: -48, duration: 0.8, ease: 'none' });
    else await wait(100);
    probe.setAttribute('opacity', '0.35');
    log(CHECK('line check PASS closes'));
    setLocked(false);
    if (!reduced) await gsap.to(tag, { y: 300, opacity: 0, duration: 0.42, ease: 'power2.in' });
    else tag.style.opacity = '0';
    repairBtn.firstElementChild!.textContent = 'Break the line again';
    repairBtn.lastElementChild!.textContent = 'relay trips';
  },
};
document.querySelectorAll<HTMLButtonElement>('[data-act]').forEach((b) =>
  b.addEventListener('click', async () => {
    if (busy) return;
    // one sequence at a time: the other buttons wait, and say so, until this one has finished
    busy = true;
    const all = document.querySelectorAll<HTMLButtonElement>('[data-act]');
    all.forEach((x) => { x.disabled = true; });
    document.querySelector('[data-tagplay]')?.setAttribute('aria-busy', 'true');
    try { await acts[b.dataset.act!](); } finally {
      busy = false;
      all.forEach((x) => { x.disabled = false; });
      document.querySelector('[data-tagplay]')?.removeAttribute('aria-busy');
      b.focus();
    }
  }),
);
}
