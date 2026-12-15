import { defineConfig, type Plugin } from 'vite';
import { readFileSync, existsSync } from 'node:fs';
import { resolve } from 'node:path';

const root = __dirname;
const PAGES = ['index', 'how-it-works', 'evidence', 'survives', 'storm-maker', 'under-the-hood', 'run-it', 'tools', 'safety', 'datasheet', 'faq', '404'];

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
        html = html.replace(/\{\{claim:([a-z0-9_.]+)\}\}/g, (_, key) => {
          if (!(key in claims)) throw new Error(`unknown claim key ${key} in ${ctx.path}`);
          return claims[key];
        });
        return html;
      },
    },
  };
}

export default defineConfig({
  root,
  base: '/',
  appType: 'mpa',
  plugins: [claimsAndPartials()],
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    rollupOptions: {
      input: Object.fromEntries(PAGES.map((p) => [p, resolve(root, p === 'index' || p === '404' ? `${p}.html` : `${p}/index.html`)])),
    },
  },
});
