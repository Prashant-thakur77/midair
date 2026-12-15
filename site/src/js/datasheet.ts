// Datasheet: limits from the C headers, processes and BOM from the repository, and a print button.
import { boot } from './shell';
import site from '../data/site.json';
import { mountMotif } from './motif';

boot();
mountMotif();

const esc = (s: string) => s.replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]!);
const md = (s: string) => esc(s).replace(/`([^`]+)`/g, '<code>$1</code>');
const L = site.limits as Record<string, number>;
document.querySelectorAll<HTMLElement>('[data-lim]').forEach((e) => (e.textContent = L[e.dataset.lim!].toLocaleString('en-US')));

const DOES: Record<string, string> = {
  lockoutd: 'owns the breakers and the lock file; trips, the close rules, the hardwired trip line',
  samplerd: 'receives sampled values from the process bus; one ring per feeder',
  feederd: 'one per feeder: phasors, overcurrent, the break detector, trip requests',
  edged: 'far-end node set-up and freshness per feeder',
  linecheck: 'the pre-close line test, only when the lock asks',
  recorder: 'history per feeder; COMTRADE and event.json',
  crewd: 'the crew screen and close requests',
  labeller: 'on-device model: advice for the crew ticket; cannot reach the breaker',
};
document.querySelector('[data-ds-procs]')!.innerHTML = site.processes
  .map((p) => `<tr><th scope="row" class="mono">${esc(p.name)}</th><td class="mono">${p.prio}</td><td class="mono">${esc(String(p.cores))}</td><td>${esc(DOES[p.name] || '')}</td></tr>`)
  .join('');
document.querySelector('[data-ds-bom]')!.innerHTML = (site.bom as Record<string, string>[])
  .map((b) => `<tr><td>${md(b.item)}</td><td class="mono">${esc(b.qty)}</td><td>${md(b['role in midair'])}</td></tr>`)
  .join('');
document.querySelector('[data-print]')!.addEventListener('click', () => window.print());
