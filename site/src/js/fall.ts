// The fall: a span at dusk. Drop the wire; it falls under real gravity, in real time, while the relay
// trips and the breaker opens. Timings come from the committed host demo run (evidence/demo/host.json),
// labelled on screen as a host run (functional timing, not a timing claim).
import site from '../data/site.json';
import claims from '../data/claims.json';
import { gsap, reduced, setStatus, lampLocked, addKeys } from './shell';

const NS = 'http://www.w3.org/2000/svg';
const G = 9.81;
type Pt = [number, number];

const run = site.demo.slots.find((s) => s.kind === 'break')!;
const T_TRIP = run.trip_rx_s! - run.t_break_s!;       // relay decision reaches the breaker
const T_OPEN = run.open_s! - run.t_break_s!;           // breaker contacts open
const T_LAND_RUN = run.t_land_s! - run.t_break_s!;     // the run's own landing time
const H_RUN = (G * T_LAND_RUN * T_LAND_RUN) / 2;       // the drop height that landing time implies

function el<K extends keyof SVGElementTagNameMap>(tag: K, attrs: Record<string, string | number>, parent?: Element) {
  const e = document.createElementNS(NS, tag);
  for (const k in attrs) e.setAttribute(k, String(attrs[k]));
  parent?.appendChild(e);
  return e;
}

