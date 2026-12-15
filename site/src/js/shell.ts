// Shared shell for every page: current-page marks, header, menu, smooth scroll, page wipe, footer line check.
import { gsap } from 'gsap';
import { ScrollTrigger } from 'gsap/ScrollTrigger';
import Lenis from 'lenis';

gsap.registerPlugin(ScrollTrigger);

export const reduced = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
export const EASE_TRIP = 'expo.out';
export const EASE_EXIT = 'power3.in';
export const EASE_DRAW = 'power2.inOut';
export const DUR = { snap: 0.09, ui: 0.26, draw: 0.82 };

const page = document.body.dataset.page || 'index';
let lenis: Lenis | null = null;

function markCurrent() {
  document.querySelectorAll<HTMLAnchorElement>('[data-p]').forEach((a) => {
    if (a.dataset.p === page) a.setAttribute('aria-current', 'page');
  });
}

function smoothScroll() {
  if (reduced || window.matchMedia('(pointer: coarse)').matches) return;
  lenis = new Lenis({ duration: 1.0, easing: (t) => 1 - Math.pow(1 - t, 3) });
  lenis.on('scroll', ScrollTrigger.update);
  gsap.ticker.add((t) => lenis?.raf(t * 1000));
  gsap.ticker.lagSmoothing(0);
}

function header() {
  const hdr = document.querySelector<HTMLElement>('[data-hdr]');
  if (!hdr) return;
  let last = 0;
  const onScroll = () => {
    const y = window.scrollY;
    const down = y > last && y > 240;
    hdr.classList.toggle('hide', down && !document.body.classList.contains('menu-open'));
    last = y;
  };
  window.addEventListener('scroll', onScroll, { passive: true });
}

function menu() {
  const btn = document.querySelector<HTMLButtonElement>('[data-menu-btn]');
  const m = document.querySelector<HTMLElement>('[data-menu]');
  const close = document.querySelector<HTMLButtonElement>('[data-menu-close]');
  if (!btn || !m || !close) return;
  const links = () => Array.from(m.querySelectorAll<HTMLElement>('a, button'));
  const items = m.querySelectorAll<HTMLElement>('li .t');
  const set = (open: boolean) => {
    btn.setAttribute('aria-expanded', String(open));
    m.classList.toggle('open', open);
    document.body.classList.toggle('menu-open', open);
    if (open) {
      lenis?.stop();
      document.documentElement.style.overflow = 'hidden';
      if (!reduced) gsap.fromTo(items, { yPercent: 105 }, { yPercent: 0, duration: 0.6, ease: EASE_TRIP, stagger: 0.045, delay: 0.12 });
      setTimeout(() => close.focus(), 60);
    } else {
      lenis?.start();
      document.documentElement.style.overflow = '';
      btn.focus();
    }
  };
  btn.addEventListener('click', () => set(true));
  close.addEventListener('click', () => set(false));
  m.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') set(false);
    if (e.key === 'Tab') {
      const f = links();
      const first = f[0], lastEl = f[f.length - 1];
      if (e.shiftKey && document.activeElement === first) { e.preventDefault(); lastEl.focus(); }
      else if (!e.shiftKey && document.activeElement === lastEl) { e.preventDefault(); first.focus(); }
    }
  });
}

// Page transition: a dusk panel pulled down like a tag, then the next sheet. Same-origin page links only.
function transitions() {
  const wipe = document.querySelector<HTMLElement>('[data-wipe]');
  if (!wipe) return;
  if (!reduced && sessionStorage.getItem('midair-wipe')) {
    sessionStorage.removeItem('midair-wipe');
    gsap.set(wipe, { clipPath: 'inset(0 0 0% 0)' });
    gsap.to(wipe, { clipPath: 'inset(100% 0 0% 0)', duration: 0.55, ease: EASE_TRIP, delay: 0.05 });
  }
  document.addEventListener('click', (e) => {
    const a = (e.target as HTMLElement).closest('a');
    if (!a || reduced || e.defaultPrevented || e.metaKey || e.ctrlKey || e.shiftKey || a.target === '_blank' || a.hasAttribute('download')) return;
    const url = new URL(a.href, location.href);
    if (url.origin !== location.origin || url.pathname === location.pathname || /\.(md|json|csv|svg|png|pdf)$/.test(url.pathname)) return;
    e.preventDefault();
    sessionStorage.setItem('midair-wipe', '1');
    gsap.fromTo(wipe, { clipPath: 'inset(0 0 100% 0)' }, { clipPath: 'inset(0 0 0% 0)', duration: 0.38, ease: EASE_EXIT, onComplete: () => { location.href = url.href; } });
  });
  window.addEventListener('pageshow', (e) => { if (e.persisted) gsap.set(wipe, { clipPath: 'inset(0 0 100% 0)' }); });
}

