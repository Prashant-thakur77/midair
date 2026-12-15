// A real run: the control-room screen recording with its moments, and terminal runs recorded by
// tools/record_cast.py, replayed line by line at the times they printed. Nothing here is drawn or
// typed by hand: the files are played as they were recorded.
const REPO = 'https://github.com/Prashant-thakur77/midair';

type Cast = {
  name: string; title: string; command: string; commit: string; started_utc: string; host: string;
  exit: number; wall_s: number; lines: [number, string][];
};

const RUNS: { name: string; tab: string }[] = [
  { name: 'demo', tab: 'The falling-wire demo' },
  { name: 'lockout', tab: 'The lockout&rsquo;s life' },
  { name: 'faults', tab: 'Crash a process' },
];

// what the screen shows from each mark on (marks from video/capture/hmi_take.py)
const MOMENTS: Record<string, string> = {
  network: 'F1 in service, closed',
  play: 'The wire breaks: tripped and locked',
  fall: 'The fall clock',
  fall_slow: 'The fall, slowed &times;4',
  phasors: 'Phasors and waves',
  events: 'The event record',
  lockout: 'The lockout screen',
  crew1: 'First crew member asks to close',
  crew2: 'Second crew member',
  refused: 'Line check refuses: phase missing',
};

const esc = (s: string) => s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');

