#!/usr/bin/env node
/* Build the round-130 signature samples with the browser
 * (wasm) host compiler from the packaged tinyc-web tarball:
 * for each darwin target, a hello exe and a side dylib.
 * These are the products the demo path produces on a Mac -
 * compiled by a non-Mac compiler build, so before round 130
 * they carried no signature at all.
 *
 * Usage: node build_sign_samples.mjs <pkg-dir> <out-dir>
 *
 * <pkg-dir> is the extracted tinyc-web npm tarball (index.mjs,
 * tcc-<target>.tinyc.js envelopes, sysroot-manifests/), with
 * the sysroot envelopes placed in its sysroot/ directory by
 * the caller: since round 212 they are separate release
 * files, not part of the tarball (the macOS CI step places
 * the sysroot-envelopes artifact there, as does the browser
 * consumer job). One line per product; the exit status is
 * nonzero on failure.
 */
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [pkg, outDir] = process.argv.slice(2);
if (!pkg || !outDir) {
  console.error('usage: build_sign_samples.mjs <pkg-dir> <out-dir>');
  process.exit(2);
}
fs.mkdirSync(outDir, { recursive: true });

const { loadTinyc, TCC_OUTPUT } = await import(
  pathToFileURL(path.join(pkg, 'index.mjs')).href);

// Same staging as tests/probe/build_probes_browser.mjs: the
// product-runtime asset has no page/script transport under
// Node, so register the envelope payload directly.
const runtimeEnvelope = fs.readFileSync(
  path.join(pkg, 'product-runtime.tinyc.js'), 'utf8');
(globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null))['product-runtime'] =
  JSON.parse(runtimeEnvelope.slice(
    runtimeEnvelope.indexOf('{'), runtimeEnvelope.lastIndexOf('}') + 1));

const EXE_SRC =
  '#include <stdio.h>\n' +
  'int main(void) { printf("tinyc-sign-sample 42\\n"); return 42; }\n';
const LIB_SRC = 'int side_add(int a, int b) { return a + b; }\n';

let fail = 0;
for (const target of ['arm64-apple-darwin', 'x86_64-apple-darwin']) {
  const compilerEnvelope = fs.readFileSync(
    path.join(pkg, `tcc-${target}.tinyc.js`), 'utf8');
  const sysrootEnvelope = fs.readFileSync(
    path.join(pkg, 'sysroot', `sysroot-${target}.tinyc.js`), 'utf8');
  const manifest = JSON.parse(fs.readFileSync(
    path.join(pkg, 'sysroot-manifests', `${target}.json`), 'utf8'));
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
    for (const [kind, src, type, name] of [
      ['exe', EXE_SRC, TCC_OUTPUT.EXE, `sign-sample-${target}`],
      ['dylib', LIB_SRC, TCC_OUTPUT.DLL, `libsignside-${target}.dylib`],
    ]) {
      const st = tinyc.createState();
      try {
        st.setOutputType(type);
        st.compileString(src);
        st.outputFile('/__sign_out');
        fs.writeFileSync(
          path.join(outDir, name), Buffer.from(tinyc.exportFile('/__sign_out')));
        console.log(`sign sample built: browser -> ${target} (${kind})`);
      } finally {
        st.delete();
      }
    }
  } catch (e) {
    const lines = errText.trim().split('\n').filter(Boolean);
    console.error(`sign sample FAILED: browser -> ${target}: ` +
      (lines.length ? lines[lines.length - 1] : String(e && e.message || e)));
    fail = 1;
  }
}
process.exit(fail);
