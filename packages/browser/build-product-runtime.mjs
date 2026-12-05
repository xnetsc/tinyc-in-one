#!/usr/bin/env node
// Build product-runtime.tinyc.js: the asset envelope carrying
// the runnable JS product form's runtime.
//
// The runtime is product-entry.mjs bundled with esbuild into
// an IIFE that exposes the global `TinycProduct` — the one
// product form: the package's own process machinery
// (createProcess and everything it pulls from
// runtime-core.mjs), with no compiler module inlined: a
// product runs compiled bytes, it does not compile. The
// envelope carries the runtime in two compositions of that
// one form — product-entry.mjs (the guest file machinery
// wired in) and product-entry-nofile.mjs (the same runtime
// without it) — and Tinyc.exportRunnableJs composes each
// product with the composition the product's own reachable
// surface calls for. The envelope also carries the thread
// worker's script in the same two compositions
// (thread-worker-entry.mjs and
// thread-worker-entry-nofile.mjs, each bundled as one
// self-contained module): Tinyc.exportRunnableJs registers
// that text in a product whose surface reaches the pthread
// surface, and the product spawns its real-tier thread
// workers from it through a Blob URL, so a single-file
// product brings its thread worker with it instead of naming
// the package's worker.mjs. The bundle texts travel as an
// asset envelope payload
// ({ runtime, runtimeNoFile, threadWorker, threadWorkerNoFile })
// under the key `product-runtime`, the same shipped form as
// the compiler's own assets, so Tinyc.exportRunnableJs
// retrieves it through the package transport from beside the
// package's files and composes the product file from it.
//
// Uses esbuild: a locally installed copy when present, otherwise
// `npx esbuild@0.25.8`. Run directly (node
// build-product-runtime.mjs) or via `npm run build:product`.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const entry = path.join(here, 'product-entry.mjs');
const nofileEntry = path.join(here, 'product-entry-nofile.mjs');
const workerEntry = path.join(here, 'thread-worker-entry.mjs');
const workerNofileEntry = path.join(here, 'thread-worker-entry-nofile.mjs');
const outfile = path.join(here, 'product-runtime.tinyc.js');

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-product-'));
const bundlePath = path.join(tmp, 'product-runtime.js');
const nofileBundlePath = path.join(tmp, 'product-runtime-nofile.js');
const workerBundlePath = path.join(tmp, 'thread-worker.js');
const workerNofileBundlePath = path.join(tmp, 'thread-worker-nofile.js');
try {
  const buildOptions = {
    entryPoints: [entry],
    bundle: true,
    format: 'iife',
    globalName: 'TinycProduct',
    platform: 'browser',
    outfile: bundlePath,
    logLevel: 'info',
  };
  const nofileBuildOptions = {
    entryPoints: [nofileEntry],
    bundle: true,
    format: 'iife',
    globalName: 'TinycProduct',
    platform: 'browser',
    outfile: nofileBundlePath,
    logLevel: 'info',
  };
  const workerBuildOptions = {
    entryPoints: [workerEntry],
    bundle: true,
    format: 'esm',
    platform: 'browser',
    outfile: workerBundlePath,
    logLevel: 'info',
  };
  const workerNofileBuildOptions = {
    entryPoints: [workerNofileEntry],
    bundle: true,
    format: 'esm',
    platform: 'browser',
    outfile: workerNofileBundlePath,
    logLevel: 'info',
  };

  let esbuild = null;
  try {
    esbuild = await import('esbuild');
  } catch {
    // No local install; fall back to npx below.
  }

  if (esbuild) {
    await esbuild.build(buildOptions);
    await esbuild.build(nofileBuildOptions);
    await esbuild.build(workerBuildOptions);
    await esbuild.build(workerNofileBuildOptions);
  } else {
    const builds = [
      [entry, [
        '--bundle', '--format=iife', '--global-name=TinycProduct',
        '--platform=browser', `--outfile=${bundlePath}`,
      ]],
      [nofileEntry, [
        '--bundle', '--format=iife', '--global-name=TinycProduct',
        '--platform=browser', `--outfile=${nofileBundlePath}`,
      ]],
      [workerEntry, [
        '--bundle', '--format=esm',
        '--platform=browser', `--outfile=${workerBundlePath}`,
      ]],
      [workerNofileEntry, [
        '--bundle', '--format=esm',
        '--platform=browser', `--outfile=${workerNofileBundlePath}`,
      ]],
    ];
    for (const [input, args] of builds) {
      const res = spawnSync('npx',
        ['--yes', 'esbuild@0.25.8', input, ...args],
        { stdio: 'inherit' });
      if (res.status !== 0) process.exit(res.status ?? 1);
    }
  }

  const runtime = fs.readFileSync(bundlePath, 'utf8');
  const runtimeNoFile = fs.readFileSync(nofileBundlePath, 'utf8');
  const threadWorker = fs.readFileSync(workerBundlePath, 'utf8');
  const threadWorkerNoFile = fs.readFileSync(workerNofileBundlePath, 'utf8');
  const envelope =
    'globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null);\n' +
    `globalThis.__TINYC_ASSET_REGISTRY__[${JSON.stringify('product-runtime')}] = ` +
    `${JSON.stringify({ runtime, runtimeNoFile, threadWorker, threadWorkerNoFile })};\n`;
  fs.writeFileSync(outfile, envelope);
  console.log(
    `product-runtime.tinyc.js built: ${envelope.length} bytes ` +
    `(runtime bundle ${runtime.length} bytes, ` +
    `no-file runtime bundle ${runtimeNoFile.length} bytes, ` +
    `thread worker bundle ${threadWorker.length} bytes, ` +
    `no-file thread worker bundle ${threadWorkerNoFile.length} bytes)`);
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
