import { boot } from './shell';
import { mountMotif } from './motif';
import { drawCoverage } from './parts';
import claims from '../data/claims.json';

boot();
document.querySelectorAll<SVGSVGElement>('[data-cov]').forEach((s) => drawCoverage(s, s.dataset.cov as 'ieee34' | 'ieee123'));

// ---- every number: the claims file, with the evidence folder each one is recomputed from
{
  const esc = (s: string) => s.replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]!);
  const all = Object.entries(claims as Record<string, string>);
  const dir = (k: string) => k.split('.')[0];
  const dirs = [...new Set(all.map(([k]) => dir(k)))];
  const body = document.querySelector<HTMLElement>('[data-nb-body]')!;
  const chips = document.querySelector<HTMLElement>('[data-nb-chips]')!;
  const q = document.querySelector<HTMLInputElement>('[data-nb-q]')!;
  const count = document.querySelector<HTMLElement>('[data-nb-count]')!;
  let only = 'All';
  chips.innerHTML = ['All', ...dirs].map((d) => `<button type="button" class="fchip" aria-pressed="${d === 'All'}" data-d="${d}">${d} <span>${d === 'All' ? all.length : all.filter(([k]) => dir(k) === d).length}</span></button>`).join('');
  body.innerHTML = all.map(([k, v]) => `<tr id="n-${esc(k)}" data-d="${dir(k)}"><th scope="row" class="mono">${esc(k)}</th><td class="nb-v">${esc(v)}</td><td class="mono nb-src">evidence/${dir(k)}/</td></tr>`).join('');
  const rows = [...body.querySelectorAll<HTMLTableRowElement>('tr')];
  const run = () => {
    const w = q.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
    let n = 0;
    rows.forEach((tr) => { const ok = (only === 'All' || tr.dataset.d === only) && w.every((x) => tr.textContent!.toLowerCase().includes(x)); tr.hidden = !ok; if (ok) n++; });
    count.textContent = n === rows.length ? `${n} figures` : n ? `${n} of ${rows.length} figures` : (only === 'All' ? 'No figure matches. Try part of a key, like p50 or soak.' : `No figure in evidence/${only}/ matches. Choose All to search every folder.`);
  };
  chips.addEventListener('click', (e) => {
    const b = (e.target as HTMLElement).closest<HTMLButtonElement>('button[data-d]');
    if (!b) return;
    only = b.dataset.d!;
    chips.querySelectorAll('button').forEach((x) => x.setAttribute('aria-pressed', String(x === b)));
    run();
  });
  q.addEventListener('input', run);
  run();
  const hit = () => {
    const id = decodeURIComponent(location.hash.slice(1));
    const r = id.startsWith('n-') && document.getElementById(id);
    if (!r) return;
    rows.forEach((x) => x.classList.remove('hit'));
    r.classList.add('hit');
    r.scrollIntoView({ block: 'center' });
  };
  hit();
  window.addEventListener('hashchange', hit);
}
mountMotif();
