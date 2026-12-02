#!/usr/bin/env node
// Build product-runtime.tinyc.js: the asset envelope carrying
// the runnable JS product form's runtime.
//
// The runtime is product-entry.mjs bundled with esbuild into one
// IIFE that exposes the global `TinycProduct` — the package's own
// process machinery (createProcess and everything it pulls from
// index.mjs), with no compiler module inlined: a product runs
// compiled bytes, it does not compile. The envelope also carries
// the thread worker's script (thread-worker-entry.mjs bundled as
// one self-contained module): Tinyc.exportRunnableJs registers
// that text in every product it composes, and the product spawns
// its real-tier thread workers from it through a Blob URL, so a
// single-file product brings its thread worker with it instead
// of naming the package's worker.mjs. The bundle texts travel as
// an asset envelope payload ({ runtime, threadWorker }) under
// the key `product-runtime`, the same shipped form as the
// compiler's own assets, so Tinyc.exportRunnableJs retrieves it
// through the package transport from beside the package's files
// and composes the product file from it.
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
const workerEntry = path.join(here, 'thread-worker-entry.mjs');
const outfile = path.join(here, 'product-runtime.tinyc.js');

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-product-'));
const bundlePath = path.join(tmp, 'product-runtime.js');
const workerBundlePath = path.join(tmp, 'thread-worker.js');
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
  const workerBuildOptions = {
    entryPoints: [workerEntry],
    bundle: true,
    format: 'esm',
    platform: 'browser',
    outfile: workerBundlePath,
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
    await esbuild.build(workerBuildOptions);
  } else {
    const builds = [
      [entry, [
        '--bundle', '--format=iife', '--global-name=TinycProduct',
        '--platform=browser', `--outfile=${bundlePath}`,
      ]],
      [workerEntry, [
        '--bundle', '--format=esm',
        '--platform=browser', `--outfile=${workerBundlePath}`,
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
  const threadWorker = fs.readFileSync(workerBundlePath, 'utf8');
  const envelope =
    'globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null);\n' +
    `globalThis.__TINYC_ASSET_REGISTRY__[${JSON.stringify('product-runtime')}] = ` +
    `${JSON.stringify({ runtime, threadWorker })};\n`;
  fs.writeFileSync(outfile, envelope);
  console.log(
    `product-runtime.tinyc.js built: ${envelope.length} bytes ` +
    `(runtime bundle ${runtime.length} bytes, ` +
    `thread worker bundle ${threadWorker.length} bytes)`);
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
