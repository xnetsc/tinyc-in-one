#!/usr/bin/env node
/* Node runner for the wasm-libs suite: compiles the guests
 * with the wasm32 cross compiler, starts the local echo
 * server (HTTP + WebSocket), builds the hybrid units, and
 * runs the suite in the simulated tier. The real tier needs
 * a browser Worker and is covered by the page runner.
 *
 * The suite runs one case per child process (run-case.mjs),
 * sequentially: every case compiles the multi-MB side
 * modules (libcurl, PCRE2, mbedTLS) into its isolate, and
 * running all thirteen in one isolate lets the compiled
 * code accumulate until the isolate dies at exit with a
 * Zone OOM. A child that dies — OOM or otherwise — costs
 * only its own case: the parent records the failure and
 * runs the rest, so already-passed results survive.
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

function compile(src, out, extra = []) {
  execFileSync(tcc, [
    '-nostdlib', ...INCLUDES,
    `-DTEST_HTTP_BASE="${echo.httpBase}"`,
    `-DTEST_WS_BASE="${echo.wsBase}"`,
    ...extra,
    '-o', path.join(buildDir, out), path.join(guestsDir, src),
  ], { stdio: 'inherit' });
}

const sysrootLib = path.join(pkg, 'sysroot-lib', 'wasm32-wasi');

// The hybrid units (and their import libraries) come first:
// the need-guests link against them with -l.
buildHybridUnits({ tcc, includes: INCLUDES, guestsDir, buildDir });

compile('crypto_need.c', 'crypto_need', ['-L', sysrootLib, '-lmbedcrypto']);
compile('crypto_dlopen.c', 'crypto_dlopen');
compile('regex_need.c', 'regex_need', ['-L', sysrootLib, '-lpcre2']);
compile('regex_dlopen.c', 'regex_dlopen');
compile('curl_need.c', 'curl_need', ['-L', sysrootLib, '-lcurl']);
compile('curl_dlopen.c', 'curl_dlopen');
compile('curl_ws.c', 'curl_ws', ['-L', sysrootLib, '-lcurl']);
compile('curl_nodecl.c', 'curl_nodecl');
compile('hybrid_need.c', 'hybrid_need', ['-L', buildDir, '-lhybrid']);
compile('hybrid_dlopen.c', 'hybrid_dlopen');
compile('hybrid_bad_need.c', 'hybrid_bad_need', ['-L', buildDir, '-lhybridbad']);
compile('remote_dlopen.c', 'remote_dlopen');

// One case, one child: the child prints its JSON result
// as its only stdout line and exits 0/1. A child that
// dies without reporting (OOM, crash, timeout) fails
// only its own case.
function runCaseInChild(name) {
  return new Promise((resolve) => {
    // --liftoff-only: the PCRE2 side module carries one
    // 548 KB function (the matcher interpreter). V8's
    // TurboFan tier-up of that function allocates Zone
    // memory without bound — a single regex case peaks
    // near 3.1 GB and dies with a Zone OOM — while the
    // Liftoff baseline peaks at ~111 MB and passes. The
    // suite asserts behavior, not optimized speed, and
    // Liftoff executes the same wasm semantics, so the
    // children run without the optimizing compiler.
    const child = spawn(process.execPath, [
      '--experimental-wasm-jspi',
      '--liftoff-only',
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
  echo.close();
  if (!process.argv.includes('--keep')) {
    fs.rmSync(buildDir, { recursive: true, force: true });
  }
}
process.exit(ok ? 0 : 1);
