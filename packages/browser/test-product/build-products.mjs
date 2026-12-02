#!/usr/bin/env node
/* Build the runnable JS product test cases.
 *
 * Drives builder.html in headless Chromium twice: once against
 * this package (?pkg=/new/) and once against the pristine
 * package named by TINYC_OLD_PKG (default ~/workspace/
 * tinyc-embedded/packages/browser, ?pkg=/old/), which predates
 * exportRunnableJs and yields only the raw products — the
 * byte-stability comparison's other side.
 *
 * Writes the case tree under ./out/ (one directory per case:
 * the product JS, an example page that only includes it and
 * calls TinycProduct.run(), and the side module files the
 * product declares, placed beside it by this script) and a
 * build-report.json with product forms, sizes, sha256 hashes
 * (new vs old) and the declared needed lists.
 *
 * Usage: node build-products.mjs
 */
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const pkgNew = path.resolve(here, '..');
const pkgOld = process.env.TINYC_OLD_PKG ??
  path.join(process.env.HOME, 'workspace/tinyc-embedded/packages/browser');
const outDir = path.join(here, 'out');
const sysrootLib = path.join(pkgNew, 'sysroot-lib', 'wasm32-wasi');

const requireFromPw = createRequire(path.join(
  process.env.TINYC_PLAYWRIGHT_DIR ??
  path.join(process.env.HOME, 'workspace/ci-repro-browser'), 'noop.js'));
const { chromium } = requireFromPw('playwright');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.mjs': 'text/javascript',
  '.js': 'text/javascript',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
  '.c': 'text/plain; charset=utf-8',
};

