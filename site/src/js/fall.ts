// The fall: a span at dusk. Drop the wire; it falls under real gravity, in real time, while the relay
// trips and the breaker opens. Timings come from the committed host demo run (evidence/demo/host.json),
// labelled on screen as a host run (functional timing, not a timing claim).
import site from '../data/site.json';
import claims from '../data/claims.json';
import { gsap, reduced, setStatus } from './shell';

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

  let W = 1600, H = 720, GROUND = 640, PXM = 52;
  let poles: number[] = [];
  let h = Math.round(H_RUN * 10) / 10; // metres, the conductor height implied by the run
  let breakX = 0.62; // fraction along the span
  let state: 'closed' | 'falling' | 'down' | 'locked' | 'repaired' = 'closed';
  let raf = 0;
  let wires: SVGPathElement[] = [];
  let ends: SVGPathElement[] = [];
  let groundRun: SVGPathElement | null = null;
  let tagG: SVGGElement | null = null;

  const fallTime = () => Math.sqrt((2 * h) / G);
  const attachY = () => GROUND - h * PXM;

  function layout() {
    const r = svg.getBoundingClientRect();
    const aspect = Math.max(0.6, r.width / Math.max(1, r.height));
    H = 560; W = Math.round(Math.min(2000, Math.max(640, H * aspect)));
    GROUND = H - 40; PXM = (GROUND - 40) / 11;
    const margin = W < 1000 ? 90 : 200;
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

  const PH = ['A', 'B', 'C'];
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
      const t = el('text', { x: px, y: GROUND - 81, 'text-anchor': 'middle', class: 'lbl' }, g);
      t.textContent = i === 0 ? 'F1-11' : 'F1-12';
    });
    // dimension line: conductor height
    const dx = W - 36;
    el('path', { d: `M${dx},${GROUND} L${dx},${y0} M${dx - 7},${GROUND} l14,0 M${dx - 7},${y0} l14,0`, class: 'ink hair' }, g);
    const dt = el('text', { x: dx - 10, y: (GROUND + y0) / 2, 'text-anchor': 'end', class: 'lbl' }, g);
    dt.textContent = `${h.toFixed(1)} m`;
    // callouts keyed to the parts list in the legend
    const call = (x: number, y: number, tx: number, ty: number, n: string) => {
      el('path', { d: `M${x},${y} L${tx},${ty}`, class: 'ink hair' }, g);
      el('circle', { cx: tx, cy: ty, r: 11, class: 'ink hair fill' }, g);
      const t = el('text', { x: tx, y: ty + 4, 'text-anchor': 'middle', class: 'lbl' }, g); t.textContent = n;
    };
    call(poles[0] - 34, y0 - 14, poles[0] - 80, y0 - 70, '1');
    call(poles[0] + 6, y0 + 60, poles[0] + 60, y0 + 120, '2');
    call(poles[1] - 10, GROUND - 60, poles[1] - 70, GROUND - 110, '3');

    wires = []; ends = [];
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
  }

  // Break on phase C: two halves hang from their insulators; each free end falls under gravity.
  function renderFall(t: number) {
    const ins = insulators();
    const a = ins[0][2], b = ins[1][2];
    const bp = onSpan(a, b, 34, breakX);
    const dyPx = Math.min(GROUND - bp[1], 0.5 * G * t * t * PXM);
    const yEnd = bp[1] + dyPx;
    const dead = t >= T_OPEN;
    wires[2].setAttribute('d', '');
    if (!ends.length) {
      const g = svg.querySelector('.fall-art')!;
      ends = [el('path', { class: 'wire end' }, g), el('path', { class: 'wire end' }, g)];
      groundRun = el('path', { class: 'wire end' }, g);
      el('path', { d: `M${bp[0] - 9},${bp[1] - 9} l18,18 M${bp[0] + 9},${bp[1] - 9} l-18,18`, class: 'brk' }, g);
    }
    let onGround = 0;
    [a, b].forEach((p, k) => {
      const L = Math.hypot(bp[0] - p[0], bp[1] - p[1]) * 1.02;
      const vy = yEnd - p[1];
      let ex: number, ey: number;
      if (Math.abs(vy) < L) { ex = p[0] + (k === 0 ? 1 : -1) * Math.sqrt(L * L - vy * vy); ey = yEnd; }
      else { ex = p[0]; ey = p[1] + L; }
      if (ey >= GROUND - 1) { ey = GROUND - 1; onGround = Math.max(onGround, 1); }
      const slack = Math.max(0, 1 - dyPx / (GROUND - bp[1])) * 26;
      const cx = (p[0] + ex) / 2 + (k === 0 ? -1 : 1) * 10, cy = (p[1] + ey) / 2 + slack;
      ends[k].setAttribute('d', `M${p[0]},${p[1]} Q${cx},${cy} ${ex},${ey}`);
      ends[k].classList.toggle('dead', dead);
    });
    if (groundRun) groundRun.setAttribute('d', onGround ? `M${bp[0] - 40},${GROUND - 1} L${bp[0] + 40},${GROUND - 1}` : '');
    groundRun?.classList.toggle('dead', dead);
  }

  function showTag(on: boolean) {
    if (!tagG) return;
    tagG.innerHTML = '';
    if (!on) { tagG.setAttribute('opacity', '0'); return; }
    const x = poles[0] + 26, y = GROUND - 150;
    el('path', { d: `M${x},${y - 18} l0,14`, class: 'ink hair' }, tagG);
    el('rect', { x: x - 30, y: y - 4, width: 60, height: 74, rx: 3, class: 'dtag' }, tagG);
    el('rect', { x: x - 30, y: y - 4, width: 60, height: 20, class: 'dtag-band' }, tagG);
    const t1 = el('text', { x, y: y + 11, 'text-anchor': 'middle', class: 'dtag-t' }, tagG); t1.textContent = 'DANGER';
    const t2 = el('text', { x, y: y + 34, 'text-anchor': 'middle', class: 'dtag-s' }, tagG); t2.textContent = 'DO NOT';
    const t3 = el('text', { x, y: y + 46, 'text-anchor': 'middle', class: 'dtag-s' }, tagG); t3.textContent = 'CLOSE';
    const t4 = el('text', { x, y: y + 60, 'text-anchor': 'middle', class: 'dtag-s' }, tagG); t4.textContent = 'F1 · lockoutd';
    if (reduced) tagG.setAttribute('opacity', '1');
    else gsap.fromTo(tagG, { opacity: 0, y: -24 }, { opacity: 1, y: 0, duration: 0.5, ease: 'power2.in' });
  }

  const fmtMs = (s: number) => `T+${String(Math.round(s * 1000)).padStart(4, '0')} ms`;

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
    const atRun = Math.abs(h - Math.round(H_RUN * 10) / 10) < 0.05;
    if (m <= 0) return `Live on the ground: at ${h.toFixed(1)} m the wire lands before the breaker opens.`;
    return `Dead before ground · ${atRun ? claims['demo.host.dead_before_ground'] : `${m.toFixed(3)} s`} to spare`;
  }

  function drop(slow = 1) {
    if (state === 'falling') return;
    cancelAnimationFrame(raf);
    draw(); placeClock(); showTag(false);
    state = 'falling';
    setStatus('closed');
    root.dataset.state = 'falling';
    verdict.textContent = 'Phase C parted at the clamp. Falling…';
    dropBtn.disabled = true; slowBtn.disabled = true; closeBtn.hidden = true;
    const tl = fallTime();
    let tripped = false, opened = false;
    const finish = () => {
      renderFall(tl); markClock(tl);
      tReadout.textContent = fmtMs(tl);
      state = 'locked'; root.dataset.state = 'locked';
      setStatus('locked'); showTag(true);
      verdict.textContent = verdictText();
      live.textContent = `${verdictText()}. F1 locked; the close is refused until a line check passes.`;
      dropBtn.disabled = false; slowBtn.disabled = false; closeBtn.hidden = false;
      closeBtn.textContent = 'Try to close F1';
      dropBtn.querySelector('span')!.textContent = 'Drop it again';
    };
    if (reduced) {
      setStatus('tripped'); setStatus('open');
      finish(); return;
    }
    const t0 = performance.now();
    const tick = (now: number) => {
      const t = Math.min(tl, ((now - t0) / 1000) / slow);
      renderFall(t); markClock(t);
      tReadout.textContent = fmtMs(t);
      if (!tripped && t >= T_TRIP) { tripped = true; setStatus('tripped'); verdict.textContent = 'Relay decided: trip sent over GOOSE.'; }
      if (!opened && t >= T_OPEN) { opened = true; setStatus('open'); verdict.textContent = 'Breaker open. The wire is dead and still in the air.'; root.dataset.state = 'dead'; }
      if (t < tl) raf = requestAnimationFrame(tick);
      else { // hard stop at the ground, no bounce
        if (svg.animate) svg.animate([{ transform: 'translateY(2px)' }, { transform: 'translateY(0)' }], { duration: 90, easing: 'ease-out' });
        finish();
      }
    };
    raf = requestAnimationFrame(tick);
  }

  let repairStep = 0;
  closeBtn.addEventListener('click', () => {
    if (state === 'locked' && repairStep === 0) {
      verdict.textContent = 'Close refused: line check sees phase C missing at the far end.';
      live.textContent = verdict.textContent;
      closeBtn.textContent = 'Repair the span, then close';
      repairStep = 1;
      if (!reduced) closeBtn.animate([{ transform: 'translateX(-6px)' }, { transform: 'translateX(5px)' }, { transform: 'translateX(-2px)' }, { transform: 'none' }], { duration: 180, easing: 'linear' });
    } else if (repairStep === 1) {
      repairStep = 0; state = 'repaired'; root.dataset.state = 'closed';
      draw(); placeClock(); markClock(0); tReadout.textContent = fmtMs(0);
      setStatus('closed');
      verdict.textContent = 'Line check: A, B and C reach the far end. Two crew confirmed. F1 closed.';
      live.textContent = verdict.textContent;
      closeBtn.hidden = true;
      dropBtn.querySelector('span')!.textContent = 'Drop the wire';
    }
  });

  dropBtn.addEventListener('click', () => drop(1));
  slowBtn.addEventListener('click', () => drop(20));

  hSlider.value = String(h);
  const onH = () => {
    h = Number(hSlider.value);
    hOut.textContent = `${h.toFixed(1)} m`;
    fallOut.textContent = `${fallTime().toFixed(2)} s`;
    if (state !== 'falling') { draw(); placeClock(); markClock(0); state = state === 'locked' ? 'locked' : 'closed'; if (state === 'locked') { renderFall(fallTime()); markClock(fallTime()); showTag(true); } verdict.textContent = state === 'locked' ? verdictText() : `At ${h.toFixed(1)} m a wire takes ${fallTime().toFixed(2)} s to land; the breaker opened ${Math.round(T_OPEN * 1000)} ms after the break.`; }
  };
  hSlider.addEventListener('input', onH);

  layout(); draw(); placeClock(); onH();
  verdict.textContent = 'F1 closed. Three phases live. Press Drop the wire, or click a conductor.';
  let rt = 0;
  window.addEventListener('resize', () => { clearTimeout(rt); rt = window.setTimeout(() => { layout(); if (state === 'falling') return; draw(); if (state === 'locked') { renderFall(fallTime()); showTag(true); } }, 150); });

  // idle life: the sample counter (4,000 per second per feeder), only while the hero is on screen
  if (samples && !reduced) {
    let on = true, n = 0, last = performance.now();
    const io = new IntersectionObserver(([e]) => { on = e.isIntersecting; last = performance.now(); });
    io.observe(root);
    const loop = (now: number) => { if (on) { n += Math.round((now - last) * 4); last = now; samples.textContent = n.toLocaleString('en-US'); } requestAnimationFrame(loop); };
    requestAnimationFrame(loop);
  }
}
