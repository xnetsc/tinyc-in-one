#!/usr/bin/env node
/*
 * Generate the wasm32 sysroot's post-quantum unit:
 * sysroot-lib/wasm32-wasi/libpqc.tinyc.js.
 *
 * The unit is the bundled post-quantum library — the vendored
 * FIPS 203 / FIPS 204 parameter sets (vendor-pqc/) and the PSA
 * slice (libs-config/pqc/) — compiled by the wasm32 compiler
 * as a shared (dylink side) module, at the same scope as the
 * native packages: tools/build_default_libs.sh builds the
 * same sources into libpqc.a for every native target, and the
 * guest links it with the same -lpqc spelling through the
 * import library gen-import-libs.mjs derives from this unit.
 *
 * The PSA headers the unit is compiled against are the
 * committed wasm-backend/include/psa headers, which carry the
 * same post-quantum additions (libs-config/patches/
 * psa-pqc-headers.patch) the native staging applies to its
 * header copies. Randomness comes from the libmbedtls unit:
 * the PSA slice seeds its CTR-DRBG from that unit's hardware
 * entropy poll (the host CSPRNG), so the unit imports
 * mbedtls_ctr_drbg_* and mbedtls_hardware_poll from it. The
 * build links the libmbedcrypto import library so the unit
 * records libmbedtls in its needed list and the loader
 * instantiates that unit first (it also provides the 64-bit
 * shift helpers the vendored code uses).
 *
 * The output is a committed file; this script is run by hand
 * after a library or backend change, not by the sysroot
 * envelope build. The compiler is taken from
 * $TINYC_WASM32_TCC when set, else the backend's build tree.
 *
 * Usage: node build-wasm-pqc.mjs [--check]
 *   --check: verify the committed unit matches a fresh build
 *   without writing (exit 1 on drift).
 */
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../..');
const outDir = path.join(here, 'sysroot-lib', 'wasm32-wasi');
const checkOnly = process.argv.includes('--check');

const tcc = process.env.TINYC_WASM32_TCC ??
  path.join(repo, 'wasm-backend', 'build-src', 'wasm32-tcc');
if (!fs.existsSync(tcc)) {
  console.error(`build-wasm-pqc: wasm32-tcc not found at ${tcc}; ` +
    'run wasm-backend/build.sh first');
  process.exit(2);
}

const SCHEMES = [
  'ml-kem-512', 'ml-kem-768', 'ml-kem-1024',
  'ml-dsa-44', 'ml-dsa-65', 'ml-dsa-87',
];
const GLUE = [
  'glue_mlkem512', 'glue_mlkem768', 'glue_mlkem1024',
  'glue_mldsa44', 'glue_mldsa65', 'glue_mldsa87',
];

const REQUIRED_EXPORTS = [
  'psa_crypto_init', 'psa_import_key', 'psa_generate_key',
  'psa_export_key', 'psa_export_public_key', 'psa_destroy_key',
  'psa_get_key_attributes', 'psa_sign_message', 'psa_verify_message',
  'psa_sign_hash', 'psa_verify_hash',
  'psa_sign_message_with_context', 'psa_verify_message_with_context',
  'psa_encapsulate', 'psa_decapsulate',
];

// Symbols the unit takes from the libmbedtls unit; the build
// fails if that unit does not export them.
const MBEDTLS_IMPORTS = [
  'mbedtls_ctr_drbg_init', 'mbedtls_ctr_drbg_seed',
  'mbedtls_ctr_drbg_random', 'mbedtls_hardware_poll',
];

