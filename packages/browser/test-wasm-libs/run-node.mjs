#!/usr/bin/env node
/* Node runner for the wasm-libs suite: compiles the guests
 * with the wasm32 cross compiler, starts the local echo
 * server (HTTP + WebSocket), builds the hybrid units, and
 * runs the suite in the simulated tier. The real tier needs
 * a browser Worker and is covered by the page runner.
 *
 * The suite runs one case per child process (run-case.mjs),
 * sequentially: every case compiles its multi-MB guest
 * (the default libraries linked in from their archives)
 * into its own isolate, and a child that dies — OOM or
 * otherwise — costs only its own case: the parent records
 * the failure and runs the rest, so already-passed results
 * survive.
 *
 * Usage: node run-node.mjs [--keep]   (build into ./build-node/)
 */
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync, spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { caseNames, summarize } from './suite.mjs';
import { buildHybridUnits } from './build-hybrid.mjs';
import { startEchoServer } from './echo-server.mjs';
import { startTlsRig } from './tls-test-setup.mjs';

// A child that never reports back is killed, not waited
// on forever: a hung case fails the suite, it does not
// hang CI.
const CASE_TIMEOUT_MS = 600_000;

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../../..');
const pkg = path.resolve(here, '..');
const tcc = process.env.TINYC_WASM32_TCC ??
  path.join(repo, 'wasm-backend/build-src/wasm32-tcc');
if (!fs.existsSync(tcc)) {
  console.error(`wasm32-tcc not found at ${tcc}; run wasm-backend/build.sh first`);
  process.exit(2);
}
const buildDir = path.join(here, 'build-node');
fs.rmSync(buildDir, { recursive: true, force: true });
fs.mkdirSync(buildDir, { recursive: true });

const guestsDir = path.join(here, 'guests');
const INCLUDES = [
  '-I', path.join(repo, 'wasm-backend/include'),
  '-I', path.join(repo, 'vendor-tinycc/include'),
  '-I', path.join(repo, 'vendor-tinycc/win32/include'),
  '-I', guestsDir,
];

const echo = await startEchoServer({
  serveRoot: [buildDir, path.join(pkg, 'sysroot-lib', 'wasm32-wasi')],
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

// One case, one child: the child prints its JSON result
// as its only stdout line and exits 0/1. A child that
// dies without reporting (OOM, crash, timeout) fails
// only its own case.
function runCaseInChild(name) {
  return new Promise((resolve) => {
    const child = spawn(process.execPath, [
      '--experimental-wasm-jspi',
      path.join(here, 'run-case.mjs'),
      '--case', name,
      '--build-dir', buildDir,
      '--sysroot-lib', sysrootLib,
      '--http-base', echo.httpBase,
    ], { stdio: ['ignore', 'pipe', 'inherit'] });
    let stdout = '';
    let timedOut = false;
    const timer = setTimeout(() => {
      timedOut = true;
      child.kill('SIGKILL');
    }, CASE_TIMEOUT_MS);
    timer.unref();
    child.stdout.on('data', (c) => { stdout += c; });
    child.on('close', (code, signal) => {
      clearTimeout(timer);
      if (timedOut) {
        resolve({ name, ok: false, detail: `child timed out after ${CASE_TIMEOUT_MS / 1000}s` });
        return;
      }
      const line = stdout.trim().split('\n').at(-1) ?? '';
      let reported = null;
      try {
        const result = JSON.parse(line);
        if (result && result.name === name && typeof result.ok === 'boolean') {
          reported = result;
        }
      } catch { /* no usable result line */ }
      if (code === 0 && signal === null) {
        if (reported) {
          resolve({ name, ok: reported.ok, detail: reported.detail ?? '' });
        } else {
          resolve({ name, ok: false, detail: 'child exited 0 but reported no result' });
        }
        return;
      }
      // A child that died — OOM included — fails its case even
      // if it printed a passing result first: the result line
      // is only a verdict when the child also exited cleanly.
      resolve({
        name, ok: false,
        detail: `child died (exit code ${code}, signal ${signal ?? 'none'})` +
          (reported
            ? `; child reported: ${reported.ok ? 'passed' : 'failed'}` +
              (reported.detail ? ` — ${reported.detail}` : '')
            : ''),
      });
    });
  });
}

let ok = false;
try {
  const results = [];
  for (const name of caseNames) {
    results.push(await runCaseInChild(name));
  }
  ok = summarize(results);
} finally {
  tls.close();
  echo.close();
  if (!process.argv.includes('--keep')) {
    fs.rmSync(buildDir, { recursive: true, force: true });
  }
}
process.exit(ok ? 0 : 1);