export function mountFall(root: HTMLElement) {
  const svg = root.querySelector<SVGSVGElement>('[data-fall-svg]')!;
  const tReadout = root.querySelector<HTMLElement>('[data-t]')!;
  const verdict = root.querySelector<HTMLElement>('[data-verdict]')!;
  const dropBtn = root.querySelector<HTMLButtonElement>('[data-drop]')!;
  const slowBtn = root.querySelector<HTMLButtonElement>('[data-slow]')!;
  const closeBtn = root.querySelector<HTMLButtonElement>('[data-close]')!;
  const hSlider = root.querySelector<HTMLInputElement>('[data-height]')!;
  const hOut = root.querySelector<HTMLElement>('[data-height-out]')!;
  const fallOut = root.querySelector<HTMLElement>('[data-fall-out]')!;
  const clock = root.querySelector<HTMLElement>('[data-clock]')!;
  const live = root.querySelector<HTMLElement>('[data-live]')!;
  const samples = root.querySelector<HTMLElement>('[data-samples]');
  const stage = root.querySelector<HTMLElement>('.stage')!;
  const payoff = root.querySelector<HTMLElement>('[data-payoff]')!;
  const payN = root.querySelector<HTMLElement>('[data-payoff-n]')!;
  const payS = root.querySelector<HTMLElement>('[data-payoff-s]')!;
  const shareBtn = root.querySelector<HTMLButtonElement>('[data-share]');

  let W = 1600, H = 720, GROUND = 640, PXM = 52;
  let poles: number[] = [];
  let h = Math.round(H_RUN * 100) / 100; // metres, the conductor height implied by the run's own landing time
  let breakX = 0.62; // fraction along the span
  let state: 'closed' | 'falling' | 'down' | 'locked' | 'repaired' = 'closed';
  let raf = 0;
  let wires: SVGPathElement[] = [];
  let ends: SVGPathElement[] = [];
  let caps: SVGCircleElement[] = [];
  let ghostG: SVGGElement | null = null;
  let tagG: SVGGElement | null = null;
  let repairStep = 0;
  let skip = false; // set by Skip to the end (the button, D or Esc) while a drop is running
  let bkG: SVGGElement | null = null;
  let bkr: { blade: SVGGElement; state: SVGTextElement; box: SVGRectElement; o: string } | null = null;

  // at the run's own height use the run's own landing time, so the clock agrees with the claims to the millisecond
  const fallTime = () => (Math.abs(h - H_RUN) < 0.006 ? T_LAND_RUN : Math.sqrt((2 * h) / G));
  const attachY = () => GROUND - h * PXM;
  // on low poles the 92 px tag cannot hang below the crossarm: it is tied to the pole instead
  const lowArm = () => GROUND - 96 - 18 < attachY() + 6;

  // The drawing is laid out in screen pixels (one unit = one CSS pixel), so labels keep their size on a phone.
  function layout() {
    const r = svg.getBoundingClientRect();
    W = Math.round(Math.max(300, r.width)); H = Math.round(Math.max(200, r.height));
    GROUND = H - 26; PXM = (GROUND - 70) / 15;
    const margin = W < 560 ? 60 : W < 1000 ? 110 : 220; // the crossarm reaches 52 px either side of the pole
    poles = [margin, W - margin];
    svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
  }

  // A conductor between two insulators, with a parabolic sag.
  function spanPath(a: Pt, b: Pt, sag: number) {
    const mx = (a[0] + b[0]) / 2, my = (a[1] + b[1]) / 2 + sag * 2;
    return `M${a[0]},${a[1]} Q${mx},${my} ${b[0]},${b[1]}`;
  }
  function onSpan(a: Pt, b: Pt, sag: number, f: number): Pt {
    const mx = (a[0] + b[0]) / 2, my = (a[1] + b[1]) / 2 + sag * 2;
    const x = (1 - f) ** 2 * a[0] + 2 * (1 - f) * f * mx + f * f * b[0];
    const y = (1 - f) ** 2 * a[1] + 2 * (1 - f) * f * my + f * f * b[1];
    return [x, y];
  }

  const PH = ['C', 'B', 'A']; // the demo run breaks phase A, drawn on the outer insulator
  function insulators(): Pt[][] {
    // elevation view: three phases on the crossarm, drawn at slightly different heights so all read
    const y0 = attachY();
    return poles.map((px) => [[px - 34, y0 - 10], [px + 4, y0 - 2], [px + 42, y0 + 6]] as Pt[]);
  }

  function draw() {
    svg.innerHTML = '';
    const g = el('g', { class: 'fall-art' }, svg);
    // sky rules: faint horizontal bands like a dusk gradient drawn in hatch
    // ground line and hatch
    el('line', { x1: 0, x2: W, y1: GROUND, y2: GROUND, class: 'ink th' }, g);
    for (let x = 8; x < W; x += 22) el('line', { x1: x, y1: GROUND + 2, x2: x - 10, y2: GROUND + 14, class: 'ink hair' }, g);
    // scrub: a short irregular hatch band under the span
    for (let x = poles[0] + 60; x < poles[1] - 40; x += 9) {
      const hh = 6 + ((x * 7919) % 13);
      el('line', { x1: x, y1: GROUND, x2: x + 3, y2: GROUND - hh, class: 'ink hair scrub' }, g);
    }
    const ins = insulators();
    const y0 = attachY();
    poles.forEach((px, i) => {
      const top = y0 - 34;
      el('path', { d: `M${px - 8},${GROUND} L${px - 5},${top} L${px + 5},${top} L${px + 8},${GROUND}`, class: 'ink th fill' }, g);
      el('rect', { x: px - 52, y: y0 - 6, width: 104, height: 9, class: 'ink th fill' }, g);
      el('path', { d: `M${px - 34},${y0 + 3} L${px - 4},${y0 + 38} M${px + 34},${y0 + 3} L${px + 4},${y0 + 38}`, class: 'ink hair' }, g);
      ins[i].forEach(([x, y]) => {
        el('path', { d: `M${x - 7},${y + 9} L${x - 5},${y + 3} L${x - 8},${y + 1} L${x - 5},${y - 4} L${x + 5},${y - 4} L${x + 8},${y + 1} L${x + 5},${y + 3} L${x + 7},${y + 9}`, class: 'ink hair steel' }, g);
      });
      // pole tag, numbered like the real thing
      el('rect', { x: px - 10, y: GROUND - 66, width: 20, height: 12, rx: 2, class: 'ink hair tag' }, g);
      // pole numbers only where there is room for them beside the pole
      if (W >= 560 && !(i === 0 && lowArm())) {
        // each number on the pole's outer side, clear of the callout leaders inside the span
        const t = el('text', { x: i === 0 ? px - 14 : px + 14, y: GROUND - 40, 'text-anchor': i === 0 ? 'end' : 'start', class: 'lbl' }, g);
        t.textContent = i === 0 ? 'F1-11' : 'F1-12';
      }
    });
    // conductor height as a dimension line; on a phone the slider below states it, and the right pole and falling half fill this edge
    const dx = W - 36;
    const dt = el('text', { x: dx - 10, y: (GROUND + y0) / 2, 'text-anchor': 'end', class: 'lbl' }, g);
    if (W >= 560) el('path', { d: `M${dx},${GROUND} L${dx},${y0} M${dx - 7},${GROUND} l14,0 M${dx - 7},${y0} l14,0`, class: 'ink hair' }, g);
    else dt.setAttribute('display', 'none');
    dt.textContent = `${h.toFixed(2)} m`;
    // callouts keyed to the parts list in the legend
    const call = (x: number, y: number, tx: number, ty: number, n: string) => {
      el('path', { d: `M${x},${y} L${tx},${ty}`, class: 'ink hair' }, g);
      el('circle', { cx: tx, cy: ty, r: 11, class: 'ink hair fill' }, g);
      const t = el('text', { x: tx, y: ty + 4, 'text-anchor': 'middle', class: 'lbl' }, g); t.textContent = n;
    };
    if (W >= 900) {
      call(poles[1] + 34, y0 - 14, poles[1] + 80, y0 - 58, '1');
      call(poles[1] - 6, Math.min(y0 + 60, GROUND - 34), poles[1] - 60, Math.min(y0 + 110, GROUND - 14), '2');
    }
    wires = []; ends = []; caps = [];
    ins[0].forEach((a, i) => {
      const b = ins[1][i];
      const p = el('path', { d: spanPath(a, b, 34), class: `wire ph${PH[i]}`, 'data-phase': PH[i] }, g);
      wires.push(p);
    });
    // a wide invisible hit line per phase for clicking or tapping the place to break
    ins[0].forEach((a, i) => {
      const hit = el('path', { d: spanPath(a, ins[1][i], 34), class: 'hit', 'data-i': i }, g);
      hit.addEventListener('pointerdown', (e) => {
        if (state !== 'closed' && state !== 'repaired') return;
        const r = svg.getBoundingClientRect();
        const x = ((e.clientX - r.left) / r.width) * W;
        breakX = Math.min(0.88, Math.max(0.12, (x - poles[0]) / (poles[1] - poles[0])));
        drop();
      });
    });
    tagG = el('g', { class: 'tag-g', opacity: 0 }, g);
    // the breaker panel is drawn last, on a solid plate, so a tall pole's conductors pass behind it
    bkG = el('g', { class: 'bk-g' }, g);
    drawBreaker(bkG);
  }
  const panelOnTop = () => { if (bkG?.parentNode) bkG.parentNode.appendChild(bkG); };

  // The station breaker, drawn as a knife switch in a box: it snaps open at the run's open time.
  function drawBreaker(g: Element) {
    const x = W >= 900 ? 32 : 16, y = 12, w = 150, h = 92;
    const box = el('rect', { x, y, width: w, height: h, class: 'bk-box' }, g);
    const t = el('text', { x: x + 10, y: y + 20, class: 'lbl' }, g); t.textContent = '52 · F1 breaker';
    const cy = y + 54, c1 = x + 34, c2 = x + 82;
    el('line', { x1: x + 10, y1: cy, x2: c1, y2: cy, class: 'ink th' }, g);
    el('line', { x1: c2, y1: cy, x2: x + w - 30, y2: cy, class: 'ink th' }, g);
    el('circle', { cx: c1, cy, r: 3, class: 'bk-pt' }, g);
    el('circle', { cx: c2, cy, r: 3, class: 'bk-pt' }, g);
    const blade = el('g', { class: 'bk-blade' }, g);
    el('line', { x1: c1, y1: cy, x2: c2, y2: cy }, blade);
    const state = el('text', { x: x + 10, y: y + 82, class: 'bk-state' }, g); state.textContent = 'CLOSED';
    bkr = { blade, state, box, o: `${c1} ${cy}` };
  }
  function breaker(st: 'closed' | 'trip' | 'open') {
    if (!bkr) return;
    bkr.state.textContent = st === 'closed' ? 'CLOSED' : st === 'trip' ? 'TRIP SENT' : 'OPEN · DEAD';
    bkr.state.setAttribute('class', `bk-state ${st}`);
    bkr.box.setAttribute('class', `bk-box ${st}`);
    const deg = st === 'open' ? -30 : 0;
    const b = bkr;
    if (reduced || st !== 'open') { b.blade.setAttribute('transform', `rotate(${deg} ${b.o})`); return; }
    const a = { d: 0 };
    gsap.to(a, { d: deg, duration: 0.09, ease: 'expo.out', onUpdate: () => b.blade.setAttribute('transform', `rotate(${a.d} ${b.o})`) });
  }

  function showPayoff(on: boolean) {
    if (!on) { payoff.hidden = true; root.dataset.late = ''; return; }
    const m = margin();
    const atRun = Math.abs(h - H_RUN) < 0.006;
    if (m > 0) {
      payN.textContent = atRun ? claims['demo.host.dead_before_ground'] : `${m.toFixed(3)} s`;
      payS.textContent = `to spare. Dead before it lands, from ${h.toFixed(2)} m.`;
      payoff.classList.remove('live');
    } else {
      payN.textContent = 'Live';
      payS.textContent = `on the ground: from ${h.toFixed(2)} m the wire lands before the breaker opens.`;
      payoff.classList.add('live');
    }
    root.dataset.late = m > 0 ? '' : '1';
    payoff.hidden = false;
    // one row along the top of the scene, centred over the break but clear of the breaker panel and the edge
    const ins = insulators();
    const bx = onSpan(ins[0][2], ins[1][2], 34, breakX)[0];
    const r = stage.getBoundingClientRect();
    const pw = payoff.getBoundingClientRect().width;
    const left = (bx / W) * r.width;
    const minL = (W >= 900 ? 200 : 16) + pw / 2, maxL = r.width - 16 - pw / 2;
    payoff.style.setProperty('--x', `${Math.round(Math.max(minL, Math.min(maxL, left)))}px`);
    if (!reduced) gsap.fromTo(payoff, { opacity: 0, y: 14 }, { opacity: 1, y: 0, duration: 0.42, ease: 'expo.out' });
  }

  // Break on phase A: two halves hang from their insulators; each free end falls under gravity.
  // Geometry of the two halves at time t: each free end falls at ½gt² and is held on a circle round its insulator.
  function fallGeom(t: number) {
    const ins = insulators();
    const a = ins[0][2], b = ins[1][2];
    const bp = onSpan(a, b, 34, breakX);
    const dyPx = Math.min(GROUND - bp[1], 0.5 * G * t * t * PXM);
    const yEnd = bp[1] + dyPx;
    let onGround = false;
    const halves = [a, b].map((p, k) => {
      const L = Math.hypot(bp[0] - p[0], bp[1] - p[1]) * 1.02;
      const vy = yEnd - p[1];
      let ex: number, ey: number;
      if (Math.abs(vy) < L) { ex = p[0] + (k === 0 ? 1 : -1) * Math.sqrt(L * L - vy * vy); ey = yEnd; }
      else { ex = p[0]; ey = p[1] + L; }
      if (ey >= GROUND - 1) { ey = GROUND - 1; onGround = true; }
      // the slumped half lies back toward its own pole, so the two ends end up apart on the ground
      const gap = Math.min(70, 0.14 * Math.abs(bp[0] - p[0]));
      if (ey >= GROUND - 2) ex -= (k === 0 ? 1 : -1) * gap * Math.min(1, (dyPx / (GROUND - bp[1])) ** 3);
      // early in the fall the half keeps its sag; as the end nears the ground the conductor slumps,
      // so the last part of it lies along the ground instead of a straight line from the crossarm
      const prog = Math.min(1, dyPx / (GROUND - bp[1]));
      const slack = (1 - prog) * 26;
      const mx = (p[0] + ex) / 2 + (k === 0 ? -1 : 1) * 10, my = (p[1] + ey) / 2 + slack;
      const s2 = prog * prog * prog;
      const cx = mx + (p[0] + 0.62 * (ex - p[0]) - mx) * s2, cy = my + (GROUND - 2 - my) * s2;
      return { d: `M${p[0]},${p[1]} Q${cx},${cy} ${ex},${ey}`, ex, ey };
    });
    return { bp, halves, onGround };
  }

  function renderFall(t: number) {
    const { bp, halves, onGround } = fallGeom(t);
    const dead = t >= T_OPEN;
    wires[2].setAttribute('d', '');
    if (!ends.length) {
      const g = svg.querySelector('.fall-art')!;
      ghostG = el('g', { class: 'ghosts' }, g);
      ends = [el('path', { class: 'wire end' }, g), el('path', { class: 'wire end' }, g)];
      el('path', { d: `M${bp[0] - 9},${bp[1] - 9} l18,18 M${bp[0] + 9},${bp[1] - 9} l-18,18`, class: 'brk' }, g);
      // a ring on each cut end, so phase A stays the broken one after every phase has gone dashed
      caps = [el('circle', { r: 4.5, class: 'cut' }, g), el('circle', { r: 4.5, class: 'cut' }, g)];
      panelOnTop();
    }
    halves.forEach((hv, k) => {
      ends[k].setAttribute('d', hv.d); ends[k].classList.toggle('dead', dead);
      caps[k].setAttribute('cx', String(hv.ex)); caps[k].setAttribute('cy', String(Math.min(hv.ey, GROUND - 5)));
    });
    void onGround;
  }

  // A multiple exposure, like a physics plate: a faint copy of the halves every 150 ms, and a marked one
  // at the moment the breaker opened, with how high the wire still was. Height from ½gt² at the run's open time.
  const GHOST_DT = 0.15;
  const ghostTimes = (upto: number) => { const ts = [T_OPEN]; for (let t = GHOST_DT * 2; t < upto - 0.05; t += GHOST_DT) ts.push(t); return ts.filter((t) => t <= upto); };
  function ghost(t: number) {
    if (!ghostG) return;
    const { halves } = fallGeom(t);
    const open = Math.abs(t - T_OPEN) < 1e-6;
    halves.forEach((hv) => el('path', { d: hv.d, class: open ? 'ghost at-open' : 'ghost' }, ghostG!));
    if (open) {
      const x = (halves[0].ex + halves[1].ex) / 2, y = halves[0].ey;
      el('circle', { cx: x, cy: y, r: 4.5, class: 'open-dot' }, ghostG);
      const up = h - 0.5 * G * T_OPEN * T_OPEN;
      // the label sits above the span on a short leader, kept inside the drawing
      const below = W < 560 && y + 40 < GROUND - 10;
      const ly = below ? y + 40 : y - (W < 560 ? 64 : 34);
      el('path', { d: below ? `M${x},${y + 6} L${x},${ly - 14}` : `M${x},${y - 6} L${x},${ly + 6}`, class: 'open-lead' }, ghostG);
      const lab = el('text', { x, y: ly, 'text-anchor': 'middle', class: 'lbl open-t' }, ghostG);
      lab.textContent = W < 560 ? `dead · ${up.toFixed(2)} m up` : `dead at T+${Math.round(T_OPEN * 1000)} ms · still ${up.toFixed(2)} m up`;
      const tw = lab.getComputedTextLength?.() || 0;
      const lo = W < 560 ? poles[0] + 80 : 8, hi = W < 560 ? poles[1] - 14 : W - 8;
      const lx = Math.max(lo + tw / 2, Math.min(hi - tw / 2, x));
      lab.setAttribute('x', String(lx));
    }
  }
  function ghostsUpTo(t: number) { if (!ghostG) return; ghostG.innerHTML = ''; ghostTimes(t).forEach(ghost); }
  // where an end touches down: a little dust thrown sideways, no spark (the line is dead)
  function dust() {
    if (reduced) return;
    const g = svg.querySelector('.fall-art');
    if (!g) return;
    const { bp } = fallGeom(0);
    const dg = el('g', { class: 'dust' }, g);
    [-1, 1].forEach((sgn) => [0, 1, 2].forEach((i) => {
      const l = el('path', { d: `M${bp[0] + sgn * (6 + i * 7)},${GROUND - 2} l${sgn * (10 + i * 4)},${-(8 - i * 2)}`, class: 'ink th' }, dg);
      l.animate([{ opacity: 0.9, transform: 'translate(0,0)' }, { opacity: 0, transform: `translate(${sgn * 10}px,-6px)` }], { duration: 420, easing: 'cubic-bezier(.16,1,.3,1)', fill: 'forwards' });
    }));
    window.setTimeout(() => dg.remove(), 480);
  }

  function showTag(on: boolean) {
    if (!tagG) return;
    tagG.innerHTML = '';
    if (!on) { tagG.setAttribute('opacity', '0'); return; }
    // hangs below the crossarm, but never lower than the ground allows (a 92 px tag on a low pole)
    tagG.parentNode?.appendChild(tagG);
    panelOnTop();
    if (W < 560) {
      // phones: a small tag tied low on the pole, clear of the breaker panel and the falling halves at any height
      const x = poles[0] + 40, y = GROUND - 60;
      el('path', { d: `M${poles[0] + 6},${y + 8} L${x - 32},${y + 8}`, class: 'ink hair' }, tagG);
      el('rect', { x: x - 32, y: y - 4, width: 64, height: 46, rx: 3, class: 'dtag' }, tagG);
      el('rect', { x: x - 32, y: y - 4, width: 64, height: 20, class: 'dtag-band' }, tagG);
      const a = el('text', { x, y: y + 11, 'text-anchor': 'middle', class: 'dtag-t sm' }, tagG); a.textContent = 'DANGER';
      const b = el('text', { x, y: y + 33, 'text-anchor': 'middle', class: 'dtag-s' }, tagG); b.textContent = 'LOCKED';
    } else {
      const low = lowArm(), left = low && poles[0] > 110;
      const x = left ? poles[0] - 54 : poles[0] + 40, y = Math.min(Math.max(GROUND - 170, attachY() + 20), GROUND - 96);
      if (!low) el('path', { d: `M${x},${y - 18} l0,14`, class: 'ink hair' }, tagG);
      else el('path', { d: left ? `M${poles[0] - 8},${y + 8} L${x + 38},${y + 8}` : `M${poles[0] + 8},${y + 8} L${x - 38},${y + 8}`, class: 'ink hair' }, tagG);
      el('rect', { x: x - 38, y: y - 4, width: 76, height: 92, rx: 3, class: 'dtag' }, tagG);
      el('rect', { x: x - 38, y: y - 4, width: 76, height: 24, class: 'dtag-band' }, tagG);
      const t1 = el('text', { x, y: y + 14, 'text-anchor': 'middle', class: 'dtag-t' }, tagG); t1.textContent = 'DANGER';
      const t2 = el('text', { x, y: y + 40, 'text-anchor': 'middle', class: 'dtag-s' }, tagG); t2.textContent = 'DO NOT';
      const t3 = el('text', { x, y: y + 54, 'text-anchor': 'middle', class: 'dtag-s' }, tagG); t3.textContent = 'CLOSE';
      const t4 = el('text', { x, y: y + 76, 'text-anchor': 'middle', class: 'dtag-s' }, tagG); t4.textContent = 'lockoutd';
    }
    if (reduced) tagG.setAttribute('opacity', '1');
    else gsap.fromTo(tagG, { opacity: 0, y: -24 }, { opacity: 1, y: 0, duration: 0.5, ease: 'power2.in' });
  }

  const fmtMs = (s: number) => `T+${String(Math.round(s * 1000)).padStart(4, '0')} ms`;
  // where the wire touched the ground: a tick and the time, so the end of the fall is read, not guessed
  function markLanding() {
    const g = svg.querySelector('.fall-art');
    if (!g) return;
    g.querySelector('.land')?.remove();
    const ins = insulators();
    const bx = onSpan(ins[0][2], ins[1][2], 34, breakX)[0];
    const lg = el('g', { class: 'land' }, g);
    el('path', { d: `M${bx},${GROUND - 6} v8`, class: 'ink th' }, lg);
    const t = el('text', { x: bx, y: GROUND + 22, 'text-anchor': 'middle', class: 'lbl land-t' }, lg);
    t.textContent = `lands ${fmtMs(fallTime())}`;
    const tw = t.getComputedTextLength?.() || 0;
    t.setAttribute('x', String(Math.max(8 + tw / 2, Math.min(W - 8 - tw / 2, bx))));
  }

  // The clock axis is broken at 100 ms: the first 100 ms (decision, trip, open) get 40% of the width.
  const ZOOM = 0.1, ZW = 0.4;
  const pos = (t: number) => { const tl = fallTime(); return t <= ZOOM ? (t / ZOOM) * ZW : ZW + (1 - ZW) * Math.min(1, (t - ZOOM) / Math.max(0.001, tl - ZOOM)); };
  function markClock(t: number) {
    clock.querySelectorAll<HTMLElement>('[data-key]').forEach((m) => m.classList.toggle('hit', t >= Number(m.dataset.at || 0)));
    const fill = clock.querySelector<HTMLElement>('[data-fill]');
    if (fill) fill.style.transform = `scaleX(${pos(t)})`;
  }

  function placeClock() {
    const tl = fallTime();
    clock.querySelectorAll<HTMLElement>('[data-key]').forEach((m) => {
      const key = m.dataset.key!;
      const at = key === 'trip' ? T_TRIP : key === 'open' ? T_OPEN : key === 'ground' ? tl : 0;
      m.dataset.at = String(at);
      m.style.left = `${pos(at) * 100}%`;
      const v = m.querySelector('.v'); if (v) v.textContent = `${Math.round(at * 1000)} ms`;
    });
  }

  function margin() { return fallTime() - T_OPEN; }
  function verdictText() {
    const m = margin();
    const atRun = Math.abs(h - H_RUN) < 0.006;
    if (m <= 0) return `Live on the ground: at ${h.toFixed(2)} m the wire lands before the breaker opens.`;
    return `Dead before ground · ${atRun ? claims['demo.host.dead_before_ground'] : `${m.toFixed(3)} s`} to spare`;
  }

  function drop(slow = 1) {
    if (state === 'falling') return;
    cancelAnimationFrame(raf);
    draw(); placeClock(); showTag(false); showPayoff(false); repairStep = 0;
    state = 'falling';
    // on a phone, bring the whole scene and the clock on screen before it falls
    const sr = stage.getBoundingClientRect();
    if (sr.bottom > innerHeight || sr.top < 0) window.scrollBy({ top: sr.bottom - innerHeight + 24, behavior: reduced ? 'auto' : 'smooth' });
    setStatus('closed');
    root.dataset.state = 'falling';
    verdict.textContent = 'Phase A parted at the clamp. Falling…';
    // while it falls: the height is fixed, and the drop button (or D, or Esc) skips to the end
    slowBtn.disabled = true; hSlider.disabled = true; skip = false;
    const dropLabel = dropBtn.querySelector('span')!;
    if (!reduced) dropLabel.textContent = 'Skip to the end';
    const tl = fallTime();
    let tripped = false, opened = false, shown = 0;
    const finish = () => {
      renderFall(tl); markClock(tl); ghostsUpTo(tl);
      tReadout.textContent = fmtMs(tl);
      markLanding();
      state = 'locked'; root.dataset.state = 'locked';
      setStatus('locked'); showTag(true); breaker('open'); showPayoff(true);
      verdict.textContent = verdictText();
      live.textContent = `${verdictText()}. F1 locked; the close is refused until a line check passes.`;
      slowBtn.disabled = false; hSlider.disabled = false;
      closeBtn.textContent = 'Try to close F1';
      dropBtn.querySelector('span')!.textContent = 'Drop it again';
    };
    if (reduced) {
      setStatus('tripped'); setStatus('open');
      finish(); return;
    }
    const t0 = performance.now();
    const tick = (now: number) => {
      const t = skip ? tl : Math.min(tl, ((now - t0) / 1000) / slow);
      if (skip && !tripped) { tripped = true; setStatus('tripped'); breaker('trip'); }
      renderFall(t); markClock(t);
      tReadout.textContent = fmtMs(t);
      const due = ghostTimes(t).length;
      if (due !== shown) { shown = due; ghostsUpTo(t); }
      if (!tripped && t >= T_TRIP) { tripped = true; setStatus('tripped'); breaker('trip'); verdict.textContent = 'Relay decided: trip sent over GOOSE.'; }
      if (!opened && t >= T_OPEN) { opened = true; setStatus('open'); breaker('open'); verdict.textContent = 'Breaker open. The wire is dead and still in the air.'; root.dataset.state = 'dead'; }
      if (t < tl) raf = requestAnimationFrame(tick);
      else { // hard stop at the ground, no bounce
        if (svg.animate) svg.animate([{ transform: 'translateY(2px)' }, { transform: 'translateY(0)' }], { duration: 90, easing: 'ease-out' });
        finish(); dust();
      }
    };
    raf = requestAnimationFrame(tick);
  }

  closeBtn.addEventListener('click', () => {
    if (state === 'locked' && repairStep === 0) {
      verdict.textContent = 'Close refused: line check sees phase A missing at the far end.';
      live.textContent = verdict.textContent;
      closeBtn.textContent = 'Repair the span, then close';
      repairStep = 1;
      payS.textContent = 'to spare. Close refused: the line check sees phase A missing at the far end.';
      if (!reduced) closeBtn.animate([{ transform: 'translateX(-6px)' }, { transform: 'translateX(5px)' }, { transform: 'translateX(-2px)' }, { transform: 'none' }], { duration: 180, easing: 'linear' });
    } else if (repairStep === 1) {
      repairStep = 0; state = 'repaired'; root.dataset.state = 'closed';
      draw(); placeClock(); markClock(0); tReadout.textContent = fmtMs(0); showPayoff(false);
      setStatus('closed');
      verdict.textContent = 'Line check: A, B and C reach the far end. Two crew confirmed. F1 closed.';
      live.textContent = verdict.textContent;
      dropBtn.querySelector('span')!.textContent = 'Drop the wire';
    }
  });

  dropBtn.addEventListener('click', () => { if (state === 'falling') skip = true; else drop(1); });
  document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && state === 'falling') skip = true; });
  slowBtn.addEventListener('click', () => drop(20));
  addKeys([
    ['D', 'Drop the wire (while it falls: skip to the end)', () => dropBtn.click()],
    ['S', 'Drop it 20× slower', () => slowBtn.click()],
    ['C', 'Try to close F1, then repair', () => { if (!payoff.hidden) closeBtn.click(); }],
    ['L', 'Copy a link to this drop', () => copyLink()],
  ]);

  // a shared drop: ?h=12 opens the scene at that conductor height
  const qh = Number(new URLSearchParams(location.search).get('h'));
  const shared = Number.isFinite(qh) && qh >= Number(hSlider.min) && qh <= Number(hSlider.max);
  if (shared) h = Math.round(qh * 100) / 100;
  hSlider.value = String(h);
  async function copyLink() {
    const u = new URL(location.href); u.search = ''; u.hash = '';
    u.searchParams.set('h', h.toFixed(2));
    let ok = false;
    try { await navigator.clipboard.writeText(u.href); ok = true; } catch { /* no clipboard: show the link instead */ }
    history.replaceState(null, '', `?h=${h.toFixed(2)}`);
    const msg = ok ? `Link copied: a drop from ${h.toFixed(2)} m.` : `Link to this drop is in the address bar.`;
    live.textContent = msg;
    if (shareBtn) { const t = shareBtn.textContent; shareBtn.textContent = ok ? 'Link copied' : 'In the address bar'; window.setTimeout(() => { shareBtn.textContent = t; }, 1800); }
  }
  shareBtn?.addEventListener('click', () => copyLink());
  const onH = () => {
    h = Number(hSlider.value);
    hOut.textContent = `${h.toFixed(2)} m`;
    fallOut.textContent = `${fallTime().toFixed(2)} s`;
    if (state !== 'falling') { draw(); placeClock(); markClock(0); state = state === 'locked' ? 'locked' : 'closed'; if (state === 'locked') { renderFall(fallTime()); ghostsUpTo(fallTime()); markClock(fallTime()); tReadout.textContent = fmtMs(fallTime()); markLanding(); showTag(true); breaker('open'); showPayoff(true); } verdict.textContent = state === 'locked' ? verdictText() : `At ${h.toFixed(2)} m a wire takes ${fallTime().toFixed(2)} s to land; the breaker opened ${Math.round(T_OPEN * 1000)} ms after the break.`; }
  };
  hSlider.addEventListener('input', onH);
  // the slider keeps 0.01 m resolution (the run's own height), but the keys move it in useful steps
  hSlider.addEventListener('keydown', (e) => {
    const d = { ArrowRight: 1, ArrowUp: 1, ArrowLeft: -1, ArrowDown: -1, PageUp: 10, PageDown: -10 }[e.key];
    if (!d) return;
    e.preventDefault();
    const step = (Math.abs(d) === 10 || e.shiftKey ? 1 : 0.1) * Math.sign(d);
    const v = Math.min(Number(hSlider.max), Math.max(Number(hSlider.min), Math.round((Number(hSlider.value) + step) * 100) / 100));
    hSlider.value = String(v);
    onH();
  });

  layout(); draw(); placeClock(); onH();
  verdict.textContent = shared ? `A shared drop from ${h.toFixed(2)} m. Press Drop the wire.` : 'F1 closed. Three phases live. Press Drop the wire, or click a conductor.';
  if (lampLocked()) {
    // F1 was left locked earlier in this visit: the scene comes back as it was left
    state = 'locked'; root.dataset.state = 'locked';
    renderFall(fallTime()); ghostsUpTo(fallTime()); markClock(fallTime()); tReadout.textContent = fmtMs(fallTime()); markLanding();
    showTag(true); breaker('open'); showPayoff(true);
    verdict.textContent = `${verdictText()}. F1 is still locked from earlier in this visit.`;
    closeBtn.textContent = 'Try to close F1';
    dropBtn.querySelector('span')!.textContent = 'Drop it again';
  }
  let rt = 0;
  window.addEventListener('resize', () => { clearTimeout(rt); rt = window.setTimeout(() => { layout(); if (state === 'falling') return; draw(); if (state === 'locked') { renderFall(fallTime()); ghostsUpTo(fallTime()); markLanding(); showTag(true); breaker('open'); showPayoff(true); } }, 150); });

  // idle life: the sample counter (4,000 per second per feeder), only while the hero is on screen
  // with reduced motion the count still runs, updated once a second instead of every frame
  if (samples) {
    let on = true, n = 0, last = performance.now();
    const io = new IntersectionObserver(([e]) => { on = e.isIntersecting; last = performance.now(); });
    io.observe(root);
    const step = (now: number) => { if (on) { n += Math.round((now - last) * 4); last = now; samples.textContent = n.toLocaleString('en-US'); } };
    if (reduced) window.setInterval(() => step(performance.now()), 1000);
    else { const loop = (now: number) => { step(now); requestAnimationFrame(loop); }; requestAnimationFrame(loop); }
  }
}