function buildUnit(tmp) {
  const buildDir = path.join(tmp, 'build');
  fs.mkdirSync(buildDir, { recursive: true });
  const sources = [];
  for (const scheme of SCHEMES) {
    const dir = path.join(repo, 'vendor-pqc', scheme);
    for (const name of fs.readdirSync(dir).sort()) {
      if (name.endsWith('.c')) sources.push(path.join(dir, name));
    }
  }
  sources.push(path.join(repo, 'vendor-pqc', 'common', 'fips202.c'));
  for (const glue of GLUE) {
    sources.push(path.join(repo, 'libs-config', 'pqc', `${glue}.c`));
  }
  sources.push(path.join(repo, 'libs-config', 'pqc', 'psa_pqc.c'));
  const fileName = 'libpqc.tinyc.js';
  const args = [
    '-nostdlib', '-shared',
    '-I', path.join(repo, 'wasm-backend', 'include'),
    // Ahead of vendor-pqc/common: the libpqc randombytes.h
    // (libs-config/pqc-shim/), which takes size_t from
    // <stddef.h> where the vendored header includes the
    // <unistd.h> the wasm32 C library does not have.
    '-I', path.join(repo, 'libs-config', 'pqc-shim'),
    '-I', path.join(repo, 'vendor-pqc', 'common'),
    '-I', path.join(repo, 'libs-config', 'pqc'),
    '-I', path.join(repo, 'vendor-tinycc', 'include'),
    '-I', path.join(repo, 'vendor-tinycc', 'win32', 'include'),
    // The vendored compat.h (included by the ML-KEM verify.c
    // files) selects a compiler face: its GCC face enables an
    // inline-asm optimization barrier the wasm32 compiler
    // cannot compile (and does not need: verify.c and kem.c
    // are separate translation units here, the case the
    // barrier's own comment exempts), while its MSVC face is
    // inert for the clean implementations. Present the MSVC
    // face, as the native TCC builds do; psa_pqc.c removes
    // the define again before its Mbed TLS includes.
    '-D_MSC_VER=1930',
    '-L', outDir, '-lmbedcrypto',
    ...sources, '-o', fileName,
  ];
  execFileSync(tcc, args, { stdio: 'inherit', cwd: buildDir });
  const text = fs.readFileSync(path.join(buildDir, fileName), 'utf8');
  const meta = JSON.parse(text.slice(text.indexOf(' = ') + 3,
                                     text.lastIndexOf(';')));
  if (typeof meta.body !== 'string' || meta.js !== undefined) {
    console.error(`build-wasm-pqc: ${fileName} is not a wasm-kind unit`);
    process.exit(1);
  }
  const exported = new Set(meta.exports.filter((e) => e.kind === 0).map((e) => e.name));
  const missing = REQUIRED_EXPORTS.filter((n) => !exported.has(n));
  if (missing.length) {
    console.error(`build-wasm-pqc: ${fileName} is missing exports: ${missing.join(' ')}`);
    process.exit(1);
  }
  // The mbedtls unit must be able to serve the imports.
  const mbedText = fs.readFileSync(
    path.join(outDir, 'libmbedtls.tinyc.js'), 'utf8');
  const mbedMeta = JSON.parse(mbedText.slice(mbedText.indexOf(' = ') + 3,
                                             mbedText.lastIndexOf(';')));
  const mbedExported = new Set(
    mbedMeta.exports.filter((e) => e.kind === 0).map((e) => e.name));
  const unserved = MBEDTLS_IMPORTS.filter((n) => !mbedExported.has(n));
  if (unserved.length) {
    console.error(`build-wasm-pqc: libmbedtls unit does not export: ${unserved.join(' ')}`);
    process.exit(1);
  }
  return text;
}

// The scratch path is fixed, not randomized, so builds are
// byte-stable and --check can pass (see build-wasm-mbedtls.mjs).
const tmp = path.join(os.tmpdir(), 'tinyc-wasm-pqc');
fs.rmSync(tmp, { recursive: true, force: true });
fs.mkdirSync(tmp, { recursive: true });
try {
  const text = buildUnit(tmp);
  const out = path.join(outDir, 'libpqc.tinyc.js');
  if (checkOnly) {
    const committed = fs.existsSync(out) ? fs.readFileSync(out, 'utf8') : null;
    if (committed !== text) {
      console.error('build-wasm-pqc: committed libpqc.tinyc.js has drifted; ' +
        'regenerate with: node build-wasm-pqc.mjs');
      process.exit(1);
    }
    console.log('build-wasm-pqc: committed libpqc.tinyc.js is current');
  } else {
    fs.writeFileSync(out, text);
    console.log(`build-wasm-pqc: wrote ${out} (${text.length} bytes)`);
  }
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
