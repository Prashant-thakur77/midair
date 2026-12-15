// Captures the README figures from the project site, so every figure shows the same numbers the
// site is built from (src/data/claims.json and site.json, both written from evidence/).
// Usage: npm run build && npx vite preview --port 4173 &  then  node scripts/readme-images.mjs [baseUrl]
import { chromium } from 'playwright';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { execFileSync } from 'node:child_process';
import os from 'node:os';

const base = (process.argv[2] || 'http://localhost:4173').replace(/\/$/, '');
const out = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../docs/img');
await fs.mkdir(out, { recursive: true });

const browser = await chromium.launch();
const ctx = await browser.newContext({ viewport: { width: 1440, height: 900 }, deviceScaleFactor: 2 });
// skip the first-visit self-test and the column-rule draw so every capture starts settled
await ctx.addInitScript(() => sessionStorage.setItem('midair-st', '1'));
const errors = [];

async function open(p) {
  const page = await ctx.newPage();
  page.on('pageerror', (e) => errors.push(`${p}: ${e.message}`));
  await page.goto(base + p, { waitUntil: 'networkidle' });
  await page.addStyleTag({ content: '.sheet::before{animation:none!important} .hdr{transform:none!important}' });
  await page.evaluate(() => document.fonts.ready);
  return page;
}
async function reveal(page) {
  // play every scroll reveal once, then come back
  await page.evaluate(async () => {
    for (let y = 0; y < document.body.scrollHeight; y += 500) { window.scrollTo(0, y); await new Promise((r) => setTimeout(r, 40)); }
  });
  await page.waitForTimeout(1500);
}
async function shot(page, selector, name, pad = 0) {
  const el = page.locator(selector).first();
  await el.scrollIntoViewIfNeeded();
  await page.waitForTimeout(400);
  const b = await el.boundingBox();
  await page.evaluate((y) => window.scrollTo(0, y), Math.max(0, (await page.evaluate(() => scrollY)) + b.y - 70));
  await page.waitForTimeout(300);
  const bb = await el.boundingBox();
  await page.screenshot({ path: `${out}/${name}.png`, clip: { x: Math.max(0, bb.x - pad), y: Math.max(0, bb.y - pad), width: bb.width + pad * 2, height: bb.height + pad * 2 } });
  console.log('wrote', `docs/img/${name}.png`);
}

