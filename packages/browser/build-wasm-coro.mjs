#!/usr/bin/env node
/*
 * Generate the wasm32 sysroot's coroutine archive:
 * sysroot-lib/wasm32-wasi/libtinycoro.a.
 *
 * The archive is the bundled coroutine library — the
 * ucontext surface (getcontext, setcontext, makecontext,
 * swapcontext) — for the wasm32-wasi target, at the same
 * scope as the native packages: tools/build_default_libs.sh
 * builds libtinycoro.a for every native target, and the
 * guest links it with the same -ltinycoro spelling (the four
 * functions also resolve with no -l flag at all, through the
 * object the native builds append to libtcc1.a; the wasm32
 * surface has no libtcc1 append, so the archive is the one
 * provider here).
 *
 * The implementation (libs-config/coro/ucontext_wasm.c) is
 * thin C over JavaScript imports the runtime supplies
 * (tinyc_coro_bind, tinyc_coro_swap, tinyc_coro_switch,
 * tinyc_coro_exit_code): the context machinery itself — the
 * chain table, the stack-pointer exchange, the JSPI
 * suspension — lives in the runtime's JS side
 * (packages/browser/runtime-shims.mjs), and the header the
 * sources compile against is the committed
 * wasm-backend/include/ucontext.h, whose layout the JS side
 * shares.
 *
 * The output is a committed file; this script is run by hand
 * after a library or backend change, not by the sysroot
 * envelope build. The compiler is taken from
 * $TINYC_WASM32_TCC when set, else the backend's build tree.
 *
 * Usage: node build-wasm-coro.mjs [--check]
 *   --check: verify the committed archive matches a fresh
 *   build without writing (exit 1 on drift).
 */
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  checkCurrent, commitOutput, compileObjects, requireExports,
  writeArchive,
} from './build-wasm-static.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../..');
const outDir = path.join(here, 'sysroot-lib', 'wasm32-wasi');
const checkOnly = process.argv.includes('--check');

const tcc = process.env.TINYC_WASM32_TCC ??
  path.join(repo, 'wasm-backend', 'build-src', 'wasm32-tcc');
if (!fs.existsSync(tcc)) {
  console.error(`build-wasm-coro: wasm32-tcc not found at ${tcc}; ` +
    'run wasm-backend/build.sh first');
  process.exit(2);
}

const REQUIRED_EXPORTS = [
  'getcontext', 'setcontext', 'makecontext', 'swapcontext',
];

function buildArchive(tmp) {
  const buildDir = path.join(tmp, 'build');
  const sources = [
    path.join(repo, 'libs-config', 'coro', 'ucontext_wasm.c'),
  ];
  const args = [
    '-nostdlib',
    '-I', path.join(repo, 'wasm-backend', 'include'),
    '-I', path.join(repo, 'vendor-tinycc', 'include'),
    '-I', path.join(repo, 'vendor-tinycc', 'win32', 'include'),
  ];
  const objs = compileObjects(tcc, buildDir, sources, args);
  const out = path.join(tmp, 'libtinycoro.a');
  writeArchive(tcc, out, objs);
  requireExports('build-wasm-coro', out, REQUIRED_EXPORTS);
  return out;
}

// The scratch path is fixed, not randomized, so builds are
// byte-stable and --check can pass (see build-wasm-mbedtls.mjs).
const tmp = path.join(os.tmpdir(), 'tinyc-wasm-coro');
fs.rmSync(tmp, { recursive: true, force: true });
fs.mkdirSync(tmp, { recursive: true });
try {
  const fresh = buildArchive(tmp);
  const out = path.join(outDir, 'libtinycoro.a');
  if (checkOnly) {
    if (!checkCurrent('build-wasm-coro', out, fresh)) process.exit(1);
  } else {
    commitOutput(out, fresh);
  }
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
