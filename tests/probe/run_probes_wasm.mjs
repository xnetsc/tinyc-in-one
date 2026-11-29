#!/usr/bin/env node
/* Execute every host's matrix probe for the wasm32-wasi
 * target in the tinyc-web process runtime (Node) and assert
 * the output.
 *
 * Usage: node run_probes_wasm.mjs <probes-dir>
 * Env:   TINYC_BROWSER_PKG - the browser package root whose
 *        standalone runner executes the guests (default: this
 *        repo's packages/browser).
 *
 * The probe files are standalone wasm32-wasi modules (built
 * with -nostdlib, no dylink envelope), so they run through
 * runWasmModuleSync — the same path TinycState.run takes for
 * a product that is not a dylink unit file. runMainModule is
 * only for dylink unit files and rejects a standalone module.
 * With -nostdlib the module carries no WASI startup, so it
 * exports main (not _start) and imports printf from the "env"
 * shims; the entry call returns main's return value as the
 * exit code.
 *
 * One PASS/FAIL line per (host, wasm32-wasi) cell; the exit
 * status is nonzero if any cell fails or none is found.
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '..', '..');
const dir = process.argv[2];
if (!dir) {
  console.error('usage: node run_probes_wasm.mjs <probes-dir>');
  process.exit(2);
}
const pkgRoot = process.env.TINYC_BROWSER_PKG ||
  path.join(repo, 'packages', 'browser');
const { runWasmModuleSync } = await import(
  pathToFileURL(path.join(pkgRoot, 'index.mjs')).href);

const EXPECT = 'tinyc-probe 55';
const files = fs.readdirSync(dir)
  .filter((n) => n.startsWith('probe-') && n.endsWith('-wasm32-wasi.wasm'))
  .sort();
if (files.length === 0) {
  console.error(`probe FAIL: no wasm32-wasi probes in ${dir}`);
  process.exit(1);
}
let fail = 0;
for (const name of files) {
  const host = name.slice('probe-'.length, -'-wasm32-wasi.wasm'.length);
  let text = '';
  let error = null;
  let exitCode = null;
  // runWasmModuleSync takes byte IO; decode each fd_write chunk
  // the way the browser package's own tests do.
  const dec = new TextDecoder();
  const io = {
    out: (b) => { text += dec.decode(b, { stream: true }); },
    err: (b) => { text += dec.decode(b, { stream: true }); },
  };
  try {
    // A named entry returns the function's return value as-is,
    // so main's return value is the exit code.
    exitCode = runWasmModuleSync(fs.readFileSync(path.join(dir, name)), {
      entry: 'main',
      io,
    });
  } catch (e) {
    error = String(e && e.message || e);
  }
  const got = text.trim();
  if (!error && exitCode === 0 && got === EXPECT) {
    console.log(`probe PASS: ${host} -> wasm32-wasi (node-runtime)`);
  } else {
    console.error(`probe FAIL: ${host} -> wasm32-wasi (node-runtime): ` +
      (error || `exit ${exitCode}, got '${got}'`));
    fail = 1;
  }
}
process.exit(fail);
