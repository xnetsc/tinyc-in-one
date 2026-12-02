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
 * (new vs old), the declared needed lists and the bundled
 * unit lists. Toolchain units are part of the product file
 * (the report's `bundled` list), never placed beside it; the
 * only files placed are the user's own side modules — the
 * chain libraries, the dlopen case's library and the
 * sidecrypto library of the two-level cases. The two curl
 * cases share one product and get their example pages from
 * the runner, which knows the test servers' addresses.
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

  // A case whose example page the runner writes (it needs the
  // test servers' addresses): only the product file is placed.
  const placeBare = (caseName, productFile, runnableJs) => {
    const dir = path.join(outDir, caseName);
    fs.mkdirSync(dir, { recursive: true });
    fs.writeFileSync(path.join(dir, productFile), runnableJs);
  };

  // The example page of a thread case additionally reports the
  // environment's isolation facts and the tier the run actually
  // used, so the run log carries both as evidence.
  const tierPage = (productFile) =>
    '<!doctype html>\n<meta charset="utf-8">\n' +
    `<script src="./${productFile}"></script>\n` +
    '<script>\n' +
    "console.log('env: crossOriginIsolated=' + self.crossOriginIsolated +\n" +
    "  ' SharedArrayBuffer=' + (typeof SharedArrayBuffer !== 'undefined'));\n" +
    'TinycProduct.run().then(\n' +
    '  (code) => {\n' +
    "    console.log('tier: ' + TinycProduct.getLastRunTier());\n" +
    "    console.log('exit: ' + code);\n" +
    '  },\n' +
    "  (err) => console.error('run failed: ' + err.message));\n" +
    '</script>\n';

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
      bundled: descriptor.bundled ?? [],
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

  // The two-level cases through a toolchain unit: the user's
  // side library (which itself depends on the mbedTLS unit)
  // is placed beside each product; no toolchain file is
  // placed — the mbedTLS unit must be inside the product
  // files, which the report's bundled lists show.
  place('dlchain', 'dlchain.js', builtNew.cases.dlchain.runnableJs, {
    'libsidecrypto.tinyc.js': builtNew.sides.sidecrypto.unitText,
  });
  // Negative control: the side library is not beside the
  // product, so the dlopen fails the C way.
  place('dlchain-missing-side', 'dlchain.js',
    builtNew.cases.dlchain.runnableJs, {});
  place('chaincrypto', 'chaincrypto.js',
    builtNew.cases.chaincrypto.runnableJs, {
      'libsidecrypto.tinyc.js': builtNew.sides.sidecrypto.unitText,
    });

  // The dlopen case's library is the user's own side file:
  // placed beside the product, opened by name at run time.
  fs.writeFileSync(path.join(outDir, 'dlopen', 'libanswer.tinyc.js'),
    builtNew.sides.answer.unitText);

  // The two curl cases share the curl product; their example
  // pages are the runner's to write (they carry the test
  // servers' addresses as the program's argument), so only
  // the product file is placed, under each case's own name.
  fs.rmSync(path.join(outDir, 'curl'), { recursive: true, force: true });
  placeBare('curlhttp', 'curlhttp.js', builtNew.cases.curl.runnableJs);
  placeBare('curlhttps', 'curlhttps.js', builtNew.cases.curl.runnableJs);

  // The thread cases' example pages report the environment's
  // isolation facts and the tier the run actually used, so
  // the run log carries both as evidence.
  for (const name of ['threads', 'witness', 'sync']) {
    fs.writeFileSync(path.join(outDir, name, 'index.html'),
      tierPage(`${name}.js`));
  }

  // The worker case lives in the hello directory: a worker
  // script that importScripts the product file and runs it.
  for (const f of ['worker.js', 'worker.html']) {
    fs.copyFileSync(path.join(here, 'worker', f),
      path.join(outDir, 'hello', f));
  }

  // The export-form probes the builder recorded for dlchain:
  // every sideModules form yields the same bundled closure,
  // and a declaration the export cannot honor fails naming
  // the entry.
  const probes = builtNew.exportProbes;
  if (!probes) throw new Error('builder recorded no export probes');
  const dlchainBundled = report.cases.dlchain.bundled;
  const sameBundled = (a, b) =>
    JSON.stringify([...a].sort()) === JSON.stringify([...b].sort());
  if (!probes.objectForm.bundled ||
      !sameBundled(probes.objectForm.bundled, dlchainBundled)) {
    throw new Error(
      `object-form sideModules bundled ${JSON.stringify(probes.objectForm)}` +
      ` != dlchain bundled ${JSON.stringify(dlchainBundled)}`);
  }
  if (!probes.pathForm.bundled ||
      !sameBundled(probes.pathForm.bundled, dlchainBundled)) {
    throw new Error(
      `path-form sideModules bundled ${JSON.stringify(probes.pathForm)}` +
      ` != dlchain bundled ${JSON.stringify(dlchainBundled)}`);
  }
  if (!probes.missing.error || !probes.missing.error.includes('libnosuch')) {
    throw new Error(
      `missing sideModules entry did not fail naming it: ` +
      JSON.stringify(probes.missing));
  }
  if (!probes.nonUnit.error || !probes.nonUnit.error.includes('libfake')) {
    throw new Error(
      `non-unit sideModules entry did not fail naming it: ` +
      JSON.stringify(probes.nonUnit));
  }
  if (!probes.badType.error || !probes.badType.error.includes('sideModules')) {
    throw new Error(
      `bad sideModules type did not fail naming the option: ` +
      JSON.stringify(probes.badType));
  }
  report.exportProbes = probes;

  fs.writeFileSync(path.join(outDir, 'build-report.json'),
    JSON.stringify(report, null, 2) + '\n');
  console.log(JSON.stringify(report, null, 2));
  console.log(`cases written under ${outDir}`);
} finally {
  if (browser) await browser.close();
  server.close();
}
