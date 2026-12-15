import { boot } from './shell';
import site from '../data/site.json';

const NS = 'http://www.w3.org/2000/svg';
function el<K extends keyof SVGElementTagNameMap>(tag: K, a: Record<string, string | number>, p: Element, text?: string) {
  const e = document.createElementNS(NS, tag);
  for (const k in a) e.setAttribute(k, String(a[k]));
  if (text) e.textContent = text;
  p.appendChild(e);
  return e;
}

// the loop, drawn as a one-line: four stations on a bus, the return path underneath
const svg = document.querySelector<SVGSVGElement>('[data-loop]')!;
const W = 1200, H = 230, xs = [120, 440, 760, 1080], y = 90;
svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
svg.setAttribute('data-draw', '');
const names = ['PROPOSE', 'VALIDATE', 'SEARCH', 'SHRINK + KEEP'];
const subs = ['families of events', 'physics checks', 'evolution strategy', 'regression suite'];
el('line', { x1: xs[0], y1: y, x2: xs[3], y2: y, class: 'ink' }, svg);
xs.forEach((x, i) => {
  el('circle', { cx: x, cy: y, r: 34, class: 'ink fill' }, svg);
  el('text', { x, y: y + 6, 'text-anchor': 'middle', class: 'big' }, svg, String(i + 1).padStart(2, '0'));
  el('text', { x, y: y - 50, 'text-anchor': 'middle' }, svg, names[i]);
  el('text', { x, y: y + 58, 'text-anchor': 'middle', class: 'q' }, svg, subs[i]);
  if (i < 3) el('path', { d: `M${x + 120} ${y - 7} l 14 7 l -14 7`, class: 'ink' }, svg);
});
// rejected families leave the bus at validate
el('path', { d: `M${xs[1]} ${y + 34} v 0`, class: 'ink' }, svg);
el('path', { d: `M${xs[3]} ${y + 70} V ${H - 20} H ${xs[0]} V ${y + 70}`, class: 'ink', 'stroke-dasharray': '6 5' }, svg);
el('text', { x: (xs[0] + xs[3]) / 2, y: H - 28, 'text-anchor': 'middle', class: 'q' }, svg, 'every kept case runs again on each change to the detector');

// every case
const list = document.querySelector<HTMLElement>('[data-case-list]')!;
const word: Record<string, string> = { air: 'dead before ground', ground: 'landed live', missed: 'missed', false_trip: 'false trip', ok: 'no trip, correct' };
for (const c of site.storm.cases) {
  const d = document.createElement('article');
  d.className = `case ${c.fixed ? 'fixed' : 'fail'}`;
  d.id = c.id;
  d.innerHTML = `
    <header><span class="cid">${c.id}</span><span class="label">${c.family.replace(/_/g, ' ')}</span></header>
    <dl>
      <div><dt>Expected</dt><dd>${c.expected === 'break' ? 'a break' : 'no break'}</dd></div>
      <div><dt>When found</dt><dd>${word[c.outcome_when_found] ?? c.outcome_when_found}</dd></div>
      <div><dt>Now</dt><dd class="now">${word[c.outcome_now] ?? c.outcome_now}</dd></div>
    </dl>
    ${c.why_not_fixed ? `<p class="why">${c.why_not_fixed}</p>` : ''}`;
  list.appendChild(d);
}

// changes
const ch = document.querySelector<HTMLElement>('[data-changes]')!;
for (const c of site.storm.changes) {
  const tr = document.createElement('tr');
  tr.innerHTML = `<td class="mono">${c.where}</td><td>${c.what}</td><td class="mono">${c.cases.map((id) => `<a href="#${id}">${id}</a>`).join(' ')}</td>`;
  ch.appendChild(tr);
}

// held-out before and after
type Run = { air: number; breaks: number; false_trips: number };
const ho = document.querySelector<HTMLElement>('[data-ho]')!;
const label: Record<string, string> = { full: 'MIDAIR with far-end nodes', single: 'MIDAIR single-ended', base_46bc: 'baseline I2/I1', base_51: 'baseline 51/51N' };
for (const key of ['ieee34/full', 'ieee34/single', 'ieee34/base_46bc', 'ieee34/base_51', 'ieee123/full', 'ieee123/single', 'ieee123/base_46bc', 'ieee123/base_51']) {
  const r = (site.storm_heldout as Record<string, { before: Run; after: Run }>)[key];
  if (!r) continue;
  const [feeder, build] = key.split('/');
  const tr = document.createElement('tr');
  if (build === 'full') tr.className = 'us';
  tr.innerHTML = `<td>${feeder.toUpperCase().replace('IEEE', 'IEEE ')} · ${label[build]}</td><td class="n">${r.before.air}/${r.before.breaks}</td><td class="n">${r.after.air}/${r.after.breaks}</td><td class="n">${r.before.false_trips}</td><td class="n">${r.after.false_trips}</td>`;
  ho.appendChild(tr);
}

boot();
