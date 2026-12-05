#!/usr/bin/env node
/* Run the runnable JS product cases built by build-products.mjs.
 *
 * Every positive case is opened twice in headless Chromium —
 * once over http, once as a file:// page — with nothing in
 * the case directory but the product JS, the example page,
 * and the product's side module files: the toolchain units a
 * product depends on are embedded in the product file; the
 * user's own side modules are complete product files of
 * their own, placed beside it and loaded by name. The http
 * server sends cross-origin isolation headers, so
 * http runs provide the real thread tier's conditions and
 * file:// runs do not; the thread cases assert the tier each
 * run actually used. The example page only includes the
 * product JS and calls TinycProduct.run(); the assertions
 * read the page console.
 *
 * Negative controls: the dlchain product placed without the
 * side module file it dlopens must fail the C way (a
 * null dlopen handle and exit 1); the witness case as a
 * file:// page must not complete (the cooperative tier
 * cannot schedule the releasing thread while main spins);
 * the HTTPS case points the curl product at a local TLS
 * server whose certificate the browser does not trust and
 * must fail the fetch — verification is on. No example page
 * may name a side module file (the loader resolves the
 * chain; the page never does).
 *
 * The runner also serves the payload the curl cases fetch:
 * /payload.txt over http, and the same bytes from a local
 * HTTPS server with a self-signed certificate (generated
 * with openssl at startup, under out/.tls/). For the
 * read-through case it serves the guest's data file at the
 * case's own URL and counts the hits: the guest opens the
 * file twice, and the write-back cache must keep the count
 * at one (on the file:// leg the same role is played by the
 * script-form payload beside the product, whose load count
 * the example page reports).
 *
 * Usage: node build-products.mjs && node run-products.mjs
 */
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import https from 'node:https';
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

