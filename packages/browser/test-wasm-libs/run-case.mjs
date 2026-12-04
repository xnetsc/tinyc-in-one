#!/usr/bin/env node
/* One wasm-libs case in its own process, spawned by the Node
 * runner (run-node.mjs). Each case compiles its multi-MB
 * guest (the default libraries linked in from their static
 * archives) into its own V8 isolate; running all cases in
 * one isolate lets the compiled code accumulate until the
 * isolate dies at exit with a Zone OOM, so the suite splits
 * here: this child runs exactly one case and exits, and the
 * parent keeps the results.
 *
 * The child prints exactly one line to stdout: the JSON
 * result { name, ok, detail }. Guest output stays inside
 * the case (it is part of `detail` on failure). The exit
 * code is 0 when the case passed, 1 otherwise.
 *
 * Usage: node run-case.mjs --case <name>
 *   --build-dir <dir> --sysroot-lib <dir>
 *   --http-base <url>
 * The echo server lives in the parent; the base is its
 * address. The unit files and guest binaries are read
 * from disk (the parent built them before spawning).
 */
import fs from 'node:fs';
import path from 'node:path';
import { createProcess } from '../index.mjs';
import { runOneCase } from './suite.mjs';

function arg(name) {
  const i = process.argv.indexOf(name);
  if (i < 0 || i + 1 >= process.argv.length) {
    throw new Error(`missing ${name} <value>`);
  }
  return process.argv[i + 1];
}

const caseName = arg('--case');
const buildDir = arg('--build-dir');
const sysrootLib = arg('--sysroot-lib');
const httpBase = arg('--http-base');

const units = new Map();
for (const name of ['libhybrid.tinyc.js', 'libhybridbad.tinyc.js']) {
  units.set(name, fs.readFileSync(path.join(buildDir, name)));
}
// The clang/wasi side-module fixtures: prebuilt bare .wasm
// files committed under fixtures/clang/ (with their sources
// and the rebuild commands), served to the loader under
// their file names like any other unit.
const clangFixtureDir = path.join(
  path.dirname(new URL(import.meta.url).pathname), 'fixtures', 'clang');
for (const name of ['libclangcalc.wasm', 'libclangwasi.wasm',
                     'libclangprov.wasm', 'libclangcons.wasm',
                     'libclangbad.wasm']) {
  units.set(name, fs.readFileSync(path.join(clangFixtureDir, name)));
}

const guestBytes = async (name) => fs.readFileSync(path.join(buildDir, name));

const prefetchRemote = async (name) => {
  const res = await fetch(`${httpBase}/${name}`);
  if (!res.ok) throw new Error(`prefetch ${name}: HTTP ${res.status}`);
  const text = await res.text();
  // The host registers the retrieved unit under its
  // canonical sysroot path — the registry is the loader's
  // first local source.
  const manifest = JSON.parse(
    text.slice(text.indexOf(' = ') + 3, text.lastIndexOf(';')));
  const registry = globalThis.__TINYC_DYLINK_REGISTRY__ ??=
    Object.create(null);
  registry[`/sysroot/lib/${name}`] = manifest;
};

let result;
try {
  result = await runOneCase({
    createProcess, guestBytes, units,
    baseUrl: `${httpBase}/`,
    tier: 'simulated',
    prefetchRemote,
  }, caseName);
} catch (err) {
  result = { name: caseName, ok: false, detail: String(err && err.message || err) };
}

// The one stdout line the parent parses; nothing else
// may be written to stdout by this process.
console.log(JSON.stringify(result));
process.exit(result.ok ? 0 : 1);
