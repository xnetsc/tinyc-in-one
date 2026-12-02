#!/usr/bin/env node
/* Run the runnable JS product cases built by build-products.mjs.
 *
 * Every positive case is opened twice in headless Chromium —
 * once over http, once as a file:// page — with nothing in the
 * case directory but the product JS, the example page and the
 * side module files the build script placed beside the product.
 * The example page only includes the product JS and calls
 * TinycProduct.run(); the assertions read the page console.
 *
 * Negative controls: the chain case with libb removed must fail
 * naming libb, the pcre case with libpcre2 removed must fail
 * naming libpcre2, and no example page may name a side module
 * file (the loader resolves the chain; the page never does).
 *
 * Usage: node build-products.mjs && node run-products.mjs
 */
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const outDir = path.join(here, 'out');
if (!fs.existsSync(path.join(outDir, 'build-report.json'))) {
  console.error('out/ not built; run build-products.mjs first');
  process.exit(2);
}

const requireFromPw = createRequire(path.join(
  process.env.TINYC_PLAYWRIGHT_DIR ??
  path.join(process.env.HOME, 'workspace/ci-repro-browser'), 'noop.js'));
const { chromium } = requireFromPw('playwright');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript',
};
const server = http.createServer(async (req, res) => {
  try {
    const urlPath = decodeURIComponent(new URL(req.url, 'http://x').pathname);
    const file = path.normalize(path.join(outDir, urlPath));
    if (!file.startsWith(outDir)) throw new Error('bad path');
    const data = await fs.promises.readFile(file);
    res.writeHead(200, {
      'content-type': MIME[path.extname(file)] || 'application/octet-stream',
    });
    res.end(data);
  } catch {
    res.writeHead(404);
    res.end('not found');
  }
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}`;

const CASES = [
  { name: 'hello', expect: ['hello from wasm32', 'exit: 0'] },
  {
    name: 'threads',
    expect: [
      'thread 0 done', 'thread 1 done', 'thread 2 done',
      'thread 3 done', 'counter: 400', 'tier: simulated',
      'exit: 0',
    ],
    onlyFiles: ['index.html', 'threads.js'],
  },
  { name: 'div', expect: ['div: 12727504021', 'exit: 0'] },
  { name: 'pcre', expect: ['pcre2 match: ell', 'exit: 0'] },
  { name: 'chain', expect: ['chain: 42', 'exit: 0'] },
  {
    name: 'chain-missing-b', httpOnly: true,
    expectError: ['run failed:', '"libb"'],
  },
  {
    name: 'pcre-missing', httpOnly: true,
    expectError: ['run failed:', '"libpcre2"'],
  },
];

let failures = 0;
const check = (label, ok, detail = '') => {
  console.log(`${ok ? 'PASS' : 'FAIL'} ${label}${ok ? '' : ` — ${detail}`}`);
  if (!ok) failures++;
};

async function runPage(browser, url) {
  const page = await browser.newPage();
  const lines = [];
  page.on('console', (m) => lines.push(m.text()));
  page.on('pageerror', (e) => lines.push(`pageerror: ${e.message}`));
  await page.goto(url);
  const deadline = Date.now() + 120000;
  while (Date.now() < deadline) {
    if (lines.some((l) => l.includes('exit: ') || l.includes('run failed:'))) {
      break;
    }
    await new Promise((r) => setTimeout(r, 200));
  }
  await page.close();
  return lines.join('\n');
}

let browser;
try {
  browser = await chromium.launch({ args: ['--no-sandbox'] });
  // The worker case: hello.js loaded with importScripts inside
  // a dedicated worker and run there (http only; Chrome does
  // not spawn workers from file:// pages).
  {
    const output = await runPage(browser, `${base}/hello/worker.html`);
    check('hello in a worker via importScripts',
      output.includes('hello from wasm32') &&
        output.includes('worker exit: 0'),
      `output:\n${output}`);
  }
  for (const c of CASES) {
    const modes = c.httpOnly ? ['http'] : ['http', 'file'];
    for (const mode of modes) {
      const url = mode === 'http'
        ? `${base}/${c.name}/index.html`
        : pathToFileURL(path.join(outDir, c.name, 'index.html')).href;
      const output = await runPage(browser, url);
      if (c.name === 'threads') {
        console.log(`[threads via ${mode}]\n${output}`);
      }
      const wanted = c.expectError ?? c.expect;
      const missing = wanted.filter((s) => !output.includes(s));
      check(`${c.name} via ${mode}`, missing.length === 0,
        `missing ${JSON.stringify(missing)} in output:\n${output}`);
    }
    // The example page must not name any side module file: the
    // loader resolves the declared chain, the page never does.
    const html = fs.readFileSync(path.join(outDir, c.name, 'index.html'),
      'utf8');
    check(`${c.name} example names no side module`,
      !/lib(a|b|pcre2|tcc1)[\w.-]*\.tinyc\.js/.test(html),
      'example html references a side module file');
    // Cases with onlyFiles assert the deployment directory's
    // exact contents (the pthread case: the product file alone
    // beside the page — its shims are part of the product's
    // own runtime, not side modules).
    if (c.onlyFiles) {
      const files = fs.readdirSync(path.join(outDir, c.name)).sort();
      check(`${c.name} directory holds only the product and the page`,
        JSON.stringify(files) === JSON.stringify([...c.onlyFiles].sort()),
        `directory holds ${JSON.stringify(files)}`);
    }
  }
} finally {
  if (browser) await browser.close();
  server.close();
}
console.log(failures === 0
  ? 'PRODUCT TESTS: PASS'
  : `PRODUCT TESTS: ${failures} FAILURES`);
process.exit(failures === 0 ? 0 : 1);
