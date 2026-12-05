#!/usr/bin/env node
/* Build the standard matrix probe (probe.c) for all 12
 * targets with the browser (wasm) host's compiler bodies,
 * driven through Node the same way the cross-host
 * differential suite drives them. The three none targets
 * have no libc for probe.c: their cell compiles the
 * freestanding probe (tests/flat/flat1.c) to a flat image
 * instead, named *.bin, as in build_probes.sh.
 *
 * Usage: node build_probes_browser.mjs <out-dir>
 *
 * Products land in <out-dir> as probe-browser-<triple>
 * (.exe for the Windows target), matching build_probes.sh's
 * naming. The wasm32-wasi product leaves the instance in
 * the only finished form the package hands a wasm32 product
 * out in — the runnable JS bundle — and lands as
 * probe-browser-wasm32-wasi.tinyc.js; the exec runner
 * (run_probes_wasm.mjs) extracts and runs the module the
 * bundle carries. Prerequisites: the browser
 * package's compiler envelopes and sysroot envelopes are
 * built (packages/browser/build.sh per target and
 * build-sysroot-envelopes.mjs). One line per cell; the exit
 * status is nonzero if any cell fails.
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '..', '..');
const pkg = path.join(repo, 'packages', 'browser');
const outDir = process.argv[2];
if (!outDir) {
  console.error('usage: node build_probes_browser.mjs <out-dir>');
  process.exit(2);
}
fs.mkdirSync(outDir, { recursive: true });

/* Browser target name -> dist triple (the dist uses the
 * mingw name for the windows target). */
const DIST_TRIPLE = {
  'x86_64-linux-gnu': 'x86_64-linux-gnu',
  'aarch64-linux-gnu': 'aarch64-linux-gnu',
  'riscv64-linux-gnu': 'riscv64-linux-gnu',
  'x86_64-windows': 'x86_64-w64-mingw32',
  'aarch64-linux-android': 'aarch64-linux-android',
  'x86_64-linux-android': 'x86_64-linux-android',
  'x86_64-apple-darwin': 'x86_64-apple-darwin',
  'arm64-apple-darwin': 'arm64-apple-darwin',
  'wasm32-wasi': 'wasm32-wasi',
  'x86_64-none': 'x86_64-none',
  'aarch64-none': 'aarch64-none',
  'riscv64-none': 'riscv64-none',
};

const { loadTinyc, TCC_OUTPUT } = await import(
  pathToFileURL(path.join(pkg, 'index.mjs')).href);

const source = fs.readFileSync(path.join(here, 'probe.c'), 'utf8');
const flatSource = fs.readFileSync(
  path.join(here, '..', 'flat', 'flat1.c'), 'utf8');

// The wasm32-wasi cell composes its product with
// exportRunnableJs, which retrieves the product-runtime
// asset through the package transport — a page fetch or a
// script load, neither of which exists in Node. Stage the
// envelope's payload into the shared asset registry
// directly instead: the same payload the script transport
// registers when the envelope loads as a classic script,
// read out of the file the way the package itself reads it
// (the JSON between the first "{" and the last "}").
const runtimeEnvelope = fs.readFileSync(
  path.join(pkg, 'product-runtime.tinyc.js'), 'utf8');
(globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null))['product-runtime'] =
  JSON.parse(runtimeEnvelope.slice(
    runtimeEnvelope.indexOf('{'), runtimeEnvelope.lastIndexOf('}') + 1));

let fail = 0;
for (const [target, triple] of Object.entries(DIST_TRIPLE)) {
  const envelopePath = path.join(pkg, `tcc-${target}.tinyc.js`);
  const sysrootPath = path.join(pkg, 'sysroot', `sysroot-${target}.tinyc.js`);
  const manifestPath = path.join(pkg, 'sysroot-manifests', `${target}.json`);
  if (!fs.existsSync(envelopePath) || !fs.existsSync(sysrootPath)) {
    console.error(`probe BUILD FAILED: browser -> ${triple} (envelope missing)`);
    fail = 1;
    continue;
  }
  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  const compilerEnvelope = fs.readFileSync(envelopePath, 'utf8');
  const sysrootEnvelope = fs.readFileSync(sysrootPath, 'utf8');
  let errText = '';
  const dec = new TextDecoder();
  const io = { err: (b) => { errText += typeof b === 'string' ? b : dec.decode(b, { stream: true }); } };
  try {
    const tinyc = await loadTinyc({
      target,
      io,
      loadModule: async () => compilerEnvelope,
      sysroot: {
        manifest,
        includeBinaries: true,
        fetchImpl: async () => ({ ok: true, status: 200, text: async () => sysrootEnvelope }),
      },
    });
    const st = tinyc.createState();
    try {
      st.setOutputType(TCC_OUTPUT.EXE);
      st.compileString(triple.endsWith('-none') ? flatSource : source);
      st.outputFile('/__probe_out');
      if (triple === 'wasm32-wasi') {
        // A wasm32 product leaves the instance only in a
        // finished form: the runnable JS bundle composed by
        // exportRunnableJs. The probe's verification basis is
        // the module the bundle carries.
        const bundle = await tinyc.exportRunnableJs('/__probe_out');
        fs.writeFileSync(
          path.join(outDir, `probe-browser-${triple}.tinyc.js`), bundle);
      } else {
        const bytes = Buffer.from(tinyc.exportFile('/__probe_out'));
        const suffix = triple === 'x86_64-w64-mingw32' ? '.exe'
          : triple.endsWith('-none') ? '.bin' : '';
        fs.writeFileSync(
          path.join(outDir, `probe-browser-${triple}${suffix}`), bytes);
      }
      console.log(`probe built: browser -> ${triple}`);
    } finally {
      st.delete();
    }
  } catch (e) {
    const lines = errText.trim().split('\n').filter(Boolean);
    console.error(`probe BUILD FAILED: browser -> ${triple}: ` +
      (lines.length ? lines[lines.length - 1] : String(e && e.message || e)));
    fail = 1;
  }
}
process.exit(fail);
