#!/usr/bin/env node
/* Execute every host's matrix probe for the wasm32-wasi
 * target in the tinyc-web process runtime (Node) and assert
 * the output.
 *
 * Usage: node run_probes_wasm.mjs <probes-dir>
 * Env:   TINYC_BROWSER_PKG - the browser package root whose
 *        runtime executes the guests (default: this repo's
 *        packages/browser).
 *
 * Every host's wasm32 product is a dylink unit — the one
 * form the linker emits. The native hosts' products are the
 * unit files themselves (probe-<host>-wasm32-wasi.wasm is a
 * file name; the content is the unit envelope); the browser
 * host's product is the runnable JS bundle its package hands
 * a wasm32 product out in (probe-browser-wasm32-wasi.tinyc.js),
 * and the runner extracts the unit the bundle carries from
 * its register descriptor. Either way the unit runs as a
 * process's main module through a Tinyc instance's
 * runWasmFile — the one execution path products take.
 * A unit whose bytes are a raw wasm module instead (a
 * foreign module, not one of this linker's products) runs
 * through runWasmModuleSync, the raw-module entry.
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
const indexModule = await import(
  pathToFileURL(path.join(pkgRoot, 'index.mjs')).href);
const { runWasmModuleSync } = indexModule;

const EXPECT = 'tinyc-probe 55';

// The unit a runnable JS bundle carries, from the descriptor
// its register trailer records.
function unitFromBundle(text, name) {
  const marker = 'TinycProduct.register(';
  const at = text.lastIndexOf(marker);
  if (at < 0) throw new Error(`${name}: bundle carries no register trailer`);
  const descriptor = JSON.parse(
    text.slice(at + marker.length, text.lastIndexOf(');')));
  return Buffer.from(descriptor.wasmBase64, 'base64');
}

/* A mock native module with the libtcc export names, for
 * loadTinycWithNative: the runner needs a Tinyc instance (for
 * its sysroot staging and its process runtime), not the
 * compiler itself. */
function makeMockNative() {
  return {
    main() { return 3; },
    tinyc_main() { return 7; },
    tcc_new() { return { fakeState: true }; },
    tcc_delete() {},
    tcc_set_lib_path() {},
    tcc_set_error_func() {},
    tcc_set_options() { return 0; },
    tcc_add_include_path() { return 0; },
    tcc_add_sysinclude_path() { return 0; },
    tcc_define_symbol() {},
    tcc_undefine_symbol() {},
    tcc_add_file() { return 0; },
    tcc_compile_string() { return 0; },
    tcc_set_output_type() { return 0; },
    tcc_add_library_path() { return 0; },
    tcc_add_library() { return 0; },
    tcc_output_file() { return 0; },
    tcc_relocate() { return 0; },
    tcc_get_symbol() { return 0; },
  };
}

const envelopeText = fs.readFileSync(
  path.join(pkgRoot, 'sysroot', 'sysroot-wasm32-wasi.tinyc.js'), 'utf8');
const fetchImpl = async () => ({
  ok: true,
  status: 200,
  text: async () => envelopeText,
});
const tinyc = await indexModule.loadTinycWithNative(makeMockNative(), {
  sysroot: {
    manifest: indexModule.sysrootManifest,
    fetchImpl,
    includeBinaries: true,
  },
});

const entries = [];
for (const name of fs.readdirSync(dir).sort()) {
  if (!name.startsWith('probe-')) continue;
  if (name.endsWith('-wasm32-wasi.wasm')) {
    entries.push({
      name,
      host: name.slice('probe-'.length, -'-wasm32-wasi.wasm'.length),
      bytes: () => fs.readFileSync(path.join(dir, name)),
    });
  } else if (name.endsWith('-wasm32-wasi.tinyc.js')) {
    entries.push({
      name,
      host: name.slice('probe-'.length, -'-wasm32-wasi.tinyc.js'.length),
      bytes: () => unitFromBundle(
        fs.readFileSync(path.join(dir, name), 'utf8'), name),
    });
  }
}
if (entries.length === 0) {
  console.error(`probe FAIL: no wasm32-wasi probes in ${dir}`);
  process.exit(1);
}
let fail = 0;
let n = 0;
for (const { name, host, bytes } of entries) {
  let text = '';
  let error = null;
  let exitCode = null;
  const product = bytes();
  const isRawWasm = product[0] === 0x00 && product[1] === 0x61 &&
    product[2] === 0x73 && product[3] === 0x6d;
  try {
    if (isRawWasm) {
      // A foreign raw module: the raw-module entry, with byte
      // IO decoded the way the package's own tests decode it.
      const dec = new TextDecoder();
      const io = {
        out: (b) => { text += dec.decode(b, { stream: true }); },
        err: (b) => { text += dec.decode(b, { stream: true }); },
      };
      exitCode = runWasmModuleSync(product, { entry: 'main', io });
    } else {
      // A product of this linker: a dylink unit, run as a
      // process's main module. runWasmFile's IO is text.
      const vfsPath = `/probe-${n++}.tinyc.js`;
      await tinyc.addFile(vfsPath, product);
      exitCode = await tinyc.runWasmFile(vfsPath, {
        entry: 'main',
        callArgs: [0, 0],
        io: {
          out: (t) => { text += t; },
          err: (t) => { text += t; },
        },
      });
    }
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
