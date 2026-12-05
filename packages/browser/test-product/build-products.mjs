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
 * calls TinycProduct.run(), and the product's side module
 * files) and a build-report.json with product forms, sizes,
 * sha256 hashes (new vs old), the declared needed lists and
 * the bundled unit lists. The toolchain units a product
 * depends on are embedded in the product file (the report's
 * `bundled` list); the user's own side modules are not —
 * they are DLL-level products of their own, placed beside
 * the product as complete side module files (the report's
 * per-side records), for the product's runtime to load from
 * its directory. The dlchain-missing case is the dlchain
 * product placed without its side file: the runner's
 * negative control for the dlopen channel. The two curl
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

  const place = (caseName, productFile, runnableJs, sideFiles = {}) => {
    const dir = path.join(outDir, caseName);
    fs.mkdirSync(dir, { recursive: true });
    fs.writeFileSync(path.join(dir, productFile), runnableJs);
    fs.writeFileSync(path.join(dir, 'index.html'), exampleHtml(productFile));
    for (const [file, text] of Object.entries(sideFiles)) {
      fs.writeFileSync(path.join(dir, file), text);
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

  // The side module files each case's directory carries: the
  // complete side module file of every user library the
  // product loads by name — through its needed list, or
  // through the dlopen call no list records.
  const caseSides = (name, sides) => {
    const file = (n) => [`lib${n}.tinyc.js`, sides[n].sideText];
    switch (name) {
      case 'dlopen': return Object.fromEntries([file('answer')]);
      case 'dlfile': return Object.fromEntries([file('fileprobe')]);
      case 'chain': return Object.fromEntries([file('a'), file('b')]);
      case 'sysrootview': return Object.fromEntries([file('a'), file('b')]);
      case 'dlchain':
      case 'chaincrypto': return Object.fromEntries([file('sidecrypto')]);
      default: return {};
    }
  };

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
      exe: descriptor.exe,
      dll: descriptor.dll,
    };
    place(name, `${name}.js`, entry.runnableJs,
      caseSides(name, builtNew.sides));
  }

  for (const [name, entry] of Object.entries(builtNew.sides)) {
    const sideDescriptor = descriptorOf(entry.sideText);
    report.sides[name] = {
      unitBytes: Buffer.byteLength(entry.unitText),
      sideBytes: Buffer.byteLength(entry.sideText),
      exe: sideDescriptor.exe,
      dll: sideDescriptor.dll,
      needed: sideDescriptor.needed,
      bundled: sideDescriptor.bundled ?? [],
    };
  }

  // Negative control: the dlchain product placed without the
  // side file it dlopens — the run's dlopen fails the C way.
  place('dlchain-missing', 'dlchain.js', builtNew.cases.dlchain.runnableJs);

  // The host dl cases: file sets only — the runner writes
  // their pages, which drive TinycProduct.dlopen/dlsym/
  // dlclose/dlerror against the product files placed here.
  // The host file in each set is the dlopen product (a
  // process-form bundle; the page includes it for its
  // TinycProduct surface and never runs it). The run-* sets
  // hold one library file alone: the page includes it and
  // calls run() on it.
  const placeFiles = (caseName, files) => {
    const dir = path.join(outDir, caseName);
    fs.mkdirSync(dir, { recursive: true });
    for (const [file, text] of Object.entries(files)) {
      fs.writeFileSync(path.join(dir, file), text);
    }
  };
  const hostFile = { 'dlopen.js': builtNew.cases.dlopen.runnableJs };
  placeFiles('dl-pure', {
    ...hostFile, 'libanswer.tinyc.js': builtNew.sides.answer.sideText,
  });
  placeFiles('dl-dualmain', {
    ...hostFile, 'dualmain.js': builtNew.cases.dualmain.runnableJs,
  });
  placeFiles('dl-puremain', {
    ...hostFile, 'puremain.js': builtNew.cases.puremain.runnableJs,
  });
  placeFiles('dl-dual-lib', {
    ...hostFile, 'libdual.tinyc.js': builtNew.sides.dual.sideText,
  });
  placeFiles('dl-dualfunc', {
    ...hostFile, 'dualfunc.js': builtNew.cases.dualfunc.runnableJs,
  });
  placeFiles('run-dual-lib', {
    'libdual.tinyc.js': builtNew.sides.dual.sideText,
  });
  placeFiles('run-pure-lib', {
    'libanswer.tinyc.js': builtNew.sides.answer.sideText,
  });

  // The two curl cases share the curl product; their example
  // pages are the runner's to write (they carry the test
  // servers' addresses as the program's argument), so only
  // the product file is placed, under each case's own name.
  fs.rmSync(path.join(outDir, 'curl'), { recursive: true, force: true });
  placeBare('curlhttp', 'curlhttp.js', builtNew.cases.curl.runnableJs);
  placeBare('curlhttps', 'curlhttps.js', builtNew.cases.curl.runnableJs);

  // The read-through case: the guest opens /rt-data.js,
  // which its file space does not hold. Beside the product
  // sits the file channel's script-form payload for that
  // path — a script registering the file's bytes in the
  // file registry and counting its own loads — which is
  // what the file:// leg retrieves; the runner's HTTP
  // server answers the same URL with the plain bytes for
  // the http leg. The example page reports the payload's
  // load count after the run, so the runner can assert the
  // second open came from the written-back cache in both
  // modes (one load on file://, none over http).
  const RT_CONTENT = 'tinyc read-through payload 131';
  const rtDir = path.join(outDir, 'fileread');
  fs.writeFileSync(path.join(rtDir, 'rt-data.js'),
    '(globalThis.__TINYC_FILE_REGISTRY__ ??= {})["/rt-data.js"] = ' +
    `${JSON.stringify(Buffer.from(RT_CONTENT).toString('base64'))};\n` +
    'globalThis.__RT_FILE_LOADS__ =\n' +
    '  (globalThis.__RT_FILE_LOADS__ ?? 0) + 1;\n');
  fs.writeFileSync(path.join(rtDir, 'index.html'),
    '<!doctype html>\n<meta charset="utf-8">\n' +
    '<script src="./fileread.js"></script>\n' +
    '<script>\n' +
    'TinycProduct.run().then(\n' +
    '  (code) => {\n' +
    "    console.log('script loads: ' +\n" +
    '      (globalThis.__RT_FILE_LOADS__ ?? 0));\n' +
    "    console.log('exit: ' + code);\n" +
    '  },\n' +
    "  (err) => console.error('run failed: ' + err.message));\n" +
    '</script>\n');

  // The file-open case: the guest opens /fo-data.js, which
  // its file space does not hold, and imports nothing else
  // of note — the export classified the product into the
  // process form on the file-open import alone (asserted
  // with the runtime-form probes below). The placement is
  // the read-through case's pair: the file channel's
  // script-form payload for that path, for the file:// leg,
  // and an example page reporting the payload's load count;
  // the runner's HTTP server answers the same URL with the
  // plain bytes for the http leg and counts the hits.
  const FO_CONTENT = 'tinyc file-open payload 133';
  const foDir = path.join(outDir, 'fileopen');
  fs.writeFileSync(path.join(foDir, 'fo-data.js'),
    '(globalThis.__TINYC_FILE_REGISTRY__ ??= {})["/fo-data.js"] = ' +
    `${JSON.stringify(Buffer.from(FO_CONTENT).toString('base64'))};\n` +
    'globalThis.__FO_FILE_LOADS__ =\n' +
    '  (globalThis.__FO_FILE_LOADS__ ?? 0) + 1;\n');
  fs.writeFileSync(path.join(foDir, 'index.html'),
    '<!doctype html>\n<meta charset="utf-8">\n' +
    '<script src="./fileopen.js"></script>\n' +
    '<script>\n' +
    'TinycProduct.run().then(\n' +
    '  (code) => {\n' +
    "    console.log('script loads: ' +\n" +
    '      (globalThis.__FO_FILE_LOADS__ ?? 0));\n' +
    "    console.log('exit: ' + code);\n" +
    '  },\n' +
    "  (err) => console.error('run failed: ' + err.message));\n" +
    '</script>\n');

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

  // The export-form probes the builder recorded, and the
  // declaration shape of the products and side modules: the
  // export has no sideModules option; a side module leaves
  // as a complete product file in the library role, carrying
  // its own runtime units and declaring its user peers; a
  // main product declares the user side modules it loads by
  // name and embeds none of them.
  const probes = builtNew.exportProbes;
  if (!probes) throw new Error('builder recorded no export probes');
  if (!probes.sideModulesRefused.error ||
      !probes.sideModulesRefused.error.includes('not an export option')) {
    throw new Error(
      `sideModules was not refused as an export option: ` +
      JSON.stringify(probes.sideModulesRefused));
  }
  const sideRegs = probes.sideExport.registrations;
  if (!sideRegs.length ||
      sideRegs[sideRegs.length - 1] !== 'libsidecrypto.tinyc.js' ||
      !sideRegs.every((f) => f === 'libsidecrypto.tinyc.js' ||
        f === 'libtcc1.tinyc.js')) {
    throw new Error(
      `side module file carries unexpected registrations: ` +
      JSON.stringify(sideRegs));
  }
  const expectNeeded = (owner, actual, wanted) => {
    if (JSON.stringify(actual) !== JSON.stringify(wanted)) {
      throw new Error(
        `${owner} needed ${JSON.stringify(actual)} != ` +
        JSON.stringify(wanted));
    }
  };
  expectNeeded('dlopen product', report.cases.dlopen.needed, []);
  expectNeeded('chain product', report.cases.chain.needed, ['liba']);
  expectNeeded('dlchain product', report.cases.dlchain.needed, []);
  expectNeeded('chaincrypto product', report.cases.chaincrypto.needed,
    ['libsidecrypto']);
  expectNeeded('liba side module', report.sides.a.needed, ['libb']);
  expectNeeded('libb side module', report.sides.b.needed, []);
  expectNeeded('libsidecrypto side module',
    report.sides.sidecrypto.needed, []);
  for (const [name, side] of Object.entries(report.sides)) {
    if (!side.dll) {
      throw new Error(
        `side module ${name} is registered without the dll ` +
        `attribute (exe=${JSON.stringify(side.exe)}, ` +
        `dll=${JSON.stringify(side.dll)}), so it is not loadable`);
    }
  }
  // Every product's form: a dylink unit — the one form the
  // linker emits, for main products and side modules alike.
  for (const [name, entry] of Object.entries(report.cases)) {
    if (entry.form !== 'dylink unit') {
      throw new Error(
        `product ${name} has form ${JSON.stringify(entry.form)}, ` +
        `not the dylink unit form`);
    }
  }
  // The recorded identity attributes: the link-time choice,
  // carried into each product file — the exe attribute on a
  // main product, the dll attribute on a side module, and
  // both wherever -rdynamic was linked.
  const expectAttrs = (owner, actual, wanted) => {
    if (actual.exe !== wanted.exe || actual.dll !== wanted.dll) {
      throw new Error(
        `${owner} attributes ${JSON.stringify(actual)} != ` +
        JSON.stringify(wanted));
    }
  };
  expectAttrs('puremain product', report.cases.puremain,
    { exe: true, dll: false });
  expectAttrs('dualmain product', report.cases.dualmain,
    { exe: true, dll: true });
  expectAttrs('dualfunc product', report.cases.dualfunc,
    { exe: true, dll: true });
  expectAttrs('libanswer side module', report.sides.answer,
    { exe: false, dll: true });
  expectAttrs('libdual side module', report.sides.dual,
    { exe: true, dll: true });
  // The composition probes: what each bundle carries, by the
  // shared file resolution's registry name — a marker only
  // the file machinery's text contains (a bundle's wasm rides
  // as base64, whose alphabet has no underscore, so the
  // marker cannot occur inside it). Every product carries
  // the one runtime form; the file machinery is wired into
  // it exactly when the product's surface reaches files:
  // fileopen imports the file-open surface, dlfile can dlopen
  // (dynamic loading counts as a file reference — the library
  // it brings in may use files), hello reaches for neither.
  const carriesFileMachinery = (runnableJs) =>
    runnableJs.includes('__TINYC_FILE_REGISTRY__');
  report.compositions = {
    hello: carriesFileMachinery(builtNew.cases.hello.runnableJs),
    fileopen: carriesFileMachinery(builtNew.cases.fileopen.runnableJs),
    dlfile: carriesFileMachinery(builtNew.cases.dlfile.runnableJs),
  };
  if (report.compositions.hello !== false) {
    throw new Error(
      'hello product carries the file machinery, which its ' +
      'surface never reaches for');
  }
  if (report.compositions.fileopen !== true) {
    throw new Error(
      'fileopen product does not carry the file machinery its ' +
      'file-open import requires');
  }
  if (report.compositions.dlfile !== true) {
    throw new Error(
      'dlfile product does not carry the file machinery its ' +
      'dlopen capability requires');
  }
  expectNeeded('sysrootview product',
    report.cases.sysrootview.needed, ['liba']);
  // The sysroot view of a product run attached to the
  // builder instance (round 135): the instance's extraction
  // staged the whole compiler environment into the FS the
  // run shares, and the product's world must show only its
  // own loaded units under /sysroot — never the headers,
  // archives or stamp the compiler staged. Its writes
  // under /sysroot must read back within the run yet never
  // land in the shared store.
  const viewProblems = [];
  const viewOut = builtNew.attachedView?.out ?? '';
  for (const line of [
    'a_value: 42',
    'DIR /sysroot : .,..,lib (3 entries)',
    'DIR /sysroot/lib : .,..,libtcc1.tinyc.js (3 entries)',
    'DIR /sysroot/include : FAIL errno=2',
    'OPEN /sysroot/include/stdio.h : FAIL',
    'OPEN /sysroot/lib/libcurl.a : FAIL',
    'OPEN /sysroot/lib/libtcc1.a : FAIL',
    'OPEN /sysroot/lib/libtcc1.tinyc.js : OK',
    'probe done',
  ]) {
    if (!viewOut.includes(line)) {
      viewProblems.push(`attached view missing ${JSON.stringify(line)}`);
    }
  }
  if (builtNew.attachedView?.code !== 0) {
    viewProblems.push(
      `attached view exit ${builtNew.attachedView?.code}, want 0`);
  }
  const wr = builtNew.attachedWrite ?? {};
  if (!String(wr.out ?? '').includes(
      'READBACK /sysroot/lib/evil.tinyc.js : OK planted-by-guest')) {
    viewProblems.push('write probe did not read its /sysroot write back');
  }
  if (!String(wr.out ?? '').includes(
      'READBACK /work-note.txt : OK guest-note')) {
    viewProblems.push('write probe did not read its plain write back');
  }
  if (wr.evilInStore !== false) {
    viewProblems.push('guest /sysroot write landed in the shared store');
  }
  if (wr.noteInStore !== true) {
    viewProblems.push('guest write outside /sysroot did not land');
  }
  if (viewProblems.length) {
    throw new Error(
      `sysroot view: ${viewProblems.join('; ')}\n` +
      `attached view output:\n${viewOut}\n` +
      `write probe output:\n${wr.out ?? ''}`);
  }
  report.attachedView = builtNew.attachedView;
  report.attachedWrite = builtNew.attachedWrite;
  report.exportProbes = probes;

  fs.writeFileSync(path.join(outDir, 'build-report.json'),
    JSON.stringify(report, null, 2) + '\n');
  console.log(JSON.stringify(report, null, 2));
  console.log(`cases written under ${outDir}`);
} finally {
  if (browser) await browser.close();
  server.close();
}
