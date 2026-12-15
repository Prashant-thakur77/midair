// The bench, simulated: the table-top rig from hardware/BOM.md and hardware/WIRING.md as a working
// drawing. Release the latch, pull the Pi's power, repair the span. The order of events follows the
// wiring notes and the relay's design; it is a simulation, not a recording of the rig.
import { gsap, reduced, setStatus } from './shell';
import site from '../data/site.json';

const NS = 'http://www.w3.org/2000/svg';
type Attrs = Record<string, string | number>;
function el<K extends keyof SVGElementTagNameMap>(tag: K, a: Attrs, p: Element, text?: string): SVGElementTagNameMap[K] {
  const e = document.createElementNS(NS, tag);
  for (const k in a) e.setAttribute(k, String(a[k]));
  if (text) e.textContent = text;
  p.appendChild(e);
  return e;
}
function box(p: Element, x: number, y: number, w: number, h: number, title: string, sub: string, cls = '') {
  const g = el('g', { class: `bx ${cls}` }, p);
  el('rect', { x, y, width: w, height: h, class: 'ink fill' }, g);
  el('text', { x: x + 10, y: y + 22, class: 'b' }, g, title);
  el('text', { x: x + 10, y: y + 40, class: 'q' }, g, sub);
  return g;
}

export function mountBench() {
  const root = document.querySelector<HTMLElement>('[data-bench]');
  const svg = root?.querySelector<SVGSVGElement>('[data-bench-svg]');
  if (!root || !svg) return;
  const $ = <T extends HTMLElement>(s: string) => root.querySelector<T>(s)!;
  const log = $<HTMLOListElement>('[data-bench-log]');
  const bDrop = $<HTMLButtonElement>('[data-b-drop]');
  const bPower = $<HTMLButtonElement>('[data-b-power]');
  const bFix = $<HTMLButtonElement>('[data-b-fix]');
  const out = (k: string) => $<HTMLElement>(`[data-o="${k}"]`);

  svg.setAttribute('viewBox', '0 0 1000 440');
  const G = 404; // the bench top
  el('line', { x1: 0, y1: G, x2: 1000, y2: G, class: 'ink' }, svg);

  // power path: supply -> driver -> station box
  box(svg, 20, 300, 150, 56, '24 V DC', 'fused, limited');
  box(svg, 20, 196, 136, 56, 'DRV8313 + LC', '3 phases, 50 Hz');
  el('line', { x1: 88, y1: 300, x2: 88, y2: 252, class: 'hair' }, svg);
  [212, 224, 236].forEach((y) => el('line', { x1: 156, y1: y, x2: 196, y2: y, class: 'hair' }, svg));

  // station box with its main contact and LEDs
  box(svg, 196, 164, 184, 150, 'STATION BOX', 'NUCLEO-H743ZI2');
  const leds = el('g', {}, svg);
  const ld = (y: number, c: string, t: string) => {
    const dot = el('circle', { cx: 214, cy: y, r: 6, class: `led ${c}` }, leds);
    el('text', { x: 226, y: y + 4, class: 'q s' }, leds, t);
    return dot;
  };
  const ldClosed = ld(236, 'g', 'closed');
  const ldOpen = ld(260, 'r', 'open');
  const ldAlarm = ld(284, 'y', 'alarm');
  el('text', { x: 290, y: 292, class: 'q s' }, svg, 'main contact');
  // the contact: three blades that lift when it opens
  const PH = [212, 236, 260];
  const blades = PH.map((y) => {
    el('circle', { cx: 330, cy: y, r: 2.5, class: 'pin' }, svg);
    el('circle', { cx: 360, cy: y, r: 2.5, class: 'pin' }, svg);
    return el('line', { x1: 330, y1: y, x2: 360, y2: y, class: 'ink blade' }, svg);
  });

  // the line: three phases over two poles to the far end
  const live = el('g', { class: 'line' }, svg);
  const poles = [520, 760];
  poles.forEach((x) => {
    el('line', { x1: x, y1: 188, x2: x, y2: G, class: 'ink' }, svg);
    el('line', { x1: x - 26, y1: 196, x2: x + 26, y2: 196, class: 'ink' }, svg);
  });
  const beyondC: SVGLineElement[] = [];
  PH.forEach((y, i) => {
    el('line', { x1: 360, y1: y, x2: poles[0], y2: y, class: 'ph' }, live);
    if (i !== 2) el('line', { x1: poles[0], y1: y, x2: poles[1], y2: y, class: 'ph' }, live);
    const a = el('line', { x1: poles[1], y1: y, x2: 880 + i * 30, y2: y, class: 'ph' }, live);
    const b = el('line', { x1: 880 + i * 30, y1: y, x2: 880 + i * 30, y2: 300, class: 'ph' }, live);
    if (i === 2) beyondC.push(a, b);
    el('text', { x: 372, y: y - 5, class: 'q s' }, svg, 'ABC'[i]);
  });
  // phase C's span, held by the latch in the middle
  const MID = 640;
  const left = el('line', { x1: poles[0], y1: 260, x2: MID, y2: 266, class: 'ph phc' }, live);
  const right = el('line', { x1: MID, y1: 266, x2: poles[1], y2: 260, class: 'ph phc' }, live);
  const latch = el('rect', { x: MID - 7, y: 259, width: 14, height: 14, class: 'latch' }, svg);
  el('text', { x: MID - 22, y: 292, class: 'q s' }, svg, 'latch');
  el('rect', { x: 590, y: G - 7, width: 100, height: 7, class: 'plate' }, svg);
  el('text', { x: 578, y: G + 26, class: 'q s' }, svg, 'ground plate · I_plate');
  const spark = el('text', { x: 612, y: G - 16, class: 'hot', opacity: 0 }, svg, '');

  // far-end node with its three voltage-presence lamps
  box(svg, 846, 300, 136, 80, 'FAR-END NODE', 'W5500-EVB-Pico');
  const vp = [0, 1, 2].map((i) => {
    const c = el('circle', { cx: 868 + i * 30, cy: 364, r: 6, class: 'led on' }, svg);
    el('text', { x: 876 + i * 30, y: 368, class: 'q s' }, svg, 'ABC'[i]);
    return c;
  });

  // the process bus and the relay
  box(svg, 500, 26, 170, 52, 'SWITCH', 'process bus');
  const pi = box(svg, 760, 14, 222, 76, 'RELAY · PI 5', 'QNX 8.0');
  const piState = el('text', { x: 770, y: 78, class: 'b st' }, pi, 'watching');
  const bus = el('g', { class: 'bus' }, svg);
  const pSV = 'M288 164 V52 H760';
  const pVP = 'M982 340 H992 V122 H585 V52 H760';
  const pTRIP = 'M760 52 H288 V164';
  el('path', { d: 'M288 164 V52 H500', class: 'eth' }, bus);
  el('path', { d: 'M670 52 H760', class: 'eth' }, bus);
  el('path', { d: 'M982 340 H992 V122 H585 V78', class: 'eth' }, bus);
  el('text', { x: 300, y: 44, class: 'q s' }, svg, 'Ethernet, process bus');
  // the hardwired trip line: a pulse train, fast while closed is allowed, slow while it must open
  const hw = el('path', { d: 'M790 90 V150 H346 V164', class: 'hw' }, svg);
  el('text', { x: 410, y: 142, class: 'q s' }, svg, 'hardwired trip line, through an opto');
  const guide = (d: string) => el('path', { d, fill: 'none', stroke: 'none' }, svg);
  const gSV = guide(pSV), gVP = guide(pVP), gTRIP = guide(pTRIP);
  const pkts = el('g', {}, svg);

  // ---- state ----
  const S = { span: true, contact: true, piOn: true, locked: false, vpC: true, busy: false };
  let hwMode: 'fast' | 'slow' | 'static' = 'fast';

  function send(g: SVGPathElement, cls: string, dur: number, onDone?: () => void) {
    if (reduced) { onDone?.(); return; }
    const L = g.getTotalLength();
    const r = el('rect', { width: 10, height: 10, x: -5, y: -5, class: `pk ${cls}` }, pkts);
    const o = { t: 0 };
    gsap.to(o, { t: 1, duration: dur, ease: 'none', onUpdate: () => {
      const p = g.getPointAtLength(o.t * L);
      r.setAttribute('transform', `translate(${p.x} ${p.y})`);
    }, onComplete: () => { r.remove(); onDone?.(); } });
  }
  // steady traffic: sampled values to the relay, voltage presence from the far end
  let tick = 0;
  const traffic = window.setInterval(() => {
    if (!root.isConnected) { window.clearInterval(traffic); return; }
    if (root.closest('[hidden]') || document.hidden) return;
    tick++;
    if (S.piOn || tick % 2) send(gSV, 'sv', 1.1);
    if (tick % 2 === 0) send(gVP, S.vpC && S.contact ? 'vp' : 'vp miss', 1.6);
  }, 700);

  function paint() {
    const energised = S.contact;
    live.classList.toggle('dead', !energised);
    blades.forEach((b, i) => gsap.to(b, { attr: { x2: 356, y2: PH[i] - (S.contact ? 0 : 16) }, duration: reduced ? 0 : 0.18, ease: 'power2.out' }));
    ldClosed.classList.toggle('lit', S.contact);
    ldOpen.classList.toggle('lit', !S.contact);
    vp.forEach((c, i) => c.classList.toggle('on', energised && (i !== 2 || S.vpC)));
    beyondC.forEach((l) => l.classList.toggle('cut', !S.vpC));
    hwMode = !S.piOn ? 'static' : S.contact ? 'fast' : 'slow';
    hw.classList.remove('fast', 'slow', 'static');
    hw.classList.add(hwMode);
    pi.classList.toggle('off', !S.piOn);
    out('contact').textContent = S.contact ? 'Closed: the line is live' : 'Open: the line is dead';
    out('node').textContent = ['A', 'B', 'C'].map((p, i) => `${p} ${energised && (i !== 2 || S.vpC) ? 'present' : 'gone'}`).join(' · ');
    out('relay').textContent = !S.piOn ? 'No power' : S.locked ? 'Locked: will not close' : piState.textContent === 'booting' ? 'Starting' : piState.textContent === 'TRIP' ? 'Trip sent' : 'Watching F1';
    out('hw').textContent = hwMode === 'fast' ? 'An edge every 5 ms: may stay closed' : hwMode === 'slow' ? 'An edge every 20 ms: must be open' : 'No edges: the Pi is down';
    bDrop.disabled = !S.span || S.busy;
    bFix.disabled = S.span || S.busy || !S.piOn;
    bPower.disabled = S.busy;
    bPower.textContent = S.piOn ? 'Pull the Pi’s power' : 'Restore the Pi’s power';
  }
  function say(text: string, cls = '') {
    const li = document.createElement('li');
    if (cls) li.className = cls;
    li.textContent = text;
    log.appendChild(li);
    log.scrollTop = log.scrollHeight;
  }
  const wait = (s: number) => new Promise<void>((r) => window.setTimeout(r, reduced ? 60 : s * 1000));

  async function drop() {
    if (!S.span || S.busy) return;
    S.busy = true; paint();
    log.textContent = '';
    say('The latch lets go. Phase C parts in the middle of the span and both halves start to fall.');
    gsap.to(latch, { opacity: 0, duration: 0.2 });
    const fall = reduced ? 0 : 2.4; // shown slowed down so each step can be read
    gsap.to(left, { attr: { x2: 600, y2: G - 8 }, duration: fall, ease: 'power2.in' });
    gsap.to(right, { attr: { x1: 680, y1: G - 8 }, duration: fall, ease: 'power2.in' });
    left.classList.add('down'); right.classList.add('down');
    S.span = false;
    const t0 = performance.now();
    if (S.contact) {
      await wait(0.35);
      S.vpC = false; paint();
      say('Far-end node: phase C is gone at the end of the line. It says so on the process bus.');
      if (S.piOn) {
        await new Promise<void>((r) => send(gVP, 'vp miss', 0.9, r));
        piState.textContent = 'TRIP';
        setStatus('tripped');
        paint();
        say('Relay: the station still feeds C, the far end has lost it. The wire has parted: trip.', 'hot');
        send(gTRIP, 'trip', 0.8);
        hw.classList.remove('fast'); hw.classList.add('slow');
        await wait(0.85);
        S.contact = false; S.locked = true; paint();
        say('Station box: the trip arrives on Ethernet and the hardwired line agrees. The main contact opens. The line is dead.');
        piState.textContent = 'locked';
        setStatus('locked');
        say('Lock process: F1 is locked, written twice to disk. No close from anyone until the line proves whole.');
      } else {
        say('The relay has no power, so nobody decides. (With the Pi down the box has already opened: see the hardwired line.)');
      }
    } else {
      say('The station box already has the contact open, so the line was dead before the latch let go.');
    }
    const left2 = Math.max(0, fall * 1000 - (performance.now() - t0));
    await wait(left2 / 1000);
    spark.textContent = S.contact ? 'LIVE WIRE ON THE GROUND' : '';
    gsap.to(spark, { opacity: S.contact ? 1 : 0, duration: 0.2 });
    say(S.contact ? 'The wire lands live.' : 'The wire lands. I_plate reads no current: it landed dead.', S.contact ? 'hot' : 'ok');
    S.busy = false; paint();
  }

  async function power() {
    if (S.busy) return;
    S.busy = true;
    if (S.piOn) {
      S.piOn = false; piState.textContent = 'off'; paint();
      say('Power pulled from the Pi. The relay and the lock process stop.');
      await wait(0.6);
      if (S.contact) {
        S.contact = false; ldAlarm.classList.add('lit'); paint();
        say('Station box: no edges on the hardwired line for 40 ms. In fire season it opens on its own, alarm lamp on.');
      }
    } else {
      piState.textContent = 'booting'; S.piOn = true; paint();
      say('Power back. The Pi starts its processes.');
      await wait(1.2);
      ldAlarm.classList.remove('lit');
      if (S.locked) {
        piState.textContent = 'locked';
        say('Lock process: it reads its two checked copies from disk. F1 is still locked; the contact stays open.', 'ok');
      } else if (S.span) {
        piState.textContent = 'watching';
        S.contact = true;
        say('No lock on record and the line is whole: the relay gives the close permit and the contact closes.');
      } else {
        piState.textContent = 'watching';
        say('The span is down: no close permit.');
      }
    }
    S.busy = false; paint();
  }

  async function fix() {
    if (S.span || S.busy || !S.piOn) return;
    S.busy = true; paint();
    gsap.to(left, { attr: { x2: MID, y2: 266 }, duration: reduced ? 0 : 0.4, ease: 'expo.out' });
    gsap.to(right, { attr: { x1: MID, y1: 266 }, duration: reduced ? 0 : 0.4, ease: 'expo.out' });
    gsap.to(latch, { opacity: 1, duration: 0.2 });
    gsap.to(spark, { opacity: 0, duration: 0.2 });
    left.classList.remove('down'); right.classList.remove('down');
    S.span = true;
    say('Crew repairs the span.');
    await wait(0.5);
    say('Line check: the probe contact feeds each phase through 100 ohm; the far-end node sees all three.');
    S.vpC = true;
    await wait(0.6);
    say('Two crew confirm. The lock clears and the contact closes.', 'ok');
    S.locked = false; S.contact = true; piState.textContent = 'watching';
    setStatus('closed');
    S.busy = false; paint();
  }

  bDrop.addEventListener('click', drop);
  bPower.addEventListener('click', power);
  bFix.addEventListener('click', fix);
  // the latch itself is a button too
  latch.setAttribute('tabindex', '-1');
  latch.addEventListener('click', drop);
  paint();
  say('Bench powered from 24 V DC. F1 closed, all three phases present at the far end.');

  // the parts list
  const tb = root.querySelector<HTMLTableSectionElement>('[data-bom]');
  if (tb) {
    const clean = (s: string) => s.replace(/`/g, '');
    for (const r of site.bom as Record<string, string>[]) {
      const tr = document.createElement('tr');
      for (const k of ['item', 'qty', 'role in midair', 'connects to']) {
        const td = document.createElement('td');
        td.textContent = clean(r[k] ?? '');
        tr.appendChild(td);
      }
      tb.appendChild(tr);
    }
  }
}
