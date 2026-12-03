// gen-import-libs.mjs - build the wasm import libraries (.a stub
// archives) for the sysroot's side-unit libraries.
//
// An import library is a deterministic ar archive whose only
// member is a text table mapping function symbols to the side
// unit that provides them:
//
//     TINYC-IMPLIB-1
//     unit libmbedtls
//     sym mbedtls_aes_init
//     ...
//
// The wasm linker consumes the whole table when the archive is
// linked with the ordinary -l spelling (-lmbedcrypto, -lpcre2,
// -lcurl) and records the unit in the product's needed list for
// every table symbol the product leaves undefined - the same
// needed record a DT_NEEDED entry carries for a native link.
// The symbol list is derived from the unit's own manifest (its
// kind-0, i.e. function, exports), so the unit file stays the
// single source of truth.
//
// The mbedTLS unit carries the whole library (crypto, x509 and
// TLS in one side module), so its three archives partition the
// unit's symbols by the native archive grouping: a guest that
// links only -lmbedcrypto leaves the TLS symbols undefined,
// exactly as against the native static archives, and linking
// -lmbedtls or -lmbedx509 records the same unit in the needed
// list.
//
// Usage:
//   node gen-import-libs.mjs           regenerate the .a files
//   node gen-import-libs.mjs --check   fail if a committed .a differs
//
// Other build scripts (the test suites' side libraries) import
// writeImportLibrary from here instead of growing their own
// archive writers.

import { readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

const HERE = dirname(fileURLToPath(import.meta.url));
export const SYSROOT_LIB = join(HERE, 'sysroot-lib', 'wasm32-wasi');

/** Parse a unit file's manifest JSON. */
export function unitManifest(unitText) {
  const start = unitText.indexOf('= {');
  if (start < 0) throw new Error('gen-import-libs: no manifest assignment found');
  const json = unitText.slice(start + 2, unitText.lastIndexOf('}') + 1);
  const m = JSON.parse(json);
  if (m.version !== 1 || !Array.isArray(m.exports)) {
    throw new Error('gen-import-libs: malformed unit manifest');
  }
  return m;
}

/** The deterministic ar bytes of the import library for one unit.
 *  When `only` is given, the table carries only the symbols it
 *  accepts (a partition of the unit's exports over several
 *  archives). */
export function importLibraryBytes(unitText, unitName, only = null) {
  const m = unitManifest(unitText);
  // Function exports (kind 0) and data exports (kind 1, including
  // TLS variables): a guest may reference either from the unit.
  let syms = m.exports.filter((e) => e.kind === 0 || e.kind === 1).map((e) => e.name);
  if (only) syms = syms.filter(only);
  if (syms.length === 0) {
    throw new Error(`gen-import-libs: unit for ${unitName} exports no functions`);
  }
  let content = `TINYC-IMPLIB-1\nunit ${unitName}\n`;
  for (const s of syms) content += `sym ${s}\n`;
  const body = Buffer.from(content, 'utf8');
  const header = Buffer.alloc(60, 0x20);
  header.write('__tinyc_implib__', 0);
  header.write('0', 16);            // mtime
  header.write('0', 28);            // uid
  header.write('0', 34);            // gid
  header.write('100644', 40);       // mode
  header.write(String(body.length), 48);
  header.write('`\n', 58);
  const parts = [Buffer.from('!<arch>\n', 'utf8'), header, body];
  if (body.length % 2) parts.push(Buffer.from('\n', 'utf8'));
  return Buffer.concat(parts);
}

/** Write the import library for a unit file next to it (or at outPath). */
export function writeImportLibrary(unitPath, unitName, outPath) {
  const bytes = importLibraryBytes(readFileSync(unitPath, 'utf8'), unitName);
  writeFileSync(outPath, bytes);
  return bytes;
}

// The native archive grouping of the mbedTLS unit's symbols:
// the TLS group holds the ssl, net, debug and mps modules, the
// x509 group the x509 and pkcs7 modules, and everything else
// (the crypto modules, PSA, pk, asn1, error, version, the
// acceleration selector) is the crypto group.
function mbedtlsGroup(name) {
  if (/^mbedtls_(ssl_|net_|debug_|mps_)/.test(name)) return 'tls';
  if (/^mbedtls_(x509|pkcs7_)/.test(name)) return 'x509';
  return 'crypto';
}

const LIBS = [
  { archive: 'libmbedcrypto.a', unitFile: 'libmbedtls.tinyc.js', unit: 'libmbedtls', only: (n) => mbedtlsGroup(n) === 'crypto' },
  { archive: 'libmbedx509.a', unitFile: 'libmbedtls.tinyc.js', unit: 'libmbedtls', only: (n) => mbedtlsGroup(n) === 'x509' },
  { archive: 'libmbedtls.a', unitFile: 'libmbedtls.tinyc.js', unit: 'libmbedtls', only: (n) => mbedtlsGroup(n) === 'tls' },
  { archive: 'libpcre2.a', unitFile: 'libpcre2.tinyc.js', unit: 'libpcre2' },
  { archive: 'libcurl.a', unitFile: 'libcurl.tinyc.js', unit: 'libcurl' },
  { archive: 'libpqc.a', unitFile: 'libpqc.tinyc.js', unit: 'libpqc' },
];

function main() {
  const check = process.argv.includes('--check');
  let failed = false;
  for (const lib of LIBS) {
    const unitPath = join(SYSROOT_LIB, lib.unitFile);
    const outPath = join(SYSROOT_LIB, lib.archive);
    const bytes = importLibraryBytes(readFileSync(unitPath, 'utf8'), lib.unit, lib.only ?? null);
    if (check) {
      let committed = null;
      try { committed = readFileSync(outPath); } catch { /* missing */ }
      if (!committed || !committed.equals(bytes)) {
        console.error(`gen-import-libs: ${lib.archive} is stale; regenerate it`);
        failed = true;
      }
    } else {
      writeFileSync(outPath, bytes);
      console.log(`gen-import-libs: wrote ${lib.archive} (${bytes.length} bytes)`);
    }
  }
  // The loader may serve the SIMD variant wherever the portable
  // unit was expected, so the portable unit's function set is the
  // contract floor: every function it exports must also exist in
  // the SIMD variant. The reverse need not hold - the SIMD build
  // also exports its cross-TU accelerator helpers (the same
  // symbols the native archive carries for aesni & friends),
  // which no guest can reference through the headers.
  try {
    const simdText = readFileSync(join(SYSROOT_LIB, 'libmbedtls-simd.tinyc.js'), 'utf8');
    const base = unitManifest(readFileSync(join(SYSROOT_LIB, 'libmbedtls.tinyc.js'), 'utf8'));
    const simd = unitManifest(simdText);
    const simdFns = new Set(simd.exports.filter((e) => e.kind === 0 || e.kind === 1).map((e) => e.name));
    const missing = base.exports.filter((e) => (e.kind === 0 || e.kind === 1) && !simdFns.has(e.name));
    if (missing.length > 0) {
      console.error('gen-import-libs: libmbedtls-simd lacks portable exports: ' +
        missing.map((e) => e.name).join(', '));
      failed = true;
    }
  } catch { /* the simd variant is not present yet */ }
  if (failed) process.exit(1);
}

if (process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1]) {
  main();
}
