// FAQ: open the answer named in the address, and a filterable glossary.
import { boot } from './shell';
import site from '../data/site.json';
import { GLOSSARY } from '../data/glossary';

boot();

const esc = (s: string) => s.replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]!);
const slug = (s: string) => s.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
const L = site.limits as Record<string, number>;
document.querySelectorAll<HTMLElement>('[data-lim]').forEach((e) => (e.textContent = String(L[e.dataset.lim!])));

const gl = document.querySelector<HTMLElement>('[data-gl]')!;
gl.innerHTML = [...GLOSSARY].sort((a, b) => a.t.localeCompare(b.t)).map((g) => `
  <div id="g-${slug(g.t)}"><dt>${esc(g.t)}${g.aka ? ` <span class="gl-aka">${esc(g.aka)}</span>` : ''}</dt><dd>${esc(g.d)}${g.see ? ` <a class="link" href="${g.see}">See it</a>` : ''}</dd></div>`).join('');
const items = [...gl.querySelectorAll<HTMLElement>(':scope > div')];
const q = document.querySelector<HTMLInputElement>('[data-gl-q]')!;
const count = document.querySelector<HTMLElement>('[data-gl-count]')!;
function filter() {
  const w = q.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
  let n = 0;
  items.forEach((it) => { const ok = w.every((x) => it.textContent!.toLowerCase().includes(x)); it.hidden = !ok; if (ok) n++; });
  count.textContent = n === items.length ? `${n} terms` : n ? `${n} of ${items.length} terms` : 'No term matches. Try a shorter word.';
}
q.addEventListener('input', filter);
filter();

function openHash() {
  const t = location.hash && document.getElementById(decodeURIComponent(location.hash.slice(1)));
  if (!t) return;
  if (t instanceof HTMLDetailsElement) t.open = true;
  if (t.parentElement === gl) { t.classList.add('hit'); setTimeout(() => t.classList.remove('hit'), 2400); }
}
openHash();
window.addEventListener('hashchange', openHash);
