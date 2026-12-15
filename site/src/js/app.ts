// The workspace: every tool in one place. Each tool is mounted the first time it is opened, so it
// measures its real size; the address (#margin, #records ...) names the open tool.
import { lampLocked, setStatus } from './shell';
import { mountFall } from './fall';
import { mountMargin, mountPlanner, mountRecords } from './tools-kit';
import { mountFaults, mountTag } from './survives-kit';
import { mountGate } from './hood-kit';
import { mountCaseList } from './storm-kit';
import { mountBench } from './bench-kit';
import { mountReal } from './real-kit';

const MOUNT: Record<string, () => void> = {
  real: mountReal,
  fall: () => mountFall(document.querySelector<HTMLElement>('[data-fall]')!),
  bench: mountBench,
  margin: mountMargin,
  planner: mountPlanner,
  records: mountRecords,
  gate: mountGate,
  crash: mountFaults,
  close: mountTag,
  storm: mountCaseList,
};
const panels = [...document.querySelectorAll<HTMLElement>('[data-tool]')];
const links = [...document.querySelectorAll<HTMLAnchorElement>('[data-go]')];
const main = document.querySelector<HTMLElement>('.ws-main')!;
const now = document.querySelector<HTMLElement>('[data-ws-now]')!;
const mounted = new Set<string>();

if (lampLocked()) setStatus('locked');

function show(id: string, focus = false) {
  if (!MOUNT[id]) id = 'real';
  for (const p of panels) p.hidden = p.dataset.tool !== id;
  for (const a of links) {
    if (a.dataset.go === id) a.setAttribute('aria-current', 'page');
    else a.removeAttribute('aria-current');
  }
  const name = links.find((a) => a.dataset.go === id)?.querySelector('.t')?.textContent ?? '';
  now.textContent = name;
  document.title = `${name} · MIDAIR workspace`;
  if (!mounted.has(id)) {
    mounted.add(id);
    try { MOUNT[id](); } catch (e) { console.error(e); }
  } else {
    window.dispatchEvent(new Event('resize')); // let a drawing that was hidden fit its space again
  }
  main.scrollTop = 0;
  window.scrollTo(0, 0);
  links.find((a) => a.dataset.go === id)?.scrollIntoView({ block: 'nearest', inline: 'center' });
  if (focus) main.focus({ preventScroll: true });
}

window.addEventListener('hashchange', () => show(location.hash.slice(1), true));
show(location.hash.slice(1));

// arrow keys move through the tool list
document.querySelector('.ws-nav')!.addEventListener('keydown', (e) => {
  const k = (e as KeyboardEvent).key;
  if (!['ArrowDown', 'ArrowUp', 'ArrowLeft', 'ArrowRight'].includes(k)) return;
  const all = [...document.querySelectorAll<HTMLAnchorElement>('.ws-nav a')];
  const i = all.indexOf(document.activeElement as HTMLAnchorElement);
  if (i < 0) return;
  e.preventDefault();
  all[(i + (k === 'ArrowDown' || k === 'ArrowRight' ? 1 : -1) + all.length) % all.length].focus();
});