// Footer: the broken I falls when the footer arrives; pressing it runs a line check and makes the line whole.
function wordmark() {
  const btn = document.querySelector<HTMLButtonElement>('[data-wordmark]');
  const hint = document.querySelector<HTMLElement>('[data-wm-hint]');
  if (!btn || !hint) return;
  const wm = btn.querySelector<HTMLElement>('.wm')!;
  const drop = btn.querySelector<HTMLElement>('.ib-drop')!;
  // whole: the segment closes the gap and reaches the baseline; fallen: it hangs from the break
  const WHOLE = { y: '-0.04em', rotate: 0, scaleY: 1.108, transformOrigin: '50% 0' };
  const FALLEN = { y: 0, rotate: 9, scaleY: 1, transformOrigin: '50% 0' };
  if (!reduced) {
    gsap.set(drop, WHOLE);
    ScrollTrigger.create({
      trigger: btn, start: 'top 85%', once: true,
      onEnter: () => gsap.to(drop, { ...FALLEN, duration: 0.5, ease: 'power2.in' }),
    });
  }
  let whole = false;
  btn.addEventListener('click', () => {
    whole = !whole;
    if (whole) {
      hint.textContent = 'Line check: phase A ok · B ok · C ok · whole';
      wm.classList.add('whole');
      gsap.to(drop, { ...WHOLE, duration: reduced ? 0 : DUR.ui, ease: EASE_TRIP });
    } else {
      wm.classList.remove('whole');
      hint.textContent = 'Press the broken I to run a line check';
      gsap.to(drop, { ...FALLEN, duration: reduced ? 0 : 0.45, ease: 'power2.in' });
    }
  });
}

// Site search: "/" or Ctrl/Cmd+K anywhere, or any search button. The index loads on first use.
function find() {
  const open = () => import('./find').then((m) => m.openFind());
  document.querySelectorAll<HTMLElement>('[data-find-open]').forEach((b) => b.addEventListener('click', () => {
    if (b.closest('[data-menu]')) document.querySelector<HTMLButtonElement>('[data-menu-close]')?.click();
    open();
  }));
  document.addEventListener('keydown', (e) => {
    const t = e.target as HTMLElement;
    const typing = t.closest('input, textarea, select, [contenteditable="true"]');
    if ((e.key === '/' && !typing && !e.metaKey && !e.ctrlKey) || ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 'k')) {
      e.preventDefault();
      open();
    }
  });
}


// Keyboard: the sheets are numbered like a drawing set, so [ and ] turn to the previous or next sheet.
// ? lists every key, including the ones the page itself adds (the hero adds D, S and C).
const SHEETS = ['/', '/how-it-works/', '/evidence/', '/survives/', '/storm-maker/', '/under-the-hood/', '/run-it/', '/tools/', '/safety/', '/datasheet/', '/faq/'];
const pageKeys: [string, string, () => void][] = [];
export function addKeys(list: [string, string, () => void][]) { pageKeys.push(...list); }
function keys() {
  let dlg: HTMLDialogElement | null = null;
  const go = (d: number) => {
    const i = SHEETS.indexOf(location.pathname);
    const next = SHEETS[(Math.max(0, i) + d + SHEETS.length) % SHEETS.length];
    const a = document.createElement('a'); a.href = next; document.body.appendChild(a); a.click(); a.remove();
  };
  const help = () => {
    if (dlg?.open) { dlg.close(); return; }
    dlg?.remove();
    dlg = document.createElement('dialog');
    dlg.className = 'keys';
    dlg.setAttribute('aria-labelledby', 'keys-h');
    const rows: [string, string][] = [['/', 'Search the site'], ['[', 'Previous sheet'], [']', 'Next sheet'], ...pageKeys.map(([k, d]) => [k, d] as [string, string]), ['?', 'This list'], ['Esc', 'Close']];
    dlg.innerHTML = `<div class="keys-h"><h2 id="keys-h">Keys</h2><span class="label">Sheet ${Math.max(1, SHEETS.indexOf(location.pathname) + 1)} of ${SHEETS.length}</span></div><dl>${rows.map(([k, d]) => `<div><dt><kbd>${k}</kbd></dt><dd>${d}</dd></div>`).join('')}</dl><form method="dialog"><button class="btn" type="submit">Close</button></form>`;
    document.body.appendChild(dlg);
    dlg.showModal();
  };
  document.addEventListener('keydown', (e) => {
    const t = e.target as HTMLElement;
    if (e.metaKey || e.ctrlKey || e.altKey || t.closest('input, textarea, select, [contenteditable="true"], .find')) return;
    if (dlg?.open && e.key !== '?') return;
    if (e.key === '?') { e.preventDefault(); help(); return; }
    if (e.key === '[') { e.preventDefault(); go(-1); return; }
    if (e.key === ']') { e.preventDefault(); go(1); return; }
    const pk = pageKeys.find(([k]) => k.toLowerCase() === e.key.toLowerCase());
    if (pk && !e.repeat) { e.preventDefault(); pk[2](); }
  });
  document.querySelectorAll<HTMLElement>('[data-keys-open]').forEach((b) => b.addEventListener('click', help));
}