const roots = { '/new/': pkgNew, '/old/': pkgOld };
const server = http.createServer(async (req, res) => {
  try {
    const urlPath = decodeURIComponent(new URL(req.url, 'http://x').pathname);
    const prefix = Object.keys(roots).find((p) => urlPath.startsWith(p));
    if (!prefix) throw new Error('no root');
    const file = path.normalize(
      path.join(roots[prefix], urlPath.slice(prefix.length)));
    if (!file.startsWith(roots[prefix])) throw new Error('bad path');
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

const sha256 = (buf) => createHash('sha256').update(buf).digest('hex');

function descriptorOf(runnableJs) {
  const marker = 'TinycProduct.register(';
  const at = runnableJs.lastIndexOf(marker);
  if (at < 0) throw new Error('runnable JS carries no register trailer');
  return JSON.parse(
    runnableJs.slice(at + marker.length, runnableJs.lastIndexOf(');')));
}

function exampleHtml(productFile) {
  return '<!doctype html>\n<meta charset="utf-8">\n' +
    `<script src="./${productFile}"></script>\n` +
    '<script>\n' +
    'TinycProduct.run().then(\n' +
    "  (code) => console.log('exit: ' + code),\n" +
    "  (err) => console.error('run failed: ' + err.message));\n" +
    '</script>\n';
}

async function buildIn(browser, pkgParam) {
  const page = await browser.newPage();
  page.on('pageerror', (e) => console.log(`[builder pageerror] ${e.message}`));
  page.on('console', (m) => {
    if (m.type() === 'error') console.log(`[builder console] ${m.text()}`);
  });
  await page.goto(
    `${base}/new/test-product/builder.html?pkg=${pkgParam}`);
  await page.waitForFunction(() => window.__BUILD_DONE__ === true,
    null, { timeout: 300000 });
  const error = await page.evaluate(() => window.__BUILD_ERROR__ ?? null);
  if (error) throw new Error(`builder failed (${pkgParam}): ${error}`);
  const build = await page.evaluate(() => window.__BUILD__);
  await page.close();
  return build;
}

let browser;
try {
  browser = await chromium.launch({ args: ['--no-sandbox'] });
  const builtNew = await buildIn(browser, '/new/');
  const builtOld = await buildIn(browser, '/old/');
  await browser.close();
  browser = null;

  fs.rmSync(outDir, { recursive: true, force: true });
  const report = { cases: {}, sides: {} };

  const place = (caseName, productFile, runnableJs, sideFiles) => {
    const dir = path.join(outDir, caseName);
    fs.mkdirSync(dir, { recursive: true });
    fs.writeFileSync(path.join(dir, productFile), runnableJs);
    fs.writeFileSync(path.join(dir, 'index.html'), exampleHtml(productFile));
    for (const [name, content] of Object.entries(sideFiles)) {
      fs.writeFileSync(path.join(dir, name), content);
    }
  };

  const sysrootSide = (file) =>
    fs.readFileSync(path.join(sysrootLib, file), 'utf8');

  for (const [name, entry] of Object.entries(builtNew.cases)) {
    const productBytes = Buffer.from(entry.productB64, 'base64');
    const oldBytes = Buffer.from(builtOld.cases[name].productB64, 'base64');
    const descriptor = descriptorOf(entry.runnableJs);
    const form = productBytes.subarray(0, 4).equals(
      Buffer.from([0x00, 0x61, 0x73, 0x6d])) ? 'raw wasm' : 'dylink unit';
    report.cases[name] = {
      form,
      productBytes: productBytes.length,
      runnableJsBytes: Buffer.byteLength(entry.runnableJs),
      sha256New: sha256(productBytes),
      sha256Old: sha256(oldBytes),
      bytesStable: sha256(productBytes) === sha256(oldBytes),
      needed: descriptor.needed,
      programName: descriptor.name,
      fileName: descriptor.fileName,
    };
    // The declared sysroot side modules are placed beside the
    // product by this script (deployment is the user's side of
    // the form; the export itself copies nothing). A needed
    // name resolves to a file through the loader's staged
    // forms (the name, then with the .tinyc.js extension, then
    // with the lib prefix).
    const sides = {};
    for (const needed of descriptor.needed) {
      const withExt = needed.endsWith('.tinyc.js')
        ? needed : `${needed}.tinyc.js`;
      const forms = [needed, withExt,
        ...(needed.startsWith('lib') ? [] : [`lib${withExt}`])];
      for (const form of forms) {
        if (fs.existsSync(path.join(sysrootLib, form))) {
          sides[form] = sysrootSide(form);
          break;
        }
      }
    }
    place(name, `${name}.js`, entry.runnableJs, sides);
  }

  for (const [name, entry] of Object.entries(builtNew.sides)) {
    report.sides[name] = {
      unitBytes: Buffer.byteLength(entry.unitText),
      exportIsUnitText: entry.runnableJs === entry.unitText,
    };
  }

  // The two-level chain: chain.js declares liba, liba declares
  // libb; both side files are the -shared products themselves.
  const chainSides = {
    'liba.tinyc.js': builtNew.sides.a.runnableJs,
    'libb.tinyc.js': builtNew.sides.b.runnableJs,
  };
  // 'chain' was already placed with no sysroot sides; rewrite its
  // directory with the chain side files beside the product.
  place('chain', 'chain.js', builtNew.cases.chain.runnableJs, chainSides);
  // Negative control: libb missing from the product directory.
  place('chain-missing-b', 'chain.js', builtNew.cases.chain.runnableJs, {
    'liba.tinyc.js': builtNew.sides.a.runnableJs,
  });
  // Negative control: the declared libpcre2 missing.
  place('pcre-missing', 'pcre.js', builtNew.cases.pcre.runnableJs, {});

  // The threads case's example page additionally reports the
  // environment's isolation facts and the tier the run actually
  // used, so the run log carries both as evidence.
  fs.writeFileSync(path.join(outDir, 'threads', 'index.html'),
    '<!doctype html>\n<meta charset="utf-8">\n' +
    '<script src="./threads.js"></script>\n' +
    '<script>\n' +
    "console.log('env: crossOriginIsolated=' + self.crossOriginIsolated +\n" +
    "  ' SharedArrayBuffer=' + (typeof SharedArrayBuffer !== 'undefined'));\n" +
    'TinycProduct.run().then(\n' +
    '  (code) => {\n' +
    "    console.log('tier: ' + TinycProduct.getLastRunTier());\n" +
    "    console.log('exit: ' + code);\n" +
    '  },\n' +
    "  (err) => console.error('run failed: ' + err.message));\n" +
    '</script>\n');

  // The worker case lives in the hello directory: a worker
  // script that importScripts the product file and runs it.
  for (const f of ['worker.js', 'worker.html']) {
    fs.copyFileSync(path.join(here, 'worker', f),
      path.join(outDir, 'hello', f));
  }

  fs.writeFileSync(path.join(outDir, 'build-report.json'),
    JSON.stringify(report, null, 2) + '\n');
  console.log(JSON.stringify(report, null, 2));
  console.log(`cases written under ${outDir}`);
} finally {
  if (browser) await browser.close();
  server.close();
}
