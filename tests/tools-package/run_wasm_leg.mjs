// run_wasm_leg.mjs - leg (b) of the tools-package consumer
// verification: the deploy consumer, compiled for
// wasm32-wasi against the package's wasm32 archive by the
// shipped web package's compiler (window.TinycWeb from the
// demo deployment of tinyc-web), run as a product in the
// same instance. The guest builds the full deployment
// image in its own memory, writes it into the instance's
// file space and prints the SHA-384 of the image, computed
// in the guest over the exact bytes it built; the driver
// compares that hash against the native leg's image, which
// leg (a) has already verified in full.
//
// The web package is the product form that compiles and
// runs wasm32 guests; this leg drives it through a real
// browser, against a deployed copy of the package (the
// demo directory), because that is where its asset
// envelopes resolve.
//
// How the files move, and why (all figures measured
// locally against this leg at the full 254,803,968-byte
// image size):
//   - No file bytes cross page.evaluate. A single evaluate
//     string argument of about 100 MB already closes the
//     page ("Target page, context or browser has been
//     closed"), and the service image's base64 form alone
//     is 241,145,176 characters; the previous driver, which
//     passed every input as base64 through one evaluate,
//     died at that call in CI and locally, before the guest
//     ran at all (its Node process peaked at 1,026,715,648
//     bytes).
//   - The compile inputs are staged with the package's
//     addFileFromUrl from this driver's own server, so the
//     evaluate carries only the consumer's source text.
//   - The guest's run inputs (the boot stub, the payload,
//     the service image) are not staged at all. The
//     package's synchronous file reads are served from a
//     16 MB content cache, so a staged 180,858,880-byte
//     service image evicts every small input from that
//     cache and the guest's opens of them then miss. The
//     guest instead acquires the three files through the
//     package's file resolution: the file space's root is
//     the page's directory, and this server serves the
//     inputs at their file-space paths, so each file is
//     fetched on the guest's first open of it and written
//     back into the store, the same channel a deployed
//     page's own files arrive through.
//   - The instance runs on the package's in-memory file
//     store (the loadTinyc fsStore option). This leg
//     exercises no persistence across page loads, and the
//     memory store holds each record by reference, where
//     the default IndexedDB store structured-clones every
//     staged file: with everything else equal, the
//     renderer's peak RSS measured 2,230,898,688 bytes
//     against 2,699,796,480 with the default store.
//   The guest run itself is real work at full size (about
//   30 to 40 seconds locally); the result wait below
//   bounds it at 900 seconds, and a dead page still fails
//   at once with the closed-page error rather than by
//   timeout.
//
// env:
//   TINYC_WEB_DEMO   directory holding the deployed
//                    tinyc-web bundle (tinyc-web.js and the
//                    per-target envelopes)
//   CHROME_PATH      chromium executable
//   PLAYWRIGHT_REQ   a package.json path whose directory
//                    can require('playwright')
//
// usage: node run_wasm_leg.mjs <pkg-dir> <unit-dir> <out-image>
//   <pkg-dir>   the extracted tools package
//   <unit-dir>  payload.bin + service-x86_64-peer-none.img
import { createRequire } from 'node:module';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';

const [pkgDir, unitDir, outImage] = process.argv.slice(2);
const demo = process.env.TINYC_WEB_DEMO;
const chromePath = process.env.CHROME_PATH;
const require = createRequire(process.env.PLAYWRIGHT_REQ);
const { chromium } = require('playwright');

const PAGE = '<script src="./tinyc-web.js"></script>';
// Files this server hands out besides the deployed demo
// directory: the compile inputs under /inputs/ (staged by
// the page through addFileFromUrl) and the guest's run
// inputs at their file-space paths (fetched by the
// package's file resolution on the guest's first open).
const INPUT_FILES = {
  '/inputs/tinycdeploy.h':
    path.join(pkgDir, 'include', 'tinycdeploy.h'),
  '/inputs/tinycsha384.h':
    path.join(pkgDir, 'include', 'tinycsha384.h'),
  '/inputs/tinycsha384.c':
    path.join(pkgDir, 'src', 'tinycsha384.c'),
  '/inputs/libtinycdeploy.a':
    path.join(pkgDir, 'lib', 'wasm32-wasi', 'libtinycdeploy.a'),
  '/stub.efi': path.join(pkgDir, 'assets', 'BOOTX64.EFI'),
  '/payload.bin': path.join(unitDir, 'payload.bin'),
  '/svc.img': path.join(unitDir, 'service-x86_64-peer-none.img'),
};
const MIME = { '.js': 'text/javascript', '.html': 'text/html',
               '.json': 'application/json', '.wasm': 'application/wasm' };
