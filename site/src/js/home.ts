import { boot, gsap, ScrollTrigger, reduced } from './shell';
import { mountFall } from './fall';
import { drawCoverage, drawLadder, fillCases, fillDots } from './parts';
import { ci, runLines } from './real-kit';

boot();
selftest();
{
  const runs = document.querySelector<HTMLElement>('.runs');
  if (runs) { void runLines(runs); void ci(runs, true); }
}

// first visit only: each line ticks ok in turn, ARMED lands, the sheet lifts off the hero (under 1.2 s)
function selftest() {
  const st = document.querySelector<HTMLElement>('.selftest');
  const root = document.documentElement;
  if (!st || !root.classList.contains('st')) return;
  sessionStorage.setItem('midair-st', '1');
  st.style.animation = 'none';
  const tl = gsap.timeline({ onComplete: () => { root.classList.remove('st'); st.remove(); } });
  tl.to(st.querySelectorAll('li'), { opacity: 1, duration: 0.09, stagger: 0.11, ease: 'none' })
    .to(st.querySelector('.armed'), { opacity: 1, duration: 0.09, ease: 'none' }, '+=0.05')
    .to(st, { clipPath: 'inset(0 0 100% 0)', duration: 0.42, ease: 'power3.in' }, '+=0.28');
}
const hero = document.querySelector<HTMLElement>('[data-fall]');
if (hero) mountFall(hero);

document.querySelectorAll<HTMLElement>('[data-pairs]').forEach((el) => fillDots(el));
const cases = document.querySelector<HTMLElement>('[data-cases]');
if (cases) fillCases(cases);
document.querySelectorAll<SVGSVGElement>('[data-cov]').forEach((s) => drawCoverage(s, s.dataset.cov as 'ieee34' | 'ieee123'));
const ladder = document.querySelector<SVGSVGElement>('[data-ladder]');
if (ladder) drawLadder(ladder);

// the dots land one by one when the pair arrives, like trials being counted
if (!reduced) {
  document.querySelectorAll<HTMLElement>('[data-dots]').forEach((d) => {
    const items = d.querySelectorAll('i');
    if (!items.length) return;
    gsap.set(items, { opacity: 0 });
    ScrollTrigger.create({ trigger: d, start: 'top 85%', once: true, onEnter: () => gsap.to(items, { opacity: 1, duration: 0.01, stagger: 0.012 }) });
  });
}