function cls(line: string): string {
  if (/^FAIL |never opened|harness error/.test(line)) return 'bad';
  if (/^PASS |before the wire landed|before it lands|no trip \(correct\)|checks passed/.test(line)) return 'ok';
  if (/^#/.test(line)) return 'hd';
  if (/^\|/.test(line)) return 'tb';
  return '';
}

function ago(iso: string): string {
  const m = Math.round((Date.now() - Date.parse(iso)) / 60000);
  if (m < 1) return 'just now';
  if (m < 60) return `${m} min ago`;
  const h = Math.round(m / 60);
  if (h < 48) return `${h} h ago`;
  return `${Math.round(h / 24)} days ago`;
}

export async function ci(root: HTMLElement, short = false) {
  const box = root.querySelector<HTMLElement>('[data-ci]')!;
  const text = root.querySelector<HTMLElement>('[data-ci-text]')!;
  try {
    const r = await fetch('https://api.github.com/repos/Prashant-thakur77/midair/actions/runs?branch=main&per_page=10',
      { headers: { Accept: 'application/vnd.github+json' } });
    if (!r.ok) throw new Error(String(r.status));
    const j = await r.json();
    const run = (j.workflow_runs as any[]).find((w) => w.name === 'ci');
    if (!run) throw new Error('no run');
    const sha = String(run.head_sha).slice(0, 7);
    const when = ago(run.updated_at);
    let state: string, said: string;
    if (run.status !== 'completed') { state = 'running'; said = 'running now'; }
    else if (run.conclusion === 'success') { state = 'pass'; said = 'every test passed'; }
    else { state = 'fail'; said = `finished: ${esc(String(run.conclusion))}`; }
    box.dataset.state = state;
    if (short) {
      text.innerHTML = `Latest run on main: <b>${said}</b>, ${when} &middot; <a href="${esc(run.html_url)}">commit ${sha}</a>`;
      return;
    }
    text.innerHTML = `Tests on GitHub, latest run on main: <b>${said}</b> &middot; commit <a href="${REPO}/commit/${run.head_sha}">${sha}</a> &middot; ${when} &middot; <a href="${esc(run.html_url)}">open the run</a>. C unit tests, sanitizers, every Python test (the process runs included), the control-room tests, the site build and the claims check.`;
  } catch {
    box.dataset.state = 'off';
    if (short) { text.innerHTML = `<a href="${REPO}/actions">Every run on GitHub</a>`; return; }
    text.innerHTML = `The latest test run could not be read from here. <a href="${REPO}/actions">See every run on GitHub</a>.`;
  }
}

function moments(root: HTMLElement) {
  const video = root.querySelector<HTMLVideoElement>('[data-real-video]')!;
  const list = root.querySelector<HTMLOListElement>('[data-real-ch]')!;
  fetch('/runs/hmi.marks.json').then((r) => r.json()).then((d: { marks: { t: number; mark: string }[] }) => {
    const marks = d.marks.filter((m) => MOMENTS[m.mark]);
    list.innerHTML = marks.map((m) =>
      `<li><button type="button" data-t="${m.t}"><span class="mono">${Math.floor(m.t / 60)}:${String(Math.floor(m.t % 60)).padStart(2, '0')}</span>${MOMENTS[m.mark]}</button></li>`).join('');
    const btns = [...list.querySelectorAll<HTMLButtonElement>('button')];
    for (const b of btns) b.addEventListener('click', () => {
      video.currentTime = Number(b.dataset.t) + 0.05;
      void video.play().catch(() => {});
    });
    video.addEventListener('timeupdate', () => {
      let cur = -1;
      btns.forEach((b, i) => { if (video.currentTime >= Number(b.dataset.t)) cur = i; });
      btns.forEach((b, i) => b.toggleAttribute('aria-current', i === cur));
    });
  }).catch(() => { list.hidden = true; });
}

function terminal(root: HTMLElement) {
  const tabs = root.querySelector<HTMLElement>('[data-real-tabs]')!;
  const out = root.querySelector<HTMLElement>('[data-term-out]')!;
  const cmd = root.querySelector<HTMLElement>('[data-term-cmd]')!;
  const clock = root.querySelector<HTMLElement>('[data-term-clock]')!;
  const meta = root.querySelector<HTMLElement>('[data-term-meta]')!;
  const prog = root.querySelector<HTMLElement>('[data-term-prog]')!;
  const src = root.querySelector<HTMLElement>('[data-term-src]')!;
  const play = root.querySelector<HTMLButtonElement>('[data-term-play]')!;
  const all = root.querySelector<HTMLButtonElement>('[data-term-all]')!;
  const cache = new Map<string, Cast>();
  let cast: Cast | null = null, raf = 0, shown = 0, t0 = 0;

  tabs.innerHTML = RUNS.map((r, i) =>
    `<button type="button" role="tab" aria-selected="${i === 0}" data-run="${r.name}">${r.tab}</button>`).join('');

  const line = (l: [number, string]) =>
    `<span class="${cls(l[1])}"><i class="mono">${l[0].toFixed(3).padStart(7, ' ')}</i> ${esc(l[1]) || ' '}</span>\n`;

  function stop() { cancelAnimationFrame(raf); raf = 0; play.textContent = cast && shown >= cast.lines.length ? 'Play again' : 'Play'; }

  function upTo(t: number) {
    if (!cast) return;
    let add = '';
    while (shown < cast.lines.length && cast.lines[shown][0] <= t) add += line(cast.lines[shown++]);
    if (add) { out.insertAdjacentHTML('beforeend', add); out.scrollTop = out.scrollHeight; }
    const tt = Math.min(t, cast.wall_s);
    clock.textContent = `t = ${tt.toFixed(3)} s`;
    prog.style.transform = `scaleX(${Math.min(1, tt / cast.wall_s)})`;
  }

  function tick() {
    const t = (performance.now() - t0) / 1000;
    upTo(t);
    if (cast && t < cast.wall_s) raf = requestAnimationFrame(tick);
    else { upTo(Infinity); stop(); }
  }

  function reset() { stop(); shown = 0; out.innerHTML = ''; clock.textContent = 't = 0.000 s'; prog.style.transform = 'scaleX(0)'; }

  async function load(name: string) {
    reset();
    for (const b of tabs.querySelectorAll<HTMLButtonElement>('button')) b.setAttribute('aria-selected', String(b.dataset.run === name));
    try {
      if (!cache.has(name)) cache.set(name, await (await fetch(`/runs/${name}.json`)).json());
    } catch {
      out.textContent = 'This recording did not load.'; return;
    }
    cast = cache.get(name)!;
    cmd.textContent = '$ ' + cast.command;
    const sha = cast.commit.replace(/\+.*/, '');
    meta.innerHTML = `exit ${cast.exit} &middot; ${cast.wall_s.toFixed(1)} s &middot; commit <a href="${REPO}/commit/${sha}">${esc(cast.commit)}</a> &middot; ${cast.started_utc.replace('T', ' ').replace('Z', ' UTC')}`;
    src.innerHTML = `${esc(cast.title)}. ${esc(cast.host)}. Played from <a href="${REPO}/blob/main/evidence/casts/${name}.json">evidence/casts/${name}.json</a> as tools/record_cast.py recorded it: the text and the time of every line are the run&rsquo;s own.`;
    play.textContent = 'Play';
  }

  play.addEventListener('click', () => {
    if (!cast) return;
    if (raf) { stop(); return; }
    if (shown >= cast.lines.length) reset();
    // resume from the last line shown
    const from = shown ? cast.lines[shown - 1][0] : 0;
    t0 = performance.now() - from * 1000;
    play.textContent = 'Pause';
    raf = requestAnimationFrame(tick);
  });
  all.addEventListener('click', () => { stop(); upTo(Infinity); stop(); });
  tabs.addEventListener('click', (e) => {
    const b = (e.target as HTMLElement).closest<HTMLButtonElement>('[data-run]');
    if (b) void load(b.dataset.run!);
  });
  tabs.addEventListener('keydown', (e) => {
    const k = (e as KeyboardEvent).key;
    if (k !== 'ArrowLeft' && k !== 'ArrowRight') return;
    const bs = [...tabs.querySelectorAll<HTMLButtonElement>('button')];
    const i = bs.indexOf(document.activeElement as HTMLButtonElement);
    if (i < 0) return;
    const n = bs[(i + (k === 'ArrowRight' ? 1 : -1) + bs.length) % bs.length];
    n.focus(); n.click();
  });
  const want = new URLSearchParams(location.search).get('run');
  void load(RUNS.some((r) => r.name === want) ? want! : RUNS[0].name);
}

export function mountReal() {
  const root = document.querySelector<HTMLElement>('[data-real]');
  if (!root) return;
  moments(root);
  terminal(root);
  void ci(root);
}

// One line per recorded run for the home page, taken from the recording's own text.
export async function runLines(root: HTMLElement) {
  for (const el of root.querySelectorAll<HTMLElement>('[data-run-line]')) {
    const name = el.dataset.runLine!;
    try {
      const c: Cast = await (await fetch(`/runs/${name}.json`)).json();
      const txt = c.lines.map((l) => l[1]);
      let say = '', ok = true;
      if (name === 'demo') {
        const f1 = txt.find((l) => /^F1 break/.test(l)) ?? '';
        const m = f1.match(/dead ([\d.]+ s) before it lands/);
        if (m) say = `F1 wire breaks: dead ${m[1]} before it lands. Feeder locked.`;
      } else if (name === 'lockout') {
        const last = txt.filter((l) => /checks passed/.test(l)).pop();
        if (last) say = `kill -9, restart, corrupt lock file, fire season: ${last}`;
        ok = !!last && /^(\d+)\/\1 /.test(last);
      } else if (name === 'faults') {
        const iso = txt.find((l) => /^HMI handler.*isolated build/.test(l));
        const mono = txt.find((l) => /^HMI handler.*monolith build/.test(l));
        const what = (l?: string) => (l ?? '').replace(/^.*?trial \d+: /, '').replace(/; longest.*$/, '').replace(/ \(.*\)$/, '');
        if (iso && mono) {
          const part = (who: string, l: string) => `<span class="${cls(l) || ''}">${who}: ${esc(what(l))}.</span>`;
          el.innerHTML = `The screen crashed as the wire fell.<br>${part('Separate processes', iso)}<br>${part('One process', mono)}`;
        }
        continue;
      }
      if (say) { el.textContent = say; el.classList.toggle('ok', ok); }
    } catch { /* keep the plain label */ }
  }
}
