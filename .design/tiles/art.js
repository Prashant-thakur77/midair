// Art kit: line-construction drawings in code. Every piece takes colour from CSS variables.
const NS = 'http://www.w3.org/2000/svg';
function el(tag, attrs, parent) { const e = document.createElementNS(NS, tag); for (const k in attrs) e.setAttribute(k, attrs[k]); if (parent) parent.appendChild(e); return e; }
// Catenary sag between two points (approximated as a parabola), returns path d
function span(x1, y1, x2, y2, sag) { const mx = (x1 + x2) / 2, my = (y1 + y2) / 2 + sag * 2; return `M${x1},${y1} Q${mx},${my} ${x2},${y2}`; }
// One pole with crossarm, three pin insulators, a tag and a ground line. Returns insulator tops.
function pole(g, x, ground, h, opts = {}) {
  const top = ground - h, arm = top + 14, w = opts.arm || 92;
  el('path', { d: `M${x - 5},${ground} L${x - 3.5},${top} L${x + 3.5},${top} L${x + 5},${ground}`, class: 'ink fillp' }, g);
  el('rect', { x: x - w / 2, y: arm, width: w, height: 7, class: 'ink fillp' }, g);
  el('path', { d: `M${x - 26},${arm + 7} L${x - 3},${arm + 30} M${x + 26},${arm + 7} L${x + 3},${arm + 30}`, class: 'ink thin' }, g);
  const tops = [];
  for (const dx of [-w / 2 + 8, -12, w / 2 - 8]) {
    const ix = x + dx, iy = arm;
    el('path', { d: `M${ix - 6},${iy} L${ix - 4},${iy - 5} L${ix - 7},${iy - 7} L${ix - 4},${iy - 11} L${ix + 4},${iy - 11} L${ix + 7},${iy - 7} L${ix + 4},${iy - 5} L${ix + 6},${iy} Z`, class: 'ink fillg' }, g);
    tops.push([ix, iy - 12]);
  }
  // pole tag
  el('rect', { x: x - 7, y: ground - 46, width: 14, height: 9, rx: 2, class: 'ink thin fillt' }, g);
  // ground hatch
  for (let i = -3; i <= 3; i++) el('path', { d: `M${x + i * 7},${ground} l-6,7`, class: 'ink hair' }, g);
  return tops;
}
// Callout bubble with number keyed to a parts list
function callout(g, x, y, tx, ty, n) {
  el('path', { d: `M${x},${y} L${tx},${ty}`, class: 'ink hair' }, g);
  el('circle', { cx: tx, cy: ty, r: 10, class: 'ink thin fillp' }, g);
  const t = el('text', { x: tx, y: ty + 4, 'text-anchor': 'middle', class: 'mono callno' }, g); t.textContent = n;
}
window.drawSpan = function (svg, { broken = 0, t = 0 } = {}) {
  // broken: 0 none, 1 break on phase C. t: 0..1 fall progress (quadratic)
  svg.innerHTML = '';
  const W = 900, G = 330; svg.setAttribute('viewBox', `0 0 ${W} 380`);
  const g = el('g', {}, svg);
  el('path', { d: `M0,${G} L${W},${G}`, class: 'ink thin' }, g);
  const a = pole(g, 150, G, 250), b = pole(g, 750, G, 250);
  for (let i = 0; i < 3; i++) {
    const [x1, y1] = a[i], [x2, y2] = b[i];
    if (broken && i === 2) {
      const bx = 560, by = y1 + 52 * (1 - Math.pow((bx - 450) / 300, 2)) * 0.98; // break point on the sag
      el('path', { d: span(x1, y1, bx, by, 20), class: 'ink wire' }, g);
      // free end falls: pivot at the far insulator, tip y = by + (G - by) * t^2-ish (t already eased)
      const fy = by + (G - 2 - by) * t, fx = bx + 30 * t;
      el('path', { d: `M${x2},${y2} Q${(x2 + fx) / 2 + 20},${(y2 + fy) / 2 + 30 * (1 - t)} ${fx},${fy}`, class: 'accent wire' }, g);
      el('path', { d: `M${bx - 8},${by - 8} l16,16 M${bx + 8},${by - 8} l-16,16`, class: 'accent thin' }, g);
    } else el('path', { d: span(x1, y1, x2, y2, 26), class: 'ink wire' }, g);
  }
  callout(g, 150, 120, 80, 60, 1); callout(g, 102, 95, 60, 120, 2); callout(g, 150, 284, 80, 250, 3);
  if (broken) callout(g, 560, 160, 620, 70, 4);
  // dimension: 9 m
  el('path', { d: `M${W - 40},${G} L${W - 40},${G - 250} M${W - 46},${G} l12,0 M${W - 46},${G - 250} l12,0`, class: 'ink hair' }, g);
  const d = el('text', { x: W - 34, y: G - 120, class: 'mono dim' }, g); d.textContent = '9 m';
  // unit code box
  el('rect', { x: 10, y: 350, width: 120, height: 24, class: 'ink thin fillp' }, g);
  const u = el('text', { x: 18, y: 366, class: 'mono callno' }, g); u.textContent = 'UNIT F1-SPAN 12';
};