const PAYLOAD = 'tinyc-curl-payload 42';
// The read-through case's file content: the HTTP server
// serves it at the fileread case's data URL (and counts the
// hits); the same bytes ride in the script-form payload the
// builder placed beside the product for the file:// leg.
const RT_CONTENT = 'tinyc read-through payload 131';
let rtHits = 0;
// The file-open case's file content, served and counted
// the same way at its own data URL.
const FO_CONTENT = 'tinyc file-open payload 133';
let foHits = 0;
const ISOLATION = {
  'Cross-Origin-Opener-Policy': 'same-origin',
  'Cross-Origin-Embedder-Policy': 'require-corp',
  'Cross-Origin-Resource-Policy': 'same-origin',
};
const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript',
};
const server = http.createServer(async (req, res) => {
  const urlPath = decodeURIComponent(new URL(req.url, 'http://x').pathname);
  if (urlPath === '/payload.txt') {
    res.writeHead(200, {
      'content-type': 'text/plain; charset=utf-8',
      'Access-Control-Allow-Origin': '*',
      ...ISOLATION,
    });
    res.end(PAYLOAD);
    return;
  }
  if (urlPath === '/fileread/rt-data.js') {
    rtHits++;
    res.writeHead(200, {
      'content-type': 'text/plain; charset=utf-8',
      'Access-Control-Allow-Origin': '*',
      ...ISOLATION,
    });
    res.end(RT_CONTENT);
    return;
  }
  if (urlPath === '/fileopen/fo-data.js') {
    foHits++;
    res.writeHead(200, {
      'content-type': 'text/plain; charset=utf-8',
      'Access-Control-Allow-Origin': '*',
      ...ISOLATION,
    });
    res.end(FO_CONTENT);
    return;
  }
  try {
    const file = path.normalize(path.join(outDir, urlPath));
    if (!file.startsWith(outDir)) throw new Error('bad path');
    const data = await fs.promises.readFile(file);
    res.writeHead(200, {
      'content-type': MIME[path.extname(file)] || 'application/octet-stream',
      ...ISOLATION,
    });
    res.end(data);
  } catch {
    res.writeHead(404, ISOLATION);
    res.end('not found');
  }
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}`;

// The local HTTPS server: a self-signed certificate for
// localhost / 127.0.0.1, generated for this run. The browser
// does not trust it, which is the point of the HTTPS case.
const tlsDir = path.join(outDir, '.tls');
fs.mkdirSync(tlsDir, { recursive: true });
execFileSync('openssl', [
  'req', '-x509', '-newkey', 'rsa:2048',
  '-keyout', path.join(tlsDir, 'key.pem'),
  '-out', path.join(tlsDir, 'cert.pem'),
  '-days', '3650', '-nodes', '-subj', '/CN=localhost',
  '-addext', 'subjectAltName=DNS:localhost,IP:127.0.0.1',
], { stdio: 'pipe' });
const tlsServer = https.createServer({
  key: fs.readFileSync(path.join(tlsDir, 'key.pem')),
  cert: fs.readFileSync(path.join(tlsDir, 'cert.pem')),
}, (req, res) => {
  res.writeHead(200, {
    'content-type': 'text/plain; charset=utf-8',
    'Access-Control-Allow-Origin': '*',
  });
  res.end(PAYLOAD);
});
await new Promise((r) => tlsServer.listen(0, '127.0.0.1', r));
const tlsBase = `https://127.0.0.1:${tlsServer.address().port}`;

// The curl cases' example pages carry the test servers'
// addresses to the program both as its argument (a dylink
// main receives it in argv) and as the TINYC_CURL_URL
// environment entry (a standalone product's main is called
// as main(0, 0) and reads it from the environment); the
// runner writes them now that the addresses exist.
const curlPage = (productFile, url) =>
  '<!doctype html>\n<meta charset="utf-8">\n' +
  `<script src="./${productFile}"></script>\n` +
  '<script>\n' +
  `TinycProduct.run({ args: ['curl', ${JSON.stringify(url)}], ` +
  `env: { TINYC_CURL_URL: ${JSON.stringify(url)} } }).then(\n` +
  "  (code) => console.log('exit: ' + code),\n" +
  "  (err) => console.error('run failed: ' + err.message));\n" +
  '</script>\n';
fs.writeFileSync(path.join(outDir, 'curlhttp', 'index.html'),
  curlPage('curlhttp.js', `${base}/payload.txt`));
fs.writeFileSync(path.join(outDir, 'curlhttps', 'index.html'),
  curlPage('curlhttps.js', `${tlsBase}/payload.txt`));

// The sysroot-view cases' pages: run the product, then log
// the /sysroot keys of the page's dylink registry — the
// loader namespace the run materialized, which must hold
// exactly the product's own units — before the exit line.
const viewPage = (productFile) =>
  '<!doctype html>\n<meta charset="utf-8">\n' +
  `<script src="./${productFile}"></script>\n` +
  '<script>\n' +
  'TinycProduct.run().then(\n' +
  '  (code) => {\n' +
  '    const keys = Object.keys(\n' +
  '      globalThis.__TINYC_DYLINK_REGISTRY__ ?? {})\n' +
  "      .filter((k) => k.startsWith('/sysroot/')).sort();\n" +
  "    console.log('registry sysroot: [' + keys.join(',') + ']');\n" +
  "    console.log('exit: ' + code);\n" +
  '  },\n' +
  "  (err) => console.error('run failed: ' + err.message));\n" +
  '</script>\n';
fs.writeFileSync(path.join(outDir, 'sysrootview', 'index.html'),
  viewPage('sysrootview.js'));
fs.writeFileSync(path.join(outDir, 'sysrootviewalone', 'index.html'),
  viewPage('sysrootviewalone.js'));

// The host dl cases' pages: each includes the host product
// file (for its TinycProduct surface; it is never run) and
// drives the dl series against the target file placed beside
// it, logging one line per fact the runner asserts. The
// run-* pages include the library file itself and call
// run() on it.
const dlPage = (body) =>
  '<!doctype html>\n<meta charset="utf-8">\n' +
  '<script src="./dlopen.js"></script>\n' +
  '<script>\n(async () => {\n' +
  body +
  "  console.log('exit: 0');\n" +
  '})().catch((err) => console.error(\'run failed: \' + err.message));\n' +
  '</script>\n';
const dlWrite = (caseName, body) => fs.writeFileSync(
  path.join(outDir, caseName, 'index.html'), dlPage(body));

dlWrite('dl-pure', `
  const missing = await TinycProduct.dlopen('libnosuch.js');
  console.log('dlopen missing: ' + missing);
  console.log('dlerror names it: ' +
    (TinycProduct.dlerror() || '').includes('libnosuch.js'));
  const h = await TinycProduct.dlopen('libanswer.tinyc.js');
  console.log('dlopen: ' + (h ? 'ok' : 'null'));
  console.log('dlerror after open: ' + TinycProduct.dlerror());
  const answer = TinycProduct.dlsym(h, 'answer');
  console.log('answer: ' + answer());
  console.log('missing sym: ' + TinycProduct.dlsym(h, 'nosuch'));
  console.log('dlerror names the symbol: ' +
    (TinycProduct.dlerror() || '').includes('nosuch'));
  console.log('dlclose: ' + TinycProduct.dlclose(h));
  console.log('dlsym after close: ' + TinycProduct.dlsym(h, 'answer'));
  console.log('dlerror after close: ' +
    (TinycProduct.dlerror() || '').includes('closed'));
  let refused = false;
  try { answer(); } catch { refused = true; }
  console.log('call after close refused: ' + refused);
`);
dlWrite('dl-dualmain', `
  const h = await TinycProduct.dlopen('dualmain.js');
  console.log('dlopen: ' + (h ? 'ok' : 'null'));
  console.log('dual_value: ' + TinycProduct.dlsym(h, 'dual_value')());
  console.log('dual_main_ran: ' + TinycProduct.dlsym(h, 'dual_main_ran')());
  const addr = TinycProduct.dlsym(h, 'dual_counter');
  console.log('counter is an address: ' +
    (typeof addr === 'number' && addr > 0));
  console.log('dlclose: ' + TinycProduct.dlclose(h));
`);
dlWrite('dl-puremain', `
  const h = await TinycProduct.dlopen('puremain.js');
  console.log('dlopen: ' + h);
  console.log('dlerror names the identity: ' +
    (TinycProduct.dlerror() || '').includes('pure executable'));
`);
dlWrite('dl-dual-lib', `
  const h = await TinycProduct.dlopen('libdual.tinyc.js');
  console.log('dlopen: ' + (h ? 'ok' : 'null'));
  console.log('dual_value: ' + TinycProduct.dlsym(h, 'dual_value')());
  console.log('dual_main_ran: ' + TinycProduct.dlsym(h, 'dual_main_ran')());
  console.log('dlclose: ' + TinycProduct.dlclose(h));
`);
dlWrite('dl-dualfunc', `
  const h = await TinycProduct.dlopen('dualfunc.js');
  console.log('dlopen: ' + (h ? 'ok' : 'null'));
  console.log('fortytwo: ' + TinycProduct.dlsym(h, 'fortytwo')());
  console.log('dlclose: ' + TinycProduct.dlclose(h));
`);
const runLibPage = (file) =>
  '<!doctype html>\n<meta charset="utf-8">\n' +
  `<script src="./${file}"></script>\n` +
  '<script>\n' +
  'TinycProduct.run().then(\n' +
  "  (code) => console.log('exit: ' + code),\n" +
  "  (err) => console.error('run failed: ' + err.message));\n" +
  '</script>\n';
fs.writeFileSync(path.join(outDir, 'run-dual-lib', 'index.html'),
  runLibPage('libdual.tinyc.js'));
fs.writeFileSync(path.join(outDir, 'run-pure-lib', 'index.html'),
  runLibPage('libanswer.tinyc.js'));

const THREAD_LINES = [
  'thread 0 done', 'thread 1 done', 'thread 2 done', 'thread 3 done',
  'counter: 400',
];
const SYNC_LINES = [
  'mutex: ok', 'cond: ok', 'once: ok', 'spin: ok', 'tls: ok',
  'semaphore: ok', 'rwlock: ok', 'barrier: ok', 'sched: ok',
  'sync: all ok',
];
const CASES = [
  { name: 'hello', expect: ['hello from wasm32', 'exit: 0'] },
  {
    name: 'threads',
    expect: THREAD_LINES,
    expectByMode: {
      http: ['tier: real', 'exit: 0'],
      file: ['tier: simulated', 'exit: 0'],
    },
    onlyFiles: ['index.html', 'threads.js'],
  },
  {
    name: 'witness',
    expect: ['witness: released'],
    expectByMode: {
      http: ['tier: real', 'exit: 0'],
      // The file:// leg is the negative control below, not a run.
      file: null,
    },
    onlyFiles: ['index.html', 'witness.js'],
  },
  {
    name: 'sync',
    expect: SYNC_LINES,
    expectByMode: {
      http: ['tier: real', 'exit: 0'],
      file: ['tier: simulated', 'exit: 0'],
    },
    onlyFiles: ['index.html', 'sync.js'],
  },
  {
    name: 'div', expect: ['div: 12727504021', 'exit: 0'],
    onlyFiles: ['div.js', 'index.html'],
  },
  {
    name: 'pcre', expect: ['pcre2 match: ell', 'exit: 0'],
    onlyFiles: ['index.html', 'pcre.js'],
  },
  {
    name: 'crypto',
    expect: ['aes: ok', 'sha256: ok', 'hmac: ok', 'crypto: all ok', 'exit: 0'],
    onlyFiles: ['crypto.js', 'index.html'],
  },
  {
    name: 'curlhttp',
    expect: [`curl body: ${PAYLOAD}`, 'exit: 0'],
    onlyFiles: ['curlhttp.js', 'index.html'],
  },
  {
    name: 'curlhttps', httpOnly: true,
    expect: ['curl failed:', 'exit: 1'],
    forbid: ['curl body:'],
    onlyFiles: ['curlhttps.js', 'index.html'],
  },
  {
    name: 'dlopen',
    expect: ['dlopen answer: 42', 'dlopen missing: error reported', 'exit: 0'],
    onlyFiles: ['dlopen.js', 'index.html', 'libanswer.tinyc.js'],
  },
  // The dynamic-loading composition case: this main imports
  // no file name at all — printf and dlopen only — but it can
  // dlopen, so its bundle carries the file machinery, and the
  // dlopened library's stdio file work (write, read back)
  // succeeds through it.
  {
    name: 'dlfile',
    expect: ['dlfile probe: 9', 'exit: 0'],
    onlyFiles: ['dlfile.js', 'index.html', 'libfileprobe.tinyc.js'],
  },
  {
    name: 'chain', expect: ['chain: 42', 'exit: 0'],
    onlyFiles: ['chain.js', 'index.html', 'liba.tinyc.js', 'libb.tinyc.js'],
  },
  {
    name: 'dlchain',
    expect: [
      'dlchain sha256: ' +
        'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad',
      'exit: 0',
    ],
    onlyFiles: ['dlchain.js', 'index.html', 'libsidecrypto.tinyc.js'],
  },
  {
    name: 'dlchain-missing',
    expect: ['dlopen failed:', 'exit: 1'],
    onlyFiles: ['dlchain.js', 'index.html'],
  },
  // The identity cases as programs: the pure exe and the
  // dual-identity exe both run their main; the dual-identity
  // exe without a main is refused naming the missing entry.
  {
    name: 'puremain',
    expect: ['dualmain main ran', 'exit: 7'],
    onlyFiles: ['index.html', 'puremain.js'],
  },
  {
    name: 'dualmain',
    expect: ['dualmain main ran', 'exit: 7'],
    onlyFiles: ['dualmain.js', 'index.html'],
  },
  {
    name: 'dualfunc',
    expect: ['run failed: ', 'exports no main entry point'],
    onlyFiles: ['dualfunc.js', 'index.html'],
  },
  // The host dl cases: their pages name the file they open —
  // naming it is the dl surface itself (namesSides exempts
  // them from the no-side-names check below).
  {
    name: 'dl-pure', namesSides: true,
    expect: [
      'dlopen missing: null', 'dlerror names it: true',
      'dlopen: ok', 'dlerror after open: null', 'answer: 42',
      'missing sym: null', 'dlerror names the symbol: true',
      'dlclose: 0', 'dlsym after close: null',
      'dlerror after close: true', 'call after close refused: true',
      'exit: 0',
    ],
    onlyFiles: ['dlopen.js', 'index.html', 'libanswer.tinyc.js'],
  },
  {
    name: 'dl-dualmain', namesSides: true,
    expect: [
      'dlopen: ok', 'dual_value: 42', 'dual_main_ran: 0',
      'counter is an address: true', 'dlclose: 0', 'exit: 0',
    ],
    onlyFiles: ['dlopen.js', 'dualmain.js', 'index.html'],
  },
  {
    name: 'dl-puremain', namesSides: true,
    expect: [
      'dlopen: null', 'dlerror names the identity: true', 'exit: 0',
    ],
    onlyFiles: ['dlopen.js', 'index.html', 'puremain.js'],
  },
  {
    name: 'dl-dual-lib', namesSides: true,
    expect: [
      'dlopen: ok', 'dual_value: 42', 'dual_main_ran: 0',
      'dlclose: 0', 'exit: 0',
    ],
    onlyFiles: ['dlopen.js', 'index.html', 'libdual.tinyc.js'],
  },
  {
    name: 'dl-dualfunc', namesSides: true,
    expect: ['dlopen: ok', 'fortytwo: 42', 'dlclose: 0', 'exit: 0'],
    onlyFiles: ['dlopen.js', 'dualfunc.js', 'index.html'],
  },
  {
    name: 'run-dual-lib', namesSides: true,
    expect: ['dualmain main ran', 'exit: 7'],
    onlyFiles: ['index.html', 'libdual.tinyc.js'],
  },
  {
    name: 'run-pure-lib', namesSides: true,
    expect: ['run failed: ', 'pure library'],
    onlyFiles: ['index.html', 'libanswer.tinyc.js'],
  },
  {
    name: 'chaincrypto',
    expect: [
      'chaincrypto sha256: ' +
        'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad',
      'exit: 0',
    ],
    onlyFiles: ['chaincrypto.js', 'index.html', 'libsidecrypto.tinyc.js'],
  },
  // The read-through case: the guest opens a file its file
  // space does not hold, twice. Over http the first open
  // fetches it from the product's directory and the second
  // reads the written-back copy (the runner asserts the
  // server saw exactly one request, below); on a file://
  // page the retrieval is the script-form payload beside
  // the product, loaded exactly once for the same reason.
  {
    name: 'fileread',
    expect: [
      `rt read 0: ${RT_CONTENT}`,
      `rt read 1: ${RT_CONTENT}`,
    ],
    expectByMode: {
      http: ['script loads: 0', 'exit: 0'],
      file: ['script loads: 1', 'exit: 0'],
    },
    onlyFiles: ['fileread.js', 'index.html', 'rt-data.js'],
  },
  // The file-open case: the guest imports nothing but the
  // file-open surface — no dlopen, no dylink link — and the
  // export classified the product into the process form on
  // that import alone (the builder asserts the form). Its
  // reads resolve exactly as the read-through case's do.
  {
    name: 'fileopen',
    expect: [
      `fo read 0: ${FO_CONTENT}`,
      `fo read 1: ${FO_CONTENT}`,
    ],
    expectByMode: {
      http: ['script loads: 0', 'exit: 0'],
      file: ['script loads: 1', 'exit: 0'],
    },
    onlyFiles: ['fileopen.js', 'index.html', 'fo-data.js'],
  },
  // The sysroot view in a fresh profile (round 135): the
  // product's file space holds nothing under /sysroot (its
  // units live in the loader's registry, never in its
  // filesystem), and the registry's /sysroot keys are
  // exactly the product's own units — no compiler
  // environment is present in either namespace.
  {
    name: 'sysrootview',
    expect: [
      'a_value: 42',
      'DIR /sysroot : FAIL errno=2',
      'DIR /sysroot/lib : FAIL errno=2',
      'DIR /sysroot/include : FAIL errno=2',
      'OPEN /sysroot/include/stdio.h : FAIL',
      'OPEN /sysroot/lib/libcurl.a : FAIL',
      'OPEN /sysroot/lib/libtcc1.tinyc.js : FAIL',
      'probe done',
      'registry sysroot: [/sysroot/lib/liba.tinyc.js,' +
        '/sysroot/lib/libb.tinyc.js]',
      'exit: 0',
    ],
    onlyFiles: ['sysrootview.js', 'index.html',
      'liba.tinyc.js', 'libb.tinyc.js'],
  },
  {
    name: 'sysrootviewalone',
    expect: [
      'DIR /sysroot : FAIL errno=2',
      'DIR /sysroot/lib : FAIL errno=2',
      'OPEN /sysroot/include/stdio.h : FAIL',
      'OPEN /sysroot/lib/libtcc1.tinyc.js : FAIL',
      'probe done',
      'registry sysroot: []',
      'exit: 0',
    ],
    onlyFiles: ['sysrootviewalone.js', 'index.html'],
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

/* Open a page and only observe it for a fixed span: the
 * witness negative control, whose page cannot finish (its
 * main thread is parked in the guest's spin). */
async function observePage(browser, url, millis) {
  const page = await browser.newPage();
  const lines = [];
  page.on('console', (m) => lines.push(m.text()));
  page.on('pageerror', (e) => lines.push(`pageerror: ${e.message}`));
  // 'commit', not 'load': the guest's spin takes the main
  // thread before the load event can be dispatched.
  await page.goto(url, { waitUntil: 'commit' });
  await new Promise((r) => setTimeout(r, millis));
  const text = lines.join('\n');
  await page.close();
  return text;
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
  // The witness negative control: as a file:// page the
  // product runs the simulated tier, main spins on a flag only
  // the worker thread can set, and the cooperative scheduler
  // never regains control — the run must not complete.
  {
    const url = pathToFileURL(
      path.join(outDir, 'witness', 'index.html')).href;
    const output = await observePage(browser, url, 10000);
    console.log(`[witness via file, observed 10s]\n${output}`);
    check('witness via file does not complete on the simulated tier',
      output.includes('tier:') === false &&
        !output.includes('witness: released') &&
        !output.includes('exit: '),
      `output:\n${output}`);
  }
  for (const c of CASES) {
    const modes = c.httpOnly ? ['http'] : ['http', 'file'];
    for (const mode of modes) {
      if (c.expectByMode && c.expectByMode[mode] === null) continue;
      const url = mode === 'http'
        ? `${base}/${c.name}/index.html`
        : pathToFileURL(path.join(outDir, c.name, 'index.html')).href;
      const output = await runPage(browser, url);
      if (c.name === 'threads' || c.name === 'sync' || c.name === 'witness') {
        console.log(`[${c.name} via ${mode}]\n${output}`);
      }
      const wanted = [
        ...(c.expectError ?? c.expect),
        ...(c.expectByMode ? c.expectByMode[mode] : []),
      ];
      const missing = wanted.filter((s) => !output.includes(s));
      const forbidden = (c.forbid ?? []).filter((s) => output.includes(s));
      check(`${c.name} via ${mode}`,
        missing.length === 0 && forbidden.length === 0,
        `missing ${JSON.stringify(missing)} ` +
        `forbidden ${JSON.stringify(forbidden)} in output:\n${output}`);
    }
    // The example page must not name any side module file: the
    // loader resolves the declared chain, the page never does.
    const html = fs.readFileSync(path.join(outDir, c.name, 'index.html'),
      'utf8');
    check(`${c.name} example names no side module`,
      c.namesSides === true ||
        !/lib(a|b|pcre2|tcc1|answer|sidecrypto)[\w.-]*\.tinyc\.js/
          .test(html),
      'example html references a side module file');
    // Cases with onlyFiles assert the deployment directory's
    // exact contents: the product file alone beside the page —
    // every unit the product needs is inside it.
    if (c.onlyFiles) {
      const files = fs.readdirSync(path.join(outDir, c.name)).sort();
      check(`${c.name} directory holds only the expected files`,
        JSON.stringify(files) === JSON.stringify([...c.onlyFiles].sort()),
        `directory holds ${JSON.stringify(files)}`);
    }
  }
  // The read-through case's http leg: the guest opened the
  // file twice and the write-back cache served the second
  // open — the server saw exactly one request.
  check('fileread http leg retrieved the file exactly once',
    rtHits === 1, `server hits for /fileread/rt-data.js: ${rtHits}`);
  // The composition checks, on the built files themselves:
  // one runtime form for every product, assembled by the
  // product's own surface. The hello bundle (no file surface,
  // no pthread surface) carries neither the file machinery
  // (the shared resolution's registry name, the fd layer's
  // entry names) nor the thread worker's script (its boot
  // message name); the dlfile bundle (dlopen capability)
  // carries the file machinery; the threads bundle carries
  // the thread worker's script.
  const bundleText = (name) =>
    fs.readFileSync(path.join(outDir, name, `${name}.js`), 'utf8');
  const helloJs = bundleText('hello');
  check('hello bundle carries no file machinery',
    !helloJs.includes('__TINYC_FILE_REGISTRY__') &&
    !helloJs.includes('fd_readdir') &&
    !helloJs.includes('path_create_directory'),
    'a file-machinery marker is present in hello.js');
  check('hello bundle carries no thread worker script',
    !helloJs.includes('TinycProduct.registerThreadWorker("'),
    'the thread worker script is embedded in hello.js');
  check('dlfile bundle carries the file machinery',
    bundleText('dlfile').includes('__TINYC_FILE_REGISTRY__'),
    'the file machinery marker is absent from dlfile.js');
  check('threads bundle carries the thread worker script',
    bundleText('threads').includes('TinycProduct.registerThreadWorker("'),
    'the thread worker script is absent from threads.js');
  // The file-open case's http leg, under the same rule.
  check('fileopen http leg retrieved the file exactly once',
    foHits === 1, `server hits for /fileopen/fo-data.js: ${foHits}`);
} finally {
  if (browser) await browser.close();
  server.close();
  tlsServer.close();
}
console.log(failures === 0
  ? 'PRODUCT TESTS: PASS'
  : `PRODUCT TESTS: ${failures} FAILURES`);
process.exit(failures === 0 ? 0 : 1);
