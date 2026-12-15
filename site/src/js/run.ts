import { boot, gsap, reduced } from './shell';
import { mountMotif } from './motif';

// copy buttons on command blocks
document.querySelectorAll<HTMLButtonElement>('[data-copy]').forEach((b) =>
  b.addEventListener('click', async () => {
    const code = b.parentElement?.querySelector('code')?.textContent ?? '';
    try { await navigator.clipboard.writeText(code); b.textContent = 'Copied'; } catch { b.textContent = 'Select and copy'; }
    setTimeout(() => (b.textContent = 'Copy'), 1400);
  }),
);

// the bench, as a line-construction drawing
const NS = 'http://www.w3.org/2000/svg';
function el<K extends keyof SVGElementTagNameMap>(tag: K, a: Record<string, string | number>, p: Element, text?: string) {
  const e = document.createElementNS(NS, tag);
  for (const k in a) e.setAttribute(k, String(a[k]));
  if (text) e.textContent = text;
  p.appendChild(e);
  return e;
}
const svg = document.querySelector<SVGSVGElement>('[data-rig]')!;
svg.setAttribute('viewBox', '0 0 640 300');
const G = 250;
el('line', { x1: 0, y1: G, x2: 640, y2: G, class: 'ink' }, svg);
// station box
el('rect', { x: 14, y: 120, width: 96, height: 70, class: 'ink fill' }, svg);
el('text', { x: 22, y: 146 }, svg, 'STATION');
el('text', { x: 22, y: 164, class: 'q' }, svg, 'STM32H743');
// relay
el('rect', { x: 14, y: 30, width: 96, height: 50, class: 'ink fill' }, svg);
el('text', { x: 22, y: 54 }, svg, 'RELAY');
el('text', { x: 22, y: 70, class: 'q' }, svg, 'Pi 5 · QNX');
el('line', { x1: 62, y1: 80, x2: 62, y2: 120, class: 'hair', 'stroke-dasharray': '3 3' }, svg);
// poles
const poles = [200, 380, 560];
poles.forEach((x) => { el('line', { x1: x, y1: 70, x2: x, y2: G, class: 'ink' }, svg); el('line', { x1: x - 30, y1: 80, x2: x + 30, y2: 80, class: 'ink' }, svg); });
const ph = [86, 98, 110];
ph.forEach((y, i) => {
  el('line', { x1: 110, y1: 150 + i * 10, x2: 150, y2: 150 + i * 10, class: 'hair' }, svg);
  el('path', { d: `M150 ${150 + i * 10} L${poles[0]} ${y}`, class: 'hair' }, svg);
  if (i !== 2) el('path', { d: `M${poles[0]} ${y} Q ${(poles[0] + poles[1]) / 2} ${y + 10} ${poles[1]} ${y}`, class: 'ink' }, svg);
  el('path', { d: `M${poles[1]} ${y} Q ${(poles[1] + poles[2]) / 2} ${y + 10} ${poles[2]} ${y}`, class: 'ink' }, svg);
});
// the breakable phase C span, in two halves
const left = el('line', { x1: poles[0], y1: 110, x2: 290, y2: 116, class: 'ink phc' }, svg);
const right = el('line', { x1: 290, y1: 116, x2: poles[1], y2: 110, class: 'ink phc' }, svg);
el('rect', { x: 250, y: G - 6, width: 80, height: 6, class: 'plate' }, svg);
el('text', { x: 250, y: G + 22, class: 'q' }, svg, 'ground plate');
el('text', { x: 262, y: 138, class: 'q' }, svg, 'latch');
// far-end nodes
[[poles[1], 'NODE'], [poles[2], 'NODE']].forEach(([x]) => {
  el('rect', { x: (x as number) + 8, y: 130, width: 56, height: 36, class: 'ink fill' }, svg);
  el('text', { x: (x as number) + 14, y: 152 }, svg, 'NODE');
});
el('text', { x: poles[1] + 8, y: 186, class: 'q' }, svg, 'far-end nodes');
el('text', { x: poles[1] + 8, y: 202, class: 'q' }, svg, 'RP2040 + W5500');

let down = false;
const btn = document.querySelector<HTMLButtonElement>('[data-latch]')!;
btn.addEventListener('click', () => {
  if (!down) {
    // each half hangs from its insulator and swings to the plate; gravity, hard stop
    const d = reduced ? 0 : 0.5;
    gsap.to(left, { attr: { x2: 262, y2: G - 6 }, duration: d, ease: 'power2.in' });
    gsap.to(right, { attr: { x1: 318, y1: G - 6 }, duration: d, ease: 'power2.in' });
    btn.textContent = 'Repair the span';
    left.classList.add('down'); right.classList.add('down');
  } else {
    gsap.to(left, { attr: { x2: 290, y2: 116 }, duration: reduced ? 0 : 0.26, ease: 'expo.out' });
    gsap.to(right, { attr: { x1: 290, y1: 116 }, duration: reduced ? 0 : 0.26, ease: 'expo.out' });
    btn.textContent = 'Release the latch';
    left.classList.remove('down'); right.classList.remove('down');
  }
  down = !down;
});

boot();
mountMotif();
