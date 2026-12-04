// gen-import-libs.mjs - build wasm import libraries (.a stub
// archives) for side-unit libraries.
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
// linked with the ordinary -l spelling and records the unit in
// the product's needed list for every table symbol the product
// leaves undefined - the same needed record a DT_NEEDED entry
// carries for a native link. The symbol list is derived from
// the unit's own manifest (its kind-0, i.e. function, exports),
// so the unit file stays the single source of truth.
//
// The sysroot's default libraries (libcurl, PCRE2, mbedTLS,
// libpqc) are true static archives and have no import
// libraries; this writer serves the side libraries a build
// composes itself - the test suites' hybrid units import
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