// 1. the hero, after the wire has landed
{
  const p = await open('/');
  await p.click('[data-drop]');
  await p.waitForTimeout(3200);
  await p.screenshot({ path: `${out}/hero.png`, clip: { x: 0, y: 52, width: 1440, height: 848 } });
  console.log('wrote docs/img/hero.png');
  // the share card (1200 x 630) for every page's link preview: the same landed hero, scaled down
  const buf = await p.screenshot({ clip: { x: 0, y: 52, width: 1440, height: 756 } });
  const card = await browser.newPage({ viewport: { width: 1200, height: 630 } });
  await card.setContent(`<body style="margin:0"><img src="data:image/png;base64,${buf.toString('base64')}" style="display:block;width:1200px;height:630px">`);
  await card.screenshot({ path: path.resolve(out, '../../site/public/og.png') });
  await card.close();
  console.log('wrote site/public/og.png');
  await p.close();
}
// 2. one break, followed through the processes (step 5: lockoutd opens the breaker)
{
  const p = await open('/how-it-works/');
  await p.evaluate(() => document.querySelectorAll('.walk-steps > li')[4].scrollIntoView({ block: 'center' }));
  await p.waitForTimeout(1500);
  const bb = await p.evaluate(() => { const r = document.querySelector('[data-ol] > g').getBoundingClientRect(); return { x: r.x - 24, y: r.y - 24, width: r.width + 48, height: r.height + 48 }; });
  await p.screenshot({ path: `${out}/one-break.png`, clip: bb });
  console.log('wrote docs/img/one-break.png');
  await p.close();
}
// 3. held-out table and coverage maps
{
  const p = await open('/evidence/');
  await reveal(p);
  await shot(p, '.tbl-wrap', 'heldout', 16);
  await shot(p, '.maps', 'coverage', 16);
  await p.close();
}
// 4. the fault campaign and the lockout tag
{
  const p = await open('/survives/');
  await reveal(p);
  await shot(p, '[data-panel]', 'faults', 16);
  for (const a of ['kill', 'power', 'close']) { await p.click(`[data-act="${a}"]`); await p.waitForTimeout(1800); }
  await shot(p, '[data-tagplay]', 'lockout', 0);
  await p.close();
}
// 5. the storm-maker loop and its cases
{
  const p = await open('/storm-maker/');
  await reveal(p);
  await shot(p, '[data-loop]', 'storm-loop', 16);
  await shot(p, '[data-case-list]', 'storm-cases', 12);
  await p.close();
}
// 6. the gate to the breaker, and priorities
{
  const p = await open('/under-the-hood/');
  await reveal(p);
  await p.locator('.gate-acts button').nth(1).click();
  await p.waitForTimeout(1200);
  await shot(p, '[data-gate]', 'gate', 0);
  await shot(p, '[data-ladder]', 'priorities', 16);
  await p.close();
}
// 7. the engineering tools: margin calculator, node planner, record viewer
{
  const p = await open('/tools/');
  await reveal(p);
  await shot(p, '[data-margin]', 'tool-margin', 16);
  await shot(p, '[data-plan]', 'tool-planner', 16);
  await shot(p, '[data-rec]', 'tool-records', 16);
  // the relay's own code run in the page (WebAssembly), on the break record
  await p.locator('[data-wr-run]').scrollIntoViewIfNeeded();
  await p.click('[data-wr-run]');
  await p.waitForSelector('.wr-match', { timeout: 20000 });
  await shot(p, '[data-wr]', 'tool-wasm', 16);
  await p.close();
}

// 9. the workspace, on the simulated bench after a drop (whole window), and the bench drawing alone
{
  const p = await open('/app/#bench');
  await p.waitForTimeout(600);
  await p.click('[data-b-drop]');
  await p.waitForSelector('[data-bench-log] li.ok', { timeout: 20000 });
  await p.waitForTimeout(500);
  await p.screenshot({ path: `${out}/workspace.png` });
  console.log('wrote docs/img/workspace.png');
  await shot(p, '.bench-dwg', 'bench', 8);
  await p.close();
}

// 8. the fall as an animated GIF for the top of the README: a video of the real hero, cut and paletted
{
  const tmp = await fs.mkdtemp(path.join(os.tmpdir(), 'midair-gif-'));
  const vctx = await browser.newContext({ viewport: { width: 1280, height: 800 }, recordVideo: { dir: tmp, size: { width: 1280, height: 800 } } });
  await vctx.addInitScript(() => sessionStorage.setItem('midair-st', '1'));
  const p = await vctx.newPage();
  const tRec = Date.now(); // the recording starts with the page
  await p.goto(base + '/', { waitUntil: 'networkidle' });
  await p.addStyleTag({ content: '.sheet::before{animation:none!important} .hdr{transform:none!important}' });
  await p.evaluate(() => document.fonts.ready);
  await p.waitForTimeout(2500);
  const t0 = Date.now();
  await p.click('[data-drop]');
  await p.waitForTimeout(4200);
  const video = p.video();
  await vctx.close();
  const webm = await video.path();
  // from just before the click: the line whole, the break, the fall, then the landed state held
  const ss = Math.max(0, (t0 - tRec) / 1000 - 0.5).toFixed(2);
  const gif = `${out}/fall.gif`;
  execFileSync('ffmpeg', ['-y', '-loglevel', 'error', '-ss', ss, '-t', '4.0', '-i', webm, '-vf',
    'crop=1280:744:0:56,fps=15,scale=880:-1:flags=lanczos,split[a][b];[a]palettegen=max_colors=48:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle', '-loop', '0', gif]);
  await fs.rm(tmp, { recursive: true, force: true });
  console.log('wrote docs/img/fall.gif');
}

await browser.close();
if (errors.length) { console.error(errors.join('\n')); process.exit(1); }
