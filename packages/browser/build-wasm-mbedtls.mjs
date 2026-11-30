#!/usr/bin/env node
/*
 * Generate the wasm32 sysroot's mbedTLS crypto units:
 * sysroot-lib/wasm32-wasi/libmbedtls.tinyc.js (portable) and
 * sysroot-lib/wasm32-wasi/libmbedtls-simd.tinyc.js (merged
 * portable + wasm SIMD).
 *
 * Both units are the vendored mbedTLS library compiled by the
 * wasm32 compiler as shared (dylink side) modules — the C form of the
 * crypto surface the js-kind unit from libsrc/libmbedtls.js
 * used to supply (the three digests and the generic MD layer
 * with HMAC, AES in ECB/CBC/CFB128/CFB8/OFB/CTR, and Base64).
 * The library sources are copied to a scratch tree, every
 * libs-config/patches/mbedtls-*.patch is applied with
 * tools/apply_patch.py, and the wasm acceleration sources in
 * libs-config/wasm32/ are copied into the scratch library
 * directory, the same staging the bundled native builds use.
 *
 * The portable variant carries only the library's portable
 * code. The libmbedtls-simd.tinyc.js variant is a merged
 * module: it compiles the v128 implementations in
 * libs-config/wasm32/ alongside the portable code, and the
 * dispatch points in libs-config/patches/
 * mbedtls-wasm-simd.patch route each block operation through
 * the bundled dispatcher (libs-config/wasm32/
 * tinyc_mbedtls_accel.c, compiled into both variants under
 * MBEDTLS_TINYC_ACCEL), which takes the v128 side unless the
 * guest pinned the portable side with
 * tinyc_mbedtls_set_accel() (wasm-backend/include/
 * tinyc_mbedtls_accel.h). The loader selects this variant
 * only when the engine validates the v128 probe module, so
 * the SIMD side is present exactly where it can run.
 *
 * The configuration is the shipped wasm32 one: the include
 * order puts wasm-backend/include first, so its
 * mbedtls/mbedtls_config.h shadows the upstream file. The
 * CFB/OFB/CTR mode switches are defined on the library's
 * compile line only — the shipped configuration enables CBC
 * in the header, and the C unit must still carry the full
 * mode surface the unit exports; guest code declares what it
 * calls the same way it did against the JS unit.
 *
 * The outputs are committed files; this script is run by hand
 * after a library or backend change, not by the sysroot
 * envelope build. The compiler is taken from
 * $TINYC_WASM32_TCC when set, else the backend's build tree.
 *
 * Usage: node build-wasm-mbedtls.mjs [--check]
 *   --check: verify the committed units match fresh builds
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
  console.error(`build-wasm-mbedtls: wasm32-tcc not found at ${tcc}; ` +
    'run wasm-backend/build.sh first');
  process.exit(2);
}

// Library modules for the exported surface. md.c needs the
// digest modules and the constant-time helpers; platform_util
// carries the zeroize and allocator-independent utilities the
// rest call.
const MODULES = [
  'aes', 'base64', 'md', 'md5', 'sha256', 'sha512',
  'platform_util', 'constant_time',
];

const REQUIRED_EXPORTS = [
  'mbedtls_sha256_init', 'mbedtls_sha256_free', 'mbedtls_sha256_starts',
  'mbedtls_sha256_update', 'mbedtls_sha256_finish', 'mbedtls_sha256_clone',
  'mbedtls_sha256',
  'mbedtls_sha512_init', 'mbedtls_sha512_free', 'mbedtls_sha512_starts',
  'mbedtls_sha512_update', 'mbedtls_sha512_finish', 'mbedtls_sha512_clone',
  'mbedtls_sha512',
  'mbedtls_md5_init', 'mbedtls_md5_free', 'mbedtls_md5_starts',
  'mbedtls_md5_update', 'mbedtls_md5_finish', 'mbedtls_md5_clone',
  'mbedtls_md5',
  'mbedtls_aes_init', 'mbedtls_aes_free', 'mbedtls_aes_setkey_enc',
  'mbedtls_aes_setkey_dec', 'mbedtls_aes_crypt_ecb', 'mbedtls_aes_crypt_cbc',
  'mbedtls_aes_crypt_cfb128', 'mbedtls_aes_crypt_cfb8',
  'mbedtls_aes_crypt_ofb', 'mbedtls_aes_crypt_ctr',
  'mbedtls_base64_encode', 'mbedtls_base64_decode',
  'mbedtls_md_init', 'mbedtls_md_free', 'mbedtls_md_info_from_type',
  'mbedtls_md_info_from_string', 'mbedtls_md_info_from_ctx',
  'mbedtls_md_get_type', 'mbedtls_md_get_size', 'mbedtls_md_get_name',
  'mbedtls_md_setup', 'mbedtls_md_starts', 'mbedtls_md_update',
  'mbedtls_md_finish', 'mbedtls_md', 'mbedtls_md_clone',
  'mbedtls_md_hmac_starts', 'mbedtls_md_hmac_update',
  'mbedtls_md_hmac_finish', 'mbedtls_md_hmac_reset', 'mbedtls_md_hmac',
  'tinyc_mbedtls_set_accel',
];

function stageScratch(tmp) {
  const scratch = path.join(tmp, 'mbedtls-src');
  fs.cpSync(path.join(repo, 'vendor-mbedtls', 'library'),
            path.join(scratch, 'library'), { recursive: true });
  fs.cpSync(path.join(repo, 'vendor-mbedtls', 'include'),
            path.join(scratch, 'include'), { recursive: true });
  const patchDir = path.join(repo, 'libs-config', 'patches');
  for (const name of fs.readdirSync(patchDir).sort()) {
    if (!/^mbedtls-.*\.patch$/.test(name)) continue;
    execFileSync('python3',
      [path.join(repo, 'tools', 'apply_patch.py'),
       path.join(patchDir, name), scratch],
      { stdio: 'inherit' });
  }
  const accelDir = path.join(repo, 'libs-config', 'wasm32');
  const accel = [];
  for (const name of fs.readdirSync(accelDir).sort()) {
    if (!name.endsWith('.c')) continue;
    fs.copyFileSync(path.join(accelDir, name),
                    path.join(scratch, 'library', name));
    accel.push(path.join(scratch, 'library', name));
  }
  return { scratch, accel };
}

// The library headers define static inline helpers (the
// unaligned-access and byte-swap helpers in alignment.h, the
// buffer and xor helpers in common.h) that every translation
// unit including them emits under the same name. The wasm
// linker resolves a same-named static function in another
// unit to the first unit's copy and corrupts the module, so
// each unit is compiled through a generated wrapper that
// renames those helpers with a per-unit suffix before
// including the unit's source. The renamed helpers are
// unit-local by construction (static inline), so the rename
// changes no interface.
const STATIC_INLINE_NAMES = [
  'mbedtls_get_unaligned_uint16', 'mbedtls_get_unaligned_uint32',
  'mbedtls_get_unaligned_uint64', 'mbedtls_put_unaligned_uint16',
  'mbedtls_put_unaligned_uint32', 'mbedtls_put_unaligned_uint64',
  'mbedtls_bswap16', 'mbedtls_bswap32', 'mbedtls_bswap64',
  'mbedtls_buffer_offset', 'mbedtls_buffer_offset_const',
  'mbedtls_xor', 'mbedtls_xor_no_simd',
];

function wrapSource(scratch, base) {
  const suffix = base.replace(/[^A-Za-z0-9]/g, '_');
  const wrapper = path.join(scratch, 'library', `wasm_wrap_${suffix}.c`);
  const lines = STATIC_INLINE_NAMES.map(
    (n) => `#define ${n} ${n}_${suffix}`);
  lines.push(`#include "${base}.c"`, '');
  fs.writeFileSync(wrapper, lines.join('\n'));
  return wrapper;
}

function buildUnit(tmp, scratch, accel, { merged, fileName }) {
  const buildDir = path.join(tmp, merged ? 'build-merged' : 'build-portable');
  fs.mkdirSync(buildDir, { recursive: true });
  const sources = MODULES.map((m) => wrapSource(scratch, m));
  // The acceleration dispatcher is compiled into both
  // variants; the v128 sources join it only in the merged
  // one.
  sources.push(wrapSource(scratch, 'tinyc_mbedtls_accel'));
  if (merged) {
    for (const a of accel) {
      if (path.basename(a) === 'tinyc_mbedtls_accel.c') continue;
      sources.push(wrapSource(scratch, path.basename(a, '.c')));
    }
  }
  const args = [
    '-nostdlib', '-shared',
    '-I', path.join(repo, 'wasm-backend', 'include'),
    '-I', path.join(scratch, 'include'),
    '-I', path.join(scratch, 'library'),
    '-I', path.join(repo, 'vendor-tinycc', 'include'),
    '-I', path.join(repo, 'vendor-tinycc', 'win32', 'include'),
    '-DMBEDTLS_CIPHER_MODE_CFB',
    '-DMBEDTLS_CIPHER_MODE_OFB',
    '-DMBEDTLS_CIPHER_MODE_CTR',
    '-DMBEDTLS_TINYC_ACCEL',
  ];
  if (merged) {
    args.push('-DTINYC_ACCEL_HAVE_SIMD',
              '-DMBEDTLS_AES_WASM_SIMD',
              '-DMBEDTLS_SHA256_WASM_SIMD',
              '-DMBEDTLS_SHA512_WASM_SIMD');
  }
  args.push(...sources, '-o', fileName);
  // The envelope registers itself under the -o spelling, so
  // compile from inside the build dir with a bare file name:
  // the unit's registry key is its file name.
  execFileSync(tcc, args, { stdio: 'inherit', cwd: buildDir });
  const text = fs.readFileSync(path.join(buildDir, fileName), 'utf8');
  const meta = JSON.parse(text.slice(text.indexOf(' = ') + 3,
                                     text.lastIndexOf(';')));
  if (typeof meta.body !== 'string' || meta.js !== undefined) {
    console.error(`build-wasm-mbedtls: ${fileName} is not a wasm-kind unit`);
    process.exit(1);
  }
  const exported = new Set(meta.exports.filter((e) => e.kind === 0).map((e) => e.name));
  const missing = REQUIRED_EXPORTS.filter((n) => !exported.has(n));
  if (missing.length) {
    console.error(`build-wasm-mbedtls: ${fileName} is missing exports: ${missing.join(' ')}`);
    process.exit(1);
  }
  return text;
}

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-wasm-mbedtls-'));
try {
  const { scratch, accel } = stageScratch(tmp);
  const variants = [
    { merged: false, fileName: 'libmbedtls.tinyc.js' },
    { merged: true, fileName: 'libmbedtls-simd.tinyc.js' },
  ];
  let drift = false;
  for (const v of variants) {
    const text = buildUnit(tmp, scratch, accel, v);
    const out = path.join(outDir, v.fileName);
    if (checkOnly) {
      const committed = fs.existsSync(out) ? fs.readFileSync(out, 'utf8') : null;
      if (committed !== text) {
        console.error(`build-wasm-mbedtls: committed ${v.fileName} has drifted; ` +
          'regenerate with: node build-wasm-mbedtls.mjs');
        drift = true;
      } else {
        console.log(`build-wasm-mbedtls: committed ${v.fileName} is current`);
      }
    } else {
      fs.writeFileSync(out, text);
      console.log(`build-wasm-mbedtls: wrote ${out} (${text.length} bytes)`);
    }
  }
  if (drift) process.exit(1);
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