// Header status lamp, driven by the hero simulation (and anything else that trips F1).
export function setStatus(state: 'closed' | 'tripped' | 'open' | 'locked') {
  const s = document.querySelector<HTMLElement>('[data-status]');
  const t = document.querySelector<HTMLElement>('[data-status-text]');
  if (!s || !t) return;
  s.dataset.state = state;
  t.innerHTML = state === 'locked' ? 'locked<span class="tg"> · tagged</span>' : state;
  // the lock outlives the page: a feeder left locked stays locked on every page for this visit
  if (state === 'locked' || state === 'closed') try { sessionStorage.setItem('midair-lamp', state); } catch { /* private mode */ }
}
export const lampLocked = () => { try { return sessionStorage.getItem('midair-lamp') === 'locked'; } catch { return false; } };

// Masked line reveals for headings marked data-split, run once.
export function reveals(scope: ParentNode = document) {
  if (reduced) return;
  scope.querySelectorAll<HTMLElement>('[data-rise]').forEach((el) => {
    const kids = el.querySelectorAll<HTMLElement>('.mask > span');
    const targets = kids.length ? kids : [el];
    gsap.fromTo(targets, { yPercent: 105 }, {
      yPercent: 0, duration: 0.9, ease: EASE_TRIP, stagger: 0.07,
      scrollTrigger: { trigger: el, start: 'top 88%', once: true },
    });
  });
  // ink drawings: strokes draw like a pen across the sheet
  scope.querySelectorAll<SVGSVGElement>('svg[data-draw]').forEach((svg) => {
    const paths = svg.querySelectorAll<SVGGeometryElement>('path, line, polyline, circle, rect');
    if (!paths.length) return; // drawn later by its own script: shown as drawn
    paths.forEach((p) => {
      const len = (p.getTotalLength?.() || 200) + 2;
      p.style.strokeDasharray = `${len}`;
      p.style.strokeDashoffset = `${len}`;
    });
    ScrollTrigger.create({
      trigger: svg, start: 'top 85%', once: true,
      onEnter: () => gsap.to(paths, { strokeDashoffset: 0, duration: DUR.draw, ease: EASE_DRAW, stagger: 0.012, onComplete: () => paths.forEach((p) => { p.style.strokeDasharray = ''; }) }),
    });
  });
  // numbers count up from zero when they arrive (only plain integers and decimals)
  scope.querySelectorAll<HTMLElement>('[data-count]').forEach((el) => {
    const raw = el.textContent || '';
    const m = raw.match(/^(\D*)([\d,]+(?:\.\d+)?)(.*)$/s);
    if (!m) return;
    const target = parseFloat(m[2].replace(/,/g, ''));
    const decimals = (m[2].split('.')[1] || '').length;
    const comma = m[2].includes(',');
    const fmt = (v: number) => {
      const s = v.toFixed(decimals);
      return m[1] + (comma ? Number(s).toLocaleString('en-US', { minimumFractionDigits: decimals }) : s) + m[3];
    };
    const o = { v: 0 };
    ScrollTrigger.create({
      trigger: el, start: 'top 90%', once: true,
      onEnter: () => gsap.to(o, { v: target, duration: 1.1, ease: 'power3.out', onUpdate: () => { el.textContent = fmt(o.v); }, onComplete: () => { el.textContent = raw; } }),
    });
  });
}

export function boot() {
  if (lampLocked()) setStatus('locked');
  markCurrent();
  smoothScroll();
  header();
  menu();
  transitions();
  wordmark();
  find();
  keys();
  reveals();
  document.fonts?.ready.then(() => ScrollTrigger.refresh());
}

export { gsap, ScrollTrigger };
