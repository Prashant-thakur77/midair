import { defineConfig, type Plugin } from 'vite';
import { readFileSync, existsSync } from 'node:fs';
import { resolve } from 'node:path';

const root = __dirname;
const SITE = 'https://midair.prashantthakur.dev';
const PAGES = ['index', 'app', 'how-it-works', 'evidence', 'survives', 'storm-maker', 'under-the-hood', 'run-it', 'tools', 'safety', 'datasheet', 'faq', '404'];

// Every number on the site comes from the claims file, written from evidence/ by tools/export_claims.py.
// {{claim:KEY}} in any page or partial becomes the value; an unknown key fails the build.
function claimsAndPartials(): Plugin {
  return {
    name: 'midair-claims-partials',
    transformIndexHtml: {
      order: 'pre',
      handler(html, ctx) {
        const claims = JSON.parse(readFileSync(resolve(root, 'src/data/claims.json'), 'utf8')) as Record<string, string>;
        const page = ctx.path.replace(/^\//, '').replace(/\/?index\.html$/, '').replace(/\.html$/, '') || 'index';
        for (let i = 0; i < 3; i++) {
          html = html.replace(/<!--\s*@(\w[\w-]*)\s*-->/g, (_, name) => {
            const f = resolve(root, 'src/partials', `${name}.html`);
            if (!existsSync(f)) throw new Error(`missing partial ${name}`);
            return readFileSync(f, 'utf8');
          });
        }
        html = html.replace(/\{\{page\}\}/g, page);
        // a share card for every page, from its own title and description
        const title = /<title>([^<]*)<\/title>/.exec(html)?.[1] ?? 'MIDAIR';
        const desc = /<meta name="description" content="([^"]*)"/.exec(html)?.[1] ?? '';
        const url = `${SITE}/${page === 'index' || page === '404' ? '' : `${page}/`}`;
        const og = [
          `<meta property="og:type" content="website">`, `<meta property="og:site_name" content="MIDAIR">`,
          `<meta property="og:title" content="${title}">`, `<meta property="og:description" content="${desc}">`,
          `<meta property="og:url" content="${url}">`, `<meta property="og:image" content="${SITE}/og.png">`,
          `<meta property="og:image:width" content="1200">`, `<meta property="og:image:height" content="630">`,
          `<meta property="og:image:alt" content="A snapped power line falling between two poles, dead before it lands">`,
          `<meta name="twitter:card" content="summary_large_image">`, `<meta name="twitter:image" content="${SITE}/og.png">`,
          ...(page === '404' ? [] : [`<link rel="canonical" href="${url}">`]),
        ].join('\n');
        html = html.replace('</head>', `${og}\n</head>`);
        html = html.replace(/\{\{claim:([a-z0-9_.]+)\}\}/g, (_, key) => {
          if (!(key in claims)) throw new Error(`unknown claim key ${key} in ${ctx.path}`);
          return claims[key];
        });
        return html;
      },
    },
  };
}


// Downloads: every number as JSON, and the hazard log, requirements matrix and BOM as CSV, built from the
// same data files the pages read, so a download can never disagree with the page.
function downloads(): Plugin {
  const csv = (rows: Record<string, unknown>[]) => {
    // a column empty in every row (the source tables' unused group column) is left out
    const cols = Object.keys(rows[0] || {}).filter((c) => rows.some((r) => String(r[c] ?? '').trim() !== ''));
    const q = (v: unknown) => { const t = String(v ?? '').replace(/`/g, ''); return /[",\n]/.test(t) ? `"${t.replace(/"/g, '""')}"` : t; };
    return [cols.join(','), ...rows.map((r) => cols.map((c) => q(r[c])).join(','))].join('\n') + '\n';
  };
  const files = (): Record<string, string> => {
    const claims = JSON.parse(readFileSync(resolve(root, 'src/data/claims.json'), 'utf8'));
    const site = JSON.parse(readFileSync(resolve(root, 'src/data/site.json'), 'utf8'));
    return {
      'data/midair-claims.json': JSON.stringify(claims, null, 2) + '\n',
      'data/midair-hazards.csv': csv(site.hazards),
      'data/midair-requirements.csv': csv(site.requirements),
      'data/midair-bom.csv': csv(site.bom),
    };
  };
  return {
    name: 'midair-downloads',
    configureServer(server) {
      server.middlewares.use((req, res, next) => {
        const f = files()[(req.url || '').replace(/^\//, '').split('?')[0]];
        if (!f) return next();
        res.setHeader('Content-Type', req.url!.endsWith('.json') ? 'application/json' : 'text/csv; charset=utf-8');
        res.end(f);
      });
    },
    generateBundle() {
      for (const [fileName, source] of Object.entries(files())) this.emitFile({ type: 'asset', fileName, source });
    },
  };
}

export default defineConfig({
  root,
  base: '/',
  appType: 'mpa',
  plugins: [claimsAndPartials(), downloads()],
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    rollupOptions: {
      input: Object.fromEntries(PAGES.map((p) => [p, resolve(root, p === 'index' || p === '404' ? `${p}.html` : `${p}/index.html`)])),
    },
  },
});
