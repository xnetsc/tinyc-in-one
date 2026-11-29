#!/usr/bin/env node
/* Execute every host's matrix probe for the wasm32-wasi
 * target in the tinyc-web process runtime (Node) and assert
 * the output.
 *
 * Usage: node run_probes_wasm.mjs <probes-dir>
 * Env:   TINYC_BROWSER_PKG - the browser package root whose
 *        createProcess runs the guests (default: this repo's
 *        packages/browser).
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
const { createProcess } = await import(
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
  const proc = createProcess({
    io: {
      out: (t) => { text += t; },
      err: (t) => { text += t; },
    },
  });
  try {
    const res = await proc.runMainModule(fs.readFileSync(path.join(dir, name)));
    exitCode = res.exitCode;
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
