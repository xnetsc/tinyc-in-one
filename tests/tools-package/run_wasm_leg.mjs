// run_wasm_leg.mjs - leg (b) of the tools-package consumer
// verification: the deploy consumer, compiled for
// wasm32-wasi against the package's wasm32 archive by the
// shipped web package's compiler (window.TinycWeb from the
// demo deployment of tinyc-web), run as a product in the
// same instance. The guest prints the SHA-384 of the image
// it built, computed in the guest over its own buffer; the
// driver compares it against the native leg's image (the
// image bytes themselves cannot be read back: the web
// package's file store refuses to persist a single value
// of 203 MB, its cap being ~133 MB).
//
// The web package is the product form that compiles and
// runs wasm32 guests; this leg drives it through a real
// browser, against a deployed copy of the package (the
// demo directory), because that is where its asset
// envelopes resolve.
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

const MIME = { '.js': 'text/javascript', '.html': 'text/html',
               '.json': 'application/json', '.wasm': 'application/wasm' };
const server = http.createServer((req, res) => {
  const p = path.join(demo, decodeURIComponent(req.url.split('?')[0]));
  if (!p.startsWith(demo) || !fs.existsSync(p) ||
      fs.statSync(p).isDirectory()) {
    res.writeHead(404); res.end(); return;
  }
  res.writeHead(200, { 'content-type': MIME[path.extname(p)] || 'application/octet-stream' });
  fs.createReadStream(p).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const port = server.address().port;

const b64 = (f) => fs.readFileSync(f).toString('base64');
const inputs = {
  src: fs.readFileSync(new URL('./deploy_image_mem.c', import.meta.url), 'utf8'),
  hdr: b64(path.join(pkgDir, 'include', 'tinycdeploy.h')),
  shaHdr: b64(path.join(pkgDir, 'include', 'tinycsha384.h')),
  shaSrc: b64(path.join(pkgDir, 'src', 'tinycsha384.c')),
  arc: b64(path.join(pkgDir, 'lib', 'wasm32-wasi', 'libtinycdeploy.a')),
  stub: b64(path.join(pkgDir, 'assets', 'BOOTX64.EFI')),
  payload: b64(path.join(unitDir, 'payload.bin')),
  svc: b64(path.join(unitDir, 'service-x86_64-peer-none.img')),
};

const browser = await chromium.launch({ executablePath: chromePath });
try {
  const page = await browser.newPage();
  await page.route('**/leg.html', (route) => route.fulfill({
    contentType: 'text/html',
    body: '<script src="./tinyc-web.js"></script>',
  }));
  await page.goto(`http://127.0.0.1:${port}/leg.html`);
  await page.waitForFunction(
    () => window.TinycWeb && window.TinycWeb.loadTinyc,
    null, { timeout: 60000 });
  const result = await page.evaluate(async (inp) => {
    const dec = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0));
    let diag = '';
    const io = { out: (s) => { diag += s; }, err: (s) => { diag += s; } };
    const t = await window.TinycWeb.loadTinyc({
      target: 'wasm32-wasi',
      sysroot: { includeBinaries: true },
      io,
    });
    t.addFileSync('/deploy_image.c', inp.src);
    t.addFileSync('/inc/tinycdeploy.h', dec(inp.hdr));
    t.addFileSync('/inc/tinycsha384.h', dec(inp.shaHdr));
    t.addFileSync('/tinycsha384.c', dec(inp.shaSrc));
    t.addFileSync('/libtinycdeploy.a', dec(inp.arc));
    t.addFileSync('/stub.efi', dec(inp.stub));
    t.addFileSync('/payload.bin', dec(inp.payload));
    t.addFileSync('/svc.img', dec(inp.svc));
    const rc = t.callMain(['/deploy_image.c', '/tinycsha384.c',
                           '/libtinycdeploy.a',
                           '-I/inc', '-o', '/deploy_image.wasm']);
    if (rc !== 0) return { stage: 'compile', rc, diag };
    let out = '';
    const runIo = { out: (s) => { out += s; }, err: (s) => { out += s; } };
    const exit = await t.runWasmFile('/deploy_image.wasm', {
      args: ['/deploy_image.wasm', '/stub.efi', '/payload.bin',
             '/svc.img', '/image.raw', 'x86_64'],
      io: runIo,
    });
    if (exit !== 0) return { stage: 'run', rc: exit, diag: out };
    return { stage: 'done', rc: 0, diag: out };
  }, inputs);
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
