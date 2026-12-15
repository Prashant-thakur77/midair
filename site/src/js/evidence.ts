import { boot } from './shell';
import { drawCoverage } from './parts';

boot();
document.querySelectorAll<SVGSVGElement>('[data-cov]').forEach((s) => drawCoverage(s, s.dataset.cov as 'ieee34' | 'ieee123'));
