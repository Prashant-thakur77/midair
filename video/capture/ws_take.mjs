// Records the workspace take for the film: the relay's own code run in the browser on a recorded break,
// the labeller's second opinion, then the simulated bench's latch released.
// Usage: node video/capture/ws_take.mjs [baseUrl=http://localhost:4173]  (serve site/dist first: npm run preview)
// Writes video/film/public/captures/ws.mp4 and ws.events.json (seconds from the script's start; the video runs
// about 1 s behind them, so place S12c's trim and labels from the frames, not from these times).
import { createRequire } from 'node:module';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const require = createRequire(path.join(here, '../../site/package.json'));
const { chromium } = require('playwright');
const base = process.argv[2] || 'http://localhost:4173';
const out = path.join(here, '../film/public/captures');
const tmp = path.join(here, '../out/ws-raw');
await fs.rm(tmp, { recursive: true, force: true });
await fs.mkdir(out, { recursive: true });

const size = { width: 1920, height: 1080 };
const browser = await chromium.launch();
const ctx = await browser.newContext({ viewport: size, recordVideo: { dir: tmp, size } });
const page = await ctx.newPage();
const t0 = Date.now();
const events = [];
const mark = (type, extra = {}) => events.push({ t: (Date.now() - t0) / 1000, type, ...extra });
const box = async sel => { const b = await page.locator(sel).first().boundingBox(); return b && { x: Math.round(b.x), y: Math.round(b.y), w: Math.round(b.width), h: Math.round(b.height) }; };

await page.goto(`${base}/app/#records`, { waitUntil: 'load' });
await page.waitForTimeout(1800);
mark('records', { box: await box('[data-tool="records"]') });
await page.locator('[data-wr-run]').hover();
await page.waitForTimeout(350);
mark('run', { box: await box('[data-wr-run]') });
await page.locator('[data-wr-run]').click();
await page.locator('.wr-match').waitFor();
mark('match', { box: await box('.wr-match') });
await page.waitForTimeout(400);
mark('labeller', { box: await box('[data-wr-lb]') });
await page.waitForTimeout(2600);
await page.locator('a[href="#bench"]').first().click();
await page.waitForTimeout(900);
mark('bench', { box: await box('.bench-dwg') });
await page.locator('[data-b-drop]').hover();
await page.waitForTimeout(300);
mark('drop', { box: await box('[data-b-drop]') });
await page.locator('[data-b-drop]').click();
await page.waitForTimeout(4200);
mark('end');
const video = page.video();
await ctx.close();
await browser.close();
const raw = await video.path();
execFileSync('ffmpeg', ['-y', '-loglevel', 'error', '-i', raw, '-c:v', 'libx264', '-crf', '14', '-preset', 'slow', '-pix_fmt', 'yuv420p', '-r', '30', path.join(out, 'ws.mp4')]);
await fs.writeFile(path.join(out, 'ws.events.json'), JSON.stringify(events, null, 1));
console.log(events.map(e => `${e.t.toFixed(2)} ${e.type}`).join('\n'));
