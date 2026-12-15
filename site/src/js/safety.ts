// Safety case: hazard log, requirements matrix with filters, static and walk checks. All from site.json.
import { boot } from './shell';
import site from '../data/site.json';
import { mountMotif } from './motif';

boot();
mountMotif();

const esc = (s: string) => s.replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]!);
// markdown-ish: `code` and **bold** only
const md = (s: string) => esc(s).replace(/`([^`]+)`/g, '<code>$1</code>').replace(/\*\*([^*]+)\*\*/g, '<b>$1</b>');

type Hz = Record<string, string>;
const hz = site.hazards as Hz[];
const rq = site.requirements as { group: string; id: string; requirement: string; test: string }[];

document.querySelector('[data-n-haz]')!.textContent = String(hz.length);
document.querySelector('[data-n-req]')!.textContent = String(rq.length);

// ---- hazards
const hzBox = document.querySelector<HTMLElement>('[data-hazards]')!;
hzBox.innerHTML = hz.map((h) => `
  <details class="hz-i" id="${esc(h['#'])}">
    <summary><span class="hz-id">${esc(h['#'])}</span><span class="hz-t">${md(h.hazard)}</span><span class="hz-x" aria-hidden="true"></span></summary>
    <dl>
      <div><dt>Cause</dt><dd>${md(h.cause)}</dd></div>
      <div><dt>What MIDAIR does</dt><dd>${md(h.mitigation)}</dd></div>
      <div><dt>Test and evidence</dt><dd>${md(h['test (evidence)'])}</dd></div>
    </dl>
  </details>`).join('');
const openHash = () => {
  const t = location.hash && document.getElementById(location.hash.slice(1));
  if (t instanceof HTMLDetailsElement) t.open = true;
};
openHash();
window.addEventListener('hashchange', openHash);

// ---- requirements
const groups = [...new Set(rq.map((r) => r.group))];
const chips = document.querySelector<HTMLElement>('[data-req-chips]')!;
const body = document.querySelector<HTMLElement>('[data-req-body]')!;
const q = document.querySelector<HTMLInputElement>('[data-req-q]')!;
const count = document.querySelector<HTMLElement>('[data-req-count]')!;
let group = 'All';
chips.innerHTML = ['All', ...groups].map((g) => `<button type="button" class="fchip" aria-pressed="${g === 'All'}" data-g="${esc(g)}">${esc(g)} <span>${g === 'All' ? rq.length : rq.filter((r) => r.group === g).length}</span></button>`).join('');
body.innerHTML = rq.map((r) => {
  const target = /\*\*target\*\*/.test(r.test);
  return `<tr id="r-${esc(r.id)}" data-g="${esc(r.group)}"><th scope="row" class="mono">${esc(r.id)}</th><td class="rq-g">${esc(r.group)}</td><td class="rq-r">${md(r.requirement)}${target ? ' <span class="tag-t">target</span>' : ''}</td><td class="rq-test"><span class="rq-tl">Test </span>${md(r.test.replace(/\s*\(\*\*target\*\*\)/, ''))}</td></tr>`;
}).join('');
const rows = [...body.querySelectorAll<HTMLTableRowElement>('tr')];
function filter() {
  const words = q.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
  let n = 0;
  rows.forEach((tr) => {
    const ok = (group === 'All' || tr.dataset.g === group) && words.every((w) => tr.textContent!.toLowerCase().includes(w));
    tr.hidden = !ok;
    if (ok) n++;
  });
  count.textContent = n === rows.length ? `${n} requirements` : n ? `${n} of ${rows.length} requirements` : 'No requirement matches. Try fewer words, or the All filter.';
}
chips.addEventListener('click', (e) => {
  const b = (e.target as HTMLElement).closest<HTMLButtonElement>('button[data-g]');
  if (!b) return;
  group = b.dataset.g!;
  chips.querySelectorAll('button').forEach((x) => x.setAttribute('aria-pressed', String(x === b)));
  filter();
});
q.addEventListener('input', filter);
filter();
const hitRow = () => {
  const row = location.hash && document.getElementById(location.hash.slice(1));
  if (!(row instanceof HTMLTableRowElement)) return;
  rows.forEach((r) => r.classList.remove('hit'));
  if (row.hidden) { group = 'All'; q.value = ''; chips.querySelectorAll('button').forEach((x) => x.setAttribute('aria-pressed', String(x.dataset.g === 'All'))); filter(); }
  row.classList.add('hit');
  row.scrollIntoView({ block: 'center' });
};
hitRow();
window.addEventListener('hashchange', hitRow);

// ---- checks
const list = (sel: string, nSel: string, c: { checks: { check: string; pass: boolean }[]; passed: number; total: number }) => {
  document.querySelector(nSel)!.textContent = `${c.passed}/${c.total}`;
  document.querySelector(sel)!.innerHTML = c.checks.map((k) => `<li class="${k.pass ? 'ok' : 'bad'}"><span class="ck-m" aria-label="${k.pass ? 'pass' : 'fail'}">${k.pass ? 'pass' : 'FAIL'}</span>${md(k.check.replace(/ -> /g, ' → '))}</li>`).join('');
};
list('[data-ck-pol]', '[data-ck-pol-n]', site.policy);
list('[data-ck-lock]', '[data-ck-lock-n]', site.lockout);
