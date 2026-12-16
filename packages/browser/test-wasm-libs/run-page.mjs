#!/usr/bin/env node
/* Page runner for the wasm-libs suite: compiles the guests
 * and builds the hybrid units as the Node runner does, then
 * serves the package over http with COOP/COEP alongside the
 * echo service (same origin, so guest fetches and WebSocket
 * connects stay same-origin) and runs the suite in Chromium
 * — the real tier when the page is cross-origin isolated.
 *
 * Usage: node run-page.mjs [--keep]   (build into ./build-page/)
 */
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { runSuite, summarize } from './suite.mjs';
import { buildHybridUnits } from './build-hybrid.mjs';
import { startEchoServer } from './echo-server.mjs';
import { startTlsRig } from './tls-test-setup.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../../..');
const pkg = path.resolve(here, '..');
const tcc = process.env.TINYC_WASM32_TCC ??
  path.join(repo, 'wasm-backend/build-src/wasm32-tcc');
if (!fs.existsSync(tcc)) {
  console.error(`wasm32-tcc not found at ${tcc}; run wasm-backend/build.sh first`);
  process.exit(2);
}
const buildDir = path.join(here, 'build-page');
fs.rmSync(buildDir, { recursive: true, force: true });
fs.mkdirSync(buildDir, { recursive: true });

const guestsDir = path.join(here, 'guests');
const INCLUDES = [
  '-I', path.join(repo, 'wasm-backend/include'),
  '-I', path.join(repo, 'vendor-tinycc/include'),
  '-I', path.join(repo, 'vendor-tinycc/win32/include'),
  '-I', guestsDir,
];

// The port is needed for the guests' base URLs before the
// server can start; bind port 0 through a probe server is
// racy, so start the echo server on an ephemeral port first
// and compile against it (the page server is the same one).
const echo = await startEchoServer({
  serveRoot: [buildDir, path.join(pkg, 'sysroot-lib', 'wasm32-wasi'), pkg, path.join(pkg, 'sysroot-manifests'), path.join(pkg, 'sysroot'), here, path.join(here, 'fixtures', 'clang')],
  headers: {
    'Cross-Origin-Opener-Policy': 'same-origin',
    'Cross-Origin-Embedder-Policy': 'require-corp',
  },
});

const tls = await startTlsRig(path.join(buildDir, 'tls-rig'));

function compile(src, out, extra = []) {
  execFileSync(tcc, [
    '-nostdlib', ...INCLUDES,
    `-DTEST_HTTP_BASE="${echo.httpBase}"`,
    `-DTEST_WS_BASE="${echo.wsBase}"`,
    '-o', path.join(buildDir, out), path.join(guestsDir, src),
    ...extra,
  ], { stdio: 'inherit' });
}

const sysrootLib = path.join(pkg, 'sysroot-lib', 'wasm32-wasi');

// The hybrid units come first: the need-guests link against
// them.  The import libraries live in their own directory so
// -lhybrid there exercises the import-library path; a second
// directory holds only the unit itself, so -lhybrid there and
// the explicit-file compile exercise the unit-as-input path.
const implibDir = path.join(buildDir, 'implib');
const unitOnlyDir = path.join(buildDir, 'unitlib');
fs.mkdirSync(implibDir, { recursive: true });
fs.mkdirSync(unitOnlyDir, { recursive: true });
buildHybridUnits({ tcc, includes: INCLUDES, guestsDir, buildDir, implibDir });
fs.copyFileSync(path.join(buildDir, 'libhybrid.tinyc.js'),
  path.join(unitOnlyDir, 'libhybrid.tinyc.js'));

compile('crypto_need.c', 'crypto_need', ['-L', sysrootLib, '-lmbedcrypto']);
compile('regex_need.c', 'regex_need', ['-L', sysrootLib, '-lpcre2']);
compile('pqc_need.c', 'pqc_need', ['-L', sysrootLib, '-lpqc']);
compile('coro_ucontext.c', 'coro_ucontext', ['-L', sysrootLib, '-ltinycoro']);
compile('curl_need.c', 'curl_need', ['-L', sysrootLib, '-lcurl']);
compile('curl_ws.c', 'curl_ws', ['-L', sysrootLib, '-lcurl']);
compile('dual_need.c', 'dual_need', ['-L', sysrootLib, '-lcurl', '-lmbedcrypto']);
compile('trio_need.c', 'trio_need', ['-L', sysrootLib, '-lcurl', '-lmbedcrypto', '-lpcre2']);
compile('quad_need.c', 'quad_need', ['-L', sysrootLib, '-lcurl', '-lpqc', '-lmbedcrypto', '-lpcre2']);
compile('curl_nodecl.c', 'curl_nodecl');
compile('hybrid_need.c', 'hybrid_need', ['-L', implibDir, '-lhybrid']);
compile('hybrid_need.c', 'hybrid_unit_file',
  [path.join(buildDir, 'libhybrid.tinyc.js')]);
compile('hybrid_need.c', 'hybrid_unit_lib', ['-L', unitOnlyDir, '-lhybrid']);
compile('hybrid_dlopen.c', 'hybrid_dlopen');
compile('clang_dlopen.c', 'clang_dlopen');
compile('hybrid_bad_need.c', 'hybrid_bad_need', ['-L', implibDir, '-lhybridbad']);
compile('tls_client.c', 'tls_client', [
  '-L', sysrootLib, '-lmbedtls', '-lmbedx509', '-lmbedcrypto',
  `-DTLS_BRIDGE_PORT=${tls.bridgePort}`, '-I', tls.includeDir,
]);
compile('tls_server.c', 'tls_server', [
  '-L', sysrootLib, '-lmbedtls', '-lmbedx509', '-lmbedcrypto',
  '-I', tls.includeDir,
]);
compile('tls_surface.c', 'tls_surface', [
  '-L', sysrootLib, '-lmbedtls', '-lmbedx509', '-lmbedcrypto',
]);
compile('file_read.c', 'file_read');
compile('file_read_once.c', 'file_read_once');
// The read-through cases' served files: the guests resolve
// their misses against the process base directory — this
// server's root, which serves by basename under the build
// directory — and the server counts the hits per name.
fs.writeFileSync(path.join(buildDir, 'rt-data.txt'),
  'remote-data-content');
fs.writeFileSync(path.join(buildDir, 'rt-local.txt'),
  'served-remote-content');
fs.writeFileSync(path.join(buildDir, 'rt-shared.txt'),
  'shared-remote-content');

const requireFromPw = createRequire(path.join(
  process.env.TINYC_PLAYWRIGHT_DIR ??
  path.join(process.env.HOME, 'workspace/ci-repro-browser'), 'noop.js'));
const { chromium } = requireFromPw('playwright');
const browser = await chromium.launch({
  ...(process.env.CHROMIUM ? { executablePath: process.env.CHROMIUM } : {}),
  args: ['--no-sandbox'],
});

let ok = false;
try {
  const page = await browser.newPage();
  page.on('pageerror', (e) => console.log(`page [pageerror] ${e}`));
  await page.goto(`${echo.httpBase}/page.html`);
  await page.waitForFunction(() => window.__wasmLibsResult !== undefined,
    null, { timeout: 240000 });
  const { tier, results } = await page.evaluate(() => window.__wasmLibsResult);
  console.log(`page tier: ${tier}`);
  ok = summarize(results);
} finally {
  await browser.close();
  tls.close();
  echo.close();
  if (!process.argv.includes('--keep')) {
    fs.rmSync(buildDir, { recursive: true, force: true });
  }
}
process.exit(ok ? 0 : 1);
