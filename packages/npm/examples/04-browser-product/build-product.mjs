// Build example 04's single-file product and run it in a page.
//
// A static server on 127.0.0.1 serves this directory at / and
// the tinyc-web package at /pkg/. A headless Chromium page
// (build.html) runs the WebAssembly compiler, compiles
// guest.c into the product hello.js, and hands the product
// text back; run.html then includes hello.js and runs it,
// capturing the guest's output into the page.
//
//   node build-product.mjs              build hello.js, run the page, print its output
//   node build-product.mjs --build-only build hello.js only (used by ../build-all.sh)
//   node build-product.mjs --serve      build, then keep serving (for screenshots)
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const pkgDir = process.env.TINYC_WEB_PKG ||
  path.resolve(here, '..', '..', '..', 'browser');
const pwDir = process.env.TINYC_PLAYWRIGHT_DIR ||
  path.join(process.env.HOME, 'workspace', 'ci-repro-browser');
const { chromium } = createRequire(path.join(pwDir, 'noop.js'))('playwright');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json',
  '.wasm': 'application/wasm',
  '.c': 'text/plain; charset=utf-8',
};

function serve(root, req, res) {
  const p = path.join(root, decodeURIComponent(req.url.split('?')[0]));
  if (!p.startsWith(root) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) {
    res.writeHead(404); res.end('not found'); return;
  }
  res.writeHead(200, { 'content-type': MIME[path.extname(p)] || 'application/octet-stream' });
  fs.createReadStream(p).pipe(res);
}

const server = http.createServer((req, res) => {
  if (req.url.startsWith('/pkg/')) {
    req.url = req.url.slice(4);
    serve(pkgDir, req, res);
  } else serve(here, req, res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}`;
const buildOnly = process.argv.includes('--build-only');
const keepServing = process.argv.includes('--serve');

const browser = await chromium.launch({ args: ['--no-sandbox'] });
try {
  const page = await browser.newPage();
  page.on('pageerror', (e) => console.error('pageerror:', e.message));
  await page.goto(`${base}/build.html`);
  await page.waitForFunction(() => window.__BUILD_DONE__ === true, null, { timeout: 120000 });
  const buildError = await page.evaluate(() => window.__BUILD_ERROR__ ?? null);
  if (buildError) throw new Error('build page failed: ' + buildError);
  const product = await page.evaluate(() => window.__PRODUCT__);
  fs.writeFileSync(path.join(here, 'hello.js'), product);
  console.log(`hello.js: single-file product, ${product.length} bytes`);

  if (!buildOnly) {
    await page.goto(`${base}/run.html`);
    await page.waitForFunction(() => window.__DONE__ === true, null, { timeout: 60000 });
    const run = await page.evaluate(() => window.__RUN__);
    console.log('--- page output ---');
    process.stdout.write(run.text);
    console.log(`--- guest exit code: ${run.code} ---`);
    if (run.code !== 0) process.exitCode = 1;
  }

  if (keepServing) {
    console.log(`serving at ${base}/run.html (Ctrl-C to stop)`);
    await new Promise(() => {});
  }
} finally {
  await browser.close().catch(() => {});
  if (!keepServing) server.close();
}
