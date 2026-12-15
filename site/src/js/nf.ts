import { boot, gsap, reduced } from './shell';

const NS = 'http://www.w3.org/2000/svg';
function el<K extends keyof SVGElementTagNameMap>(tag: K, a: Record<string, string | number>, p: Element, text?: string) {
  const e = document.createElementNS(NS, tag);
  for (const k in a) e.setAttribute(k, String(a[k]));
  if (text) e.textContent = text;
  p.appendChild(e);
  return e;
}
const svg = document.querySelector<SVGSVGElement>('[data-nf]')!;
// laid out in screen pixels on a phone, so the A, B, C labels keep their size
const cw = svg.parentElement?.clientWidth || 900;
const W = cw < 700 ? Math.max(320, Math.round(cw)) : 900;
svg.setAttribute('viewBox', `0 0 ${W} 260`);
const G = 240, L = W < 900 ? 40 : 120, R = W < 900 ? W - 80 : 780;
el('line', { x1: 0, y1: G, x2: W, y2: G, class: 'ink' }, svg);
for (const x of [L, R]) { el('line', { x1: x, y1: 40, x2: x, y2: G, class: 'ink' }, svg); el('line', { x1: x - 50, y1: 52, x2: x + 50, y2: 52, class: 'ink' }, svg); }
const ys = [58, 72];
const labels = ['C', 'B', 'A']; // the same order as the home scene: the broken phase, A, hangs lowest
ys.forEach((y, i) => { el('path', { d: `M${L} ${y} Q ${(L + R) / 2} ${y + 26} ${R} ${y}`, class: 'ink' }, svg); el('text', { x: R + 58, y: y + 4 }, svg, labels[i]); });
// phase A parted: each half hangs from its insulator
el('path', { d: `M${L} 86 Q ${L + 30} 160 ${L + 70} ${G - 4}`, class: 'ink red' }, svg);
el('path', { d: `M${R} 86 Q ${R - 40} 170 ${R - 110} ${G - 4}`, class: 'ink red dead' }, svg);
el('text', { x: R + 58, y: 90 }, svg, 'A');
const probes = labels.map((_, i) => el('circle', { cx: R + 30, cy: [58, 72, 86][i], r: 5, class: 'probe' }, svg));

const out = document.querySelector<HTMLElement>('[data-nf-out]')!;
const btn = document.querySelector<HTMLButtonElement>('[data-nf-check]')!;
btn.addEventListener('click', async () => {
  btn.disabled = true;
  const res: string[] = [];
  for (let i = 0; i < 3; i++) {
    const ok = i < 2;
    probes[i].setAttribute('class', `probe ${ok ? 'ok' : 'no'}`);
    if (!reduced) gsap.fromTo(probes[i], { attr: { r: 9 } }, { attr: { r: 5 }, duration: 0.09, ease: 'expo.out' });
    res.push(`phase ${labels[i]} ${ok ? 'ok' : 'missing'}`);
    out.textContent = `Line check: ${res.join(' · ')}`;
    await new Promise((r) => setTimeout(r, reduced ? 0 : 260));
  }
  out.textContent = `Line check: ${res.join(' · ')}. This page stays dead. Take a live feeder below.`;
  btn.disabled = false;
});

boot();
