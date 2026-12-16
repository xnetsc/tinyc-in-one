#!/usr/bin/env node
/* Node runner for the wasm-libs suite: compiles the guests
 * with the wasm32 cross compiler, starts the local echo
 * server (HTTP + WebSocket), builds the hybrid units, and
 * runs the suite in the simulated tier. The real tier needs
 * a browser Worker and is covered by the page runner.
 *
 * After the suite, one regression runs outside the case
 * table: the libcurl guest compiled by a package instance
 * into an exe product (a raw wasm module depending on no
 * dll) and executed through Tinyc.runWasmFile — the entry
 * point whose exe branch must route a guest importing the
 * async transport shims through the same JSPI execution
 * path as TinycState.run, not a synchronous path that
 * drops the shims' promises.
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
import { loadTinyc, TCC_OUTPUT } from '../index.mjs';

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

// The runWasmFile regression: compile guests/curl_need.c
// with a package instance (the browser-host compiler, the
// shipped sysroot) into an exe product — a dylink main
// module depending on no dll, statically linking libcurl, so
// the guest imports the async transport shims directly — and
// run the file through Tinyc.runWasmFile against the echo
// server. The run passes when it settles with exit code 0
// and the guest reports no failures; were the shims' promises
// dropped instead of driven, the fetches would never leave
// the host and the guest would fail with curl timeouts.
async function runWasmFileCurlRegression() {
  const name = 'runWasmFile: exe product with libcurl performs over HTTP';
  try {
    const envelope = fs.readFileSync(
      path.join(pkg, 'tcc-wasm32-wasi.tinyc.js'), 'utf8');
    const sysrootEnvelope = fs.readFileSync(
      path.join(pkg, 'sysroot', 'sysroot-wasm32-wasi.tinyc.js'), 'utf8');
    const manifest = JSON.parse(fs.readFileSync(
      path.join(pkg, 'sysroot-manifests', 'wasm32-wasi.json'), 'utf8'));
    let errText = '';
    const dec = new TextDecoder();
    const tinyc = await loadTinyc({
      target: 'wasm32-wasi',
      io: { err: (b) => { errText += typeof b === 'string' ? b : dec.decode(b, { stream: true }); } },
      loadModule: async () => envelope,
      sysroot: {
        manifest,
        includeBinaries: true,
        fetchImpl: async () => ({ ok: true, status: 200, text: async () => sysrootEnvelope }),
      },
    });
    const source = '#define TEST_HTTP_BASE ' +
      JSON.stringify(echo.httpBase) + '\n' +
      fs.readFileSync(path.join(guestsDir, 'curl_need.c'), 'utf8');
    await tinyc.addFile('/src/curl_need.c', source);
    await tinyc.addFile('/src/guest_check.h',
      fs.readFileSync(path.join(guestsDir, 'guest_check.h'), 'utf8'));
    const st = tinyc.createState();
    let rc;
    try {
      st.setOutputType(TCC_OUTPUT.EXE);
      st.addSysincludePath('/sysroot/include');
      st.addIncludePath('/src');
      rc = st.compileFile('/src/curl_need.c');
      if (rc !== 0) throw new Error(`compileFile -> ${rc}: ${errText.trim()}`);
      st.addLibraryPath('/sysroot/lib');
      st.addLibrary('curl');
      rc = st.outputFile('/curl-exe.tinyc.js');
      if (rc !== 0) throw new Error(`outputFile -> ${rc}: ${errText.trim()}`);
    } finally {
      st.delete();
    }
    // The compiled product stays inside the instance — the
    // public export surface hands a wasm32 product out only
    // in a composed finished form — so the morphology check
    // reads through the package's internal raw read, the
    // same one its own test tooling uses: the file must be a
    // dylink unit (the one product form the linker emits),
    // carrying the exe attribute and an empty needed list.
    const bytes = tinyc._exportFileRaw('/curl-exe.tinyc.js');
    const head = new TextDecoder().decode(bytes.slice(0, 400));
    if (!head.includes('"flavor":1') || !head.includes('"exe":1') ||
        !head.includes('"needed":[]')) {
      throw new Error(`compiled product is not a dylink main module: ${head}`);
    }
    let out = '';
    const run = tinyc.runWasmFile('/curl-exe.tinyc.js', {
      io: { out: (s) => { out += s; }, err: (s) => { out += s; } },
    });
    const timeout = new Promise((_, reject) => {
      setTimeout(() => reject(new Error('runWasmFile did not settle in 120s')), 120_000).unref();
    });
    const exit = await Promise.race([run, timeout]);
    if (exit !== 0 || !/^done: 0 failures$/m.test(out) || /^FAIL /m.test(out)) {
      throw new Error(`exit ${exit}, want 0; output: ${out.trim()}`);
    }
    console.log(`ok ${name}`);
    return true;
  } catch (e) {
    console.log(`FAIL ${name}: ${e && e.message ? e.message : e}`);
    return false;
  }
}

// The no-JSPI leg of the coroutine case: the compiled
// coro_ucontext guest, run by run-coro-nojspi.mjs in a child
// Node whose WebAssembly.promising and WebAssembly.Suspending
// are deleted before the package loads.  The leg passes when
// the child's first coroutine switch fails with the named
// JSPI error (the child prints "ok coro-nojspi").
function runCoroNoJspiLeg() {
  const name = 'coro-nojspi: first switch without JSPI fails by name';
  try {
    const out = execFileSync(process.execPath, [
      path.join(here, 'run-coro-nojspi.mjs'),
      path.join(buildDir, 'coro_ucontext'),
    ], { encoding: 'utf8', timeout: 120_000 });
    if (!/^ok coro-nojspi$/m.test(out)) {
      throw new Error(`unexpected child output: ${out.trim()}`);
    }
    console.log(`ok ${name}`);
    return true;
  } catch (e) {
    const out = e && e.stdout ? String(e.stdout).trim() : '';
    console.log(`FAIL ${name}: ${out || (e && e.message ? e.message : e)}`);
    return false;
  }
}

let ok = false;
try {
  const results = [];
  for (const name of caseNames) {
    results.push(await runCaseInChild(name));
  }
  const suiteOk = summarize(results);
  const regressionOk = await runWasmFileCurlRegression();
  const coroNoJspiOk = runCoroNoJspiLeg();
  ok = suiteOk && regressionOk && coroNoJspiOk;
} finally {
  tls.close();
  echo.close();
  if (!process.argv.includes('--keep')) {
    fs.rmSync(buildDir, { recursive: true, force: true });
  }
}
process.exit(ok ? 0 : 1);
