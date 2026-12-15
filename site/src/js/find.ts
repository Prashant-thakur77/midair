// Site search: pages, sections, the glossary, every requirement and hazard, every storm case and every
// published number with its key. Built in the browser from the same data the pages use; no server.
import site from '../data/site.json';
import claims from '../data/claims.json';
import { GLOSSARY } from '../data/glossary';

type Item = { k: string; t: string; x?: string; href: string; s: string };

const PAGES: [string, string, string][] = [
  ['/', 'The fall', 'Drop the wire and watch the relay beat it'],
  ['/how-it-works/', 'How it works', 'One break, from the first sample to the refused close'],
  ['/evidence/', 'Evidence', 'Held-out feeders, baselines, misses, the blind zone and the coverage maps'],
  ['/survives/', 'Survives', 'Fault campaign, the danger tag, the lock through a power cut'],
  ['/storm-maker/', 'Storm-maker', 'The search for events that fool the relay, and every case it found'],
  ['/under-the-hood/', 'Under the hood', 'Processes, priorities, cores, the /dev/breaker gate, where the QNX calls are'],
  ['/run-it/', 'Run it', 'Commands for the host demo, QEMU, the Pi 5 and the low-voltage rig'],
  ['/tools/', 'Tools', 'Fall-time margin calculator, far-end node planner, event record viewer'],
  ['/tools/#margin', 'Fall-time margin calculator', 'Will the breaker open before the wire lands? Height, relay time, breaker time, link delay'],
  ['/tools/#planner', 'Far-end node planner', 'Place nodes on the IEEE 34 feeder and see which spans are covered'],
  ['/tools/#records', 'Event record viewer', 'A recorded break and a motor start, sample by sample'],
  ['/safety/', 'Safety case', 'Requirements, hazards and the test that shows each one'],
  ['/datasheet/', 'Datasheet', 'One printable page for an evaluation file'],
  ['/faq/', 'FAQ and glossary', 'Questions a utility asks, and the words used on this site'],
];

let items: Item[] | null = null;
function build(): Item[] {
  const out: Item[] = [];
  const add = (k: string, t: string, href: string, x = '') => out.push({ k, t, x, href, s: `${t} ${x} ${k}`.toLowerCase() });
  for (const [href, t, x] of PAGES) add('page', t, href, x);
  for (const g of GLOSSARY) add('term', g.aka ? `${g.t} (${g.aka})` : g.t, `/faq/#g-${slug(g.t)}`, g.d);
  for (const r of site.requirements as Record<string, string>[]) add(r.id, strip(r.requirement), `/safety/#r-${r.id}`, `${r.group} requirement`);
  for (const h of site.hazards as Record<string, string>[]) add(h['#'], strip(h.hazard), `/safety/#${h['#']}`, `Hazard · ${strip(h.mitigation).slice(0, 110)}…`);
  for (const c of site.storm.cases) add(c.id, `Storm case ${c.id}: ${c.family.replace(/_/g, ' ')}`, `/storm-maker/#${c.id}`, c.fixed ? 'fixed' : 'still fails');
  for (const [key, v] of Object.entries(claims as Record<string, string>)) add('number', `${v}`, `/evidence/#n-${key}`, `${key} · recomputed from evidence/`);
  return out;
}
const slug = (s: string) => s.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
const strip = (s: string) => s.replace(/`/g, '').replace(/\*\*/g, '');
const esc = (s: string) => s.replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]!);
function mark(s: string, q: string[]) {
  let h = esc(s);
  for (const w of q) if (w.length > 1) h = h.replace(new RegExp(`(${w.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')})`, 'ig'), '<mark>$1</mark>');
  return h;
}

let box: HTMLElement | null = null;
let last: HTMLElement | null = null;
export function openFind() {
  items ??= build();
  if (!box) box = make();
  last = document.activeElement as HTMLElement;
  box.hidden = false;
  document.documentElement.style.overflow = 'hidden';
  const input = box.querySelector('input')!;
  input.value = '';
  render('');
  input.focus();
}
function close() {
  if (!box) return;
  box.hidden = true;
  document.documentElement.style.overflow = '';
  last?.focus();
}
let sel = 0;
function render(q: string) {
  const list = box!.querySelector<HTMLElement>('.find-list')!;
  const words = q.toLowerCase().split(/\s+/).filter(Boolean);
  const hits = !words.length ? items!.filter((i) => i.k === 'page') : items!.filter((i) => words.every((w) => i.s.includes(w))).slice(0, 40);
  sel = 0;
  list.innerHTML = hits.length
    ? hits.map((h, n) => `<li><a href="${h.href}" class="${n === 0 ? 'on' : ''}"><span class="k">${esc(h.k)}</span><span>${mark(h.t, words)}${h.x ? `<span class="x">${mark(h.x, words)}</span>` : ''}</span></a></li>`).join('')
    : `<li class="find-empty">Nothing matches "${esc(q)}". Try a word like breaker, lock, GOOSE, R007 or false trips.</li>`;
  box!.querySelector('[data-find-n]')!.textContent = `${hits.length} ${hits.length === 1 ? 'result' : 'results'}`;
}
function move(d: number) {
  const as = box!.querySelectorAll<HTMLAnchorElement>('.find-list a');
  if (!as.length) return;
  as[sel]?.classList.remove('on');
  sel = (sel + d + as.length) % as.length;
  as[sel].classList.add('on');
  as[sel].scrollIntoView({ block: 'nearest' });
}
function make() {
  const el = document.createElement('div');
  el.className = 'find';
  el.hidden = true;
  el.innerHTML = `<div class="find-card" role="dialog" aria-modal="true" aria-label="Search the site">
    <div class="find-in"><label class="label" for="find-q">Search</label><input id="find-q" type="search" autocomplete="off" spellcheck="false" placeholder="breaker, lock file, GOOSE, R007, false trips…" aria-controls="find-list"><button class="btn ghost" type="button" data-find-close><span class="kb-only">Esc</span><span class="touch-only">Close</span></button></div>
    <ul class="find-list" id="find-list" role="list"></ul>
    <div class="find-foot"><span data-find-n></span><span class="kb-only">↑ ↓ to move · Enter to open · Esc to close</span></div></div>`;
  document.body.appendChild(el);
  const input = el.querySelector('input')!;
  input.addEventListener('input', () => render(input.value.trim()));
  el.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') { e.preventDefault(); close(); }
    else if (e.key === 'ArrowDown') { e.preventDefault(); move(1); }
    else if (e.key === 'ArrowUp') { e.preventDefault(); move(-1); }
    else if (e.key === 'Enter' && document.activeElement === input) { const a = el.querySelectorAll<HTMLAnchorElement>('.find-list a')[sel]; if (a) { e.preventDefault(); a.click(); } }
    else if (e.key === 'Tab') { // keep focus inside the card
      const f = Array.from(el.querySelectorAll<HTMLElement>('input, button, .find-list a'));
      const i = f.indexOf(document.activeElement as HTMLElement);
      if (e.shiftKey && i <= 0) { e.preventDefault(); f[f.length - 1].focus(); } else if (!e.shiftKey && i === f.length - 1) { e.preventDefault(); f[0].focus(); }
    }
  });
  el.addEventListener('click', (e) => {
    if (e.target === el || (e.target as HTMLElement).closest('[data-find-close]')) close();
    if ((e.target as HTMLElement).closest('.find-list a')) setTimeout(close, 0);
  });
  return el;
}