function serveFile(res, file) {
  res.writeHead(200, {
    'content-type': MIME[path.extname(file)] || 'application/octet-stream',
  });
  fs.createReadStream(file).pipe(res);
}
const server = http.createServer((req, res) => {
  const urlPath = decodeURIComponent(req.url.split('?')[0]);
  if (urlPath === '/leg.html') {
    res.writeHead(200, { 'content-type': 'text/html' });
    res.end(PAGE);
    return;
  }
  const input = INPUT_FILES[urlPath];
  if (input && fs.existsSync(input)) {
    serveFile(res, input);
    return;
  }
  const p = path.join(demo, urlPath);
  if (!p.startsWith(demo) || !fs.existsSync(p) ||
      fs.statSync(p).isDirectory()) {
    res.writeHead(404); res.end(); return;
  }
  serveFile(res, p);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const port = server.address().port;
const base = `http://127.0.0.1:${port}`;

const inputs = {
  src: fs.readFileSync(new URL('./deploy_image_mem.c', import.meta.url), 'utf8'),
  base,
};

const browser = await chromium.launch({ executablePath: chromePath });
try {
  const page = await browser.newPage();
  await page.goto(`${base}/leg.html`);
  await page.waitForFunction(
    () => window.TinycWeb && window.TinycWeb.loadTinyc,
    null, { timeout: 60000 });
  await page.evaluate(async (inp) => {
    window.__tinycResult = undefined;
    try {
      let diag = '';
      const io = { out: (s) => { diag += s; }, err: (s) => { diag += s; } };
      const t = await window.TinycWeb.loadTinyc({
        target: 'wasm32-wasi',
        sysroot: { includeBinaries: true },
        io,
        fsStore: new window.TinycWeb.MemoryFsStore(),
      });
      t.addFileSync('/deploy_image.c', inp.src);
      await t.addFileFromUrl('/inc/tinycdeploy.h',
                             `${inp.base}/inputs/tinycdeploy.h`);
      await t.addFileFromUrl('/inc/tinycsha384.h',
                             `${inp.base}/inputs/tinycsha384.h`);
      await t.addFileFromUrl('/tinycsha384.c',
                             `${inp.base}/inputs/tinycsha384.c`);
      await t.addFileFromUrl('/libtinycdeploy.a',
                             `${inp.base}/inputs/libtinycdeploy.a`);
      const rc = t.callMain(['/deploy_image.c', '/tinycsha384.c',
                             '/libtinycdeploy.a',
                             '-I/inc', '-o', '/deploy_image.wasm']);
      if (rc !== 0) {
        window.__tinycResult = { stage: 'compile', rc, diag };
        return;
      }
      let out = '';
      const runIo = { out: (s) => { out += s; }, err: (s) => { out += s; } };
      const exit = await t.runWasmFile('/deploy_image.wasm', {
        args: ['/deploy_image.wasm', '/stub.efi', '/payload.bin',
               '/svc.img', '/image.raw', 'x86_64'],
        io: runIo,
      });
      if (exit !== 0) {
        window.__tinycResult = { stage: 'run', rc: exit, diag: out };
        return;
      }
      window.__tinycResult = { stage: 'done', rc: 0, diag: out };
    } catch (e) {
      window.__tinycResult = {
        stage: 'error', rc: -1, diag: String((e && e.stack) || e),
      };
    }
  }, inputs);
  await page.waitForFunction(() => window.__tinycResult !== undefined,
                             null, { timeout: 900000 });
  const result = await page.evaluate(() => window.__tinycResult);
  if (result.stage !== 'done') {
    console.error(`wasm leg: ${result.stage} failed rc=${result.rc}: ${result.diag}`);
    process.exit(1);
  }
  // The guest's own report carries the image's SHA-384,
  // computed in the guest over the exact bytes it built;
  // the driver compares it against the native leg's image.
  const m = /image sha384:([0-9a-f]{96})/.exec(result.diag);
  if (!m) {
    console.error('wasm leg: guest printed no image hash: ' + result.diag);
    process.exit(1);
  }
  fs.writeFileSync(outImage + '.sha384', m[1] + '\n');
  console.log('wasm leg: guest built the image: ' + result.diag.trim());
} finally {
  await browser.close();
  server.close();
}
