#!/usr/bin/env node
/*
 * Generate the wasm32 sysroot's mbedTLS archives:
 * sysroot-lib/wasm32-wasi/libmbedcrypto.a, libmbedx509.a and
 * libmbedtls.a.
 *
 * The archives are the vendored mbedTLS library compiled by
 * the wasm32 compiler into true static archives, at the same
 * shipping scope as the native packages: the crypto, x509 and
 * TLS module groups of tools/build_default_libs.sh, one
 * archive per group, with the same configuration
 * (wasm-backend/include/mbedtls/mbedtls_config.h is the family
 * configuration with the wasm platform hooks noted in its
 * header). The guest links them with the native -l spellings:
 * -lmbedtls, -lmbedx509, -lmbedcrypto. The TLS archive's
 * __.tinyc_deps member declares mbedx509 and mbedcrypto, and
 * the x509 archive's declares mbedcrypto, so a partial
 * spelling still closes over the groups below it.
 *
 * Three library sources differ from the native groups, each
 * because the wasm platform supplies the facility differently:
 * net_sockets.c is replaced by libs-config/wasm32/
 * net_sockets_wasm.c (the guest has no BSD sockets; the net
 * API runs on the host transport shim's WebSocket stream);
 * entropy collection goes through the hardware-poll hook in
 * libs-config/wasm32/tinyc_mbedtls_entropy.c (the WASI
 * random_get import, served by the host CSPRNG); and the
 * platform time hooks live in libs-config/wasm32/
 * tinyc_mbedtls_time.c (no calendar conversion or
 * clock_gettime in the wasm C library). A fourth wasm source,
 * tinyc_mbedtls_rt.c, carries the compiler's 64-bit division
 * and shift helpers inside the crypto archive, as the curl
 * archive's compatibility source does. The library sources
 * are copied to a scratch tree, every libs-config/patches/
 * mbedtls-*.patch is applied with tools/apply_patch.py, and
 * the wasm sources in libs-config/wasm32/ are copied into the
 * scratch library directory, the same staging the bundled
 * native builds use.
 *
 * The archives carry the merged acceleration form: the v128
 * implementations in libs-config/wasm32/ are compiled
 * alongside the portable code in the crypto archive, and the
 * dispatch points in libs-config/patches/
 * mbedtls-wasm-simd.patch route each block operation through
 * the bundled dispatcher (libs-config/wasm32/
 * tinyc_mbedtls_accel.c, compiled under MBEDTLS_TINYC_ACCEL),
 * which takes the v128 side unless the guest pinned the
 * portable side with tinyc_mbedtls_set_accel()
 * (wasm-backend/include/tinyc_mbedtls_accel.h) - the library-
 * internal dispatch the native builds perform by CPU probe,
 * with the mode setter's four settings and error codes
 * unchanged. There is no second, portable-only archive set:
 * the wasm32 instruction set baseline carries v128, and the
 * dispatcher's portable side is compiled into the same
 * objects.
 *
 * The outputs are committed files; this script is run by hand
 * after a library or backend change, not by the sysroot
 * envelope build. The compiler is taken from
 * $TINYC_WASM32_TCC when set, else the backend's build tree.
 *
 * Usage: node build-wasm-mbedtls.mjs [--check]
 *   --check: verify the committed archives match fresh builds
 *   without writing (exit 1 on drift).
 */
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  archiveSymbols, checkCurrent, commitOutput, compileObjects,
  writeArchive,
} from './build-wasm-static.mjs';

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

// The three module groups of the native build
// (tools/build_default_libs.sh), verbatim except for the
// entries named in the header: net_sockets is replaced by the
// wasm net module below, and the native instruction-set
// sources (mbedtls_*_x86_simd / mbedtls_*_neon_simd) have no
// wasm form — the v128 sources in libs-config/wasm32/ take
// their place in the crypto group.
const CRYPTO_MODULES = [
  'aes', 'aesni', 'aesce', 'aria', 'asn1parse', 'asn1write', 'base64',
  'bignum', 'bignum_core', 'bignum_mod', 'bignum_mod_raw', 'block_cipher',
  'camellia', 'ccm', 'chacha20', 'chachapoly', 'cipher', 'cipher_wrap',
  'constant_time', 'cmac', 'ctr_drbg', 'des', 'dhm', 'ecdh', 'ecdsa',
  'ecjpake', 'ecp', 'ecp_curves', 'ecp_curves_new', 'entropy',
  'entropy_poll', 'error', 'gcm', 'hkdf', 'hmac_drbg', 'lmots', 'lms',
  'md', 'md5', 'memory_buffer_alloc', 'nist_kw', 'oid', 'padlock', 'pem',
  'pk', 'pk_ecc', 'pk_wrap', 'pkcs12', 'pkcs5', 'pkparse', 'pkwrite',
  'platform', 'platform_util', 'poly1305', 'psa_crypto', 'psa_crypto_asym',
  'psa_crypto_sym', 'psa_crypto_pake_api', 'psa_crypto_key_extra',
  'psa_crypto_aead',
  'psa_crypto_cipher', 'psa_crypto_client',
  'psa_crypto_driver_wrappers_no_static', 'psa_crypto_ecp',
  'psa_crypto_ffdh', 'psa_crypto_hash', 'psa_crypto_mac',
  'psa_crypto_pake', 'psa_crypto_rsa', 'psa_crypto_se',
  'psa_crypto_slot_management', 'psa_crypto_storage', 'psa_its_file',
  'psa_util', 'ripemd160', 'rsa', 'rsa_alt_helpers', 'sha1', 'sha256',
  'sha512', 'sha3', 'threading', 'timing', 'version', 'version_features',
];
const X509_MODULES = [
  'pkcs7', 'x509', 'x509_create', 'x509_crl', 'x509_crt', 'x509_csr',
  'x509write', 'x509write_crt', 'x509write_csr',
];
const TLS_MODULES = [
  'debug', 'mps_reader', 'mps_trace', 'ssl_cache', 'ssl_ciphersuites',
  'ssl_client', 'ssl_cookie', 'ssl_debug_helpers_generated', 'ssl_msg',
  'ssl_ticket', 'ssl_tls', 'ssl_tls12_client', 'ssl_tls12_server',
  'ssl_tls13_keys', 'ssl_tls13_server', 'ssl_tls13_client',
  'ssl_tls13_generic',
];
// Wasm sources compiled with the library: the acceleration
// dispatcher, the entropy and time platform hooks, the
// compiler runtime helpers and the net module. All but the
// net module belong to the crypto archive (the net module
// defines the mbedtls_net_* surface, the TLS group's in the
// native grouping); the v128 implementations join the crypto
// archive alongside the portable code.
const WASM_CRYPTO = [
  'tinyc_mbedtls_accel', 'tinyc_mbedtls_entropy', 'tinyc_mbedtls_time',
  'tinyc_mbedtls_rt',
];
const WASM_TLS = ['net_sockets_wasm'];
const WASM_SIMD = [
  'mbedtls_aes_wasm_simd', 'mbedtls_sha256_wasm_simd',
  'mbedtls_sha512_wasm_simd',
];

const REQUIRED_EXPORTS = [
  // digests and the MD layer
  'mbedtls_sha1', 'mbedtls_sha256', 'mbedtls_sha512', 'mbedtls_sha3',
  'mbedtls_md5', 'mbedtls_ripemd160',
  'mbedtls_md_init', 'mbedtls_md_setup', 'mbedtls_md_starts',
  'mbedtls_md_update', 'mbedtls_md_finish', 'mbedtls_md', 'mbedtls_md_hmac',
  'mbedtls_md_info_from_type', 'mbedtls_md_info_from_string',
  // symmetric crypto
  'mbedtls_aes_init', 'mbedtls_aes_setkey_enc', 'mbedtls_aes_crypt_ecb',
  'mbedtls_aes_crypt_cbc', 'mbedtls_aes_crypt_ctr', 'mbedtls_aes_crypt_xts',
  'mbedtls_cipher_init', 'mbedtls_cipher_setup', 'mbedtls_cipher_crypt',
  'mbedtls_cipher_info_from_type', 'mbedtls_gcm_init', 'mbedtls_gcm_crypt_and_tag',
  'mbedtls_ccm_init', 'mbedtls_chacha20_init', 'mbedtls_chachapoly_init',
  'mbedtls_des_init', 'mbedtls_camellia_init', 'mbedtls_aria_init',
  'mbedtls_cipher_cmac', 'mbedtls_poly1305_mac', 'mbedtls_nist_kw_wrap',
  // random and entropy
  'mbedtls_entropy_init', 'mbedtls_entropy_func', 'mbedtls_entropy_add_source',
  'mbedtls_ctr_drbg_init', 'mbedtls_ctr_drbg_seed', 'mbedtls_ctr_drbg_random',
  'mbedtls_hmac_drbg_init', 'mbedtls_hmac_drbg_seed_buf',
  'mbedtls_hardware_poll',
  // public-key crypto
  'mbedtls_mpi_init', 'mbedtls_mpi_read_string', 'mbedtls_mpi_write_string',
  'mbedtls_rsa_init', 'mbedtls_rsa_gen_key', 'mbedtls_rsa_pkcs1_sign',
  'mbedtls_rsa_pkcs1_verify', 'mbedtls_rsa_rsassa_pss_sign',
  'mbedtls_ecp_group_init', 'mbedtls_ecp_point_init',
  'mbedtls_ecp_gen_keypair', 'mbedtls_ecdsa_sign',
  'mbedtls_ecdsa_verify', 'mbedtls_ecdh_compute_shared',
  'mbedtls_dhm_init', 'mbedtls_ecjpake_init', 'mbedtls_lms_public_init',
  'mbedtls_pk_init', 'mbedtls_pk_parse_key', 'mbedtls_pk_parse_public_key',
  'mbedtls_pk_sign', 'mbedtls_pk_verify', 'mbedtls_pk_write_key_der',
  'mbedtls_pk_write_pubkey_der',
  // ASN.1, PEM, OID, misc utilities
  'mbedtls_asn1_write_len', 'mbedtls_asn1_get_tag', 'mbedtls_pem_read_buffer',
  'mbedtls_pem_write_buffer', 'mbedtls_oid_get_oid_by_md',
  'mbedtls_base64_encode', 'mbedtls_base64_decode',
  'mbedtls_hkdf', 'mbedtls_pkcs5_pbkdf2_hmac', 'mbedtls_pkcs12_pbe',
  'mbedtls_strerror', 'mbedtls_version_get_string_full',
  'mbedtls_platform_gmtime_r', 'mbedtls_ms_time',
  'mbedtls_timing_get_timer',
  // PSA crypto
  'psa_crypto_init', 'psa_generate_random', 'psa_hash_compute',
  'psa_mac_compute', 'psa_cipher_encrypt', 'psa_sign_message',
  'psa_import_key', 'psa_export_key', 'psa_destroy_key',
  // x509
  'mbedtls_x509_crt_init', 'mbedtls_x509_crt_parse',
  'mbedtls_x509_crt_parse_file', 'mbedtls_x509_crt_verify',
  'mbedtls_x509_crt_verify_with_profile', 'mbedtls_x509_crt_free',
  'mbedtls_x509_crl_init', 'mbedtls_x509_crl_parse',
  'mbedtls_x509_csr_init', 'mbedtls_x509_csr_parse',
  'mbedtls_x509write_crt_init', 'mbedtls_x509write_crt_pem',
  'mbedtls_x509write_csr_init', 'mbedtls_x509write_csr_pem',
  'mbedtls_pkcs7_init', 'mbedtls_pkcs7_parse_der',
  // TLS
  'mbedtls_ssl_init', 'mbedtls_ssl_setup', 'mbedtls_ssl_free',
  'mbedtls_ssl_config_init', 'mbedtls_ssl_config_defaults',
  'mbedtls_ssl_config_free', 'mbedtls_ssl_conf_rng',
  'mbedtls_ssl_conf_authmode', 'mbedtls_ssl_conf_ca_chain',
  'mbedtls_ssl_conf_own_cert', 'mbedtls_ssl_conf_dbg',
  'mbedtls_ssl_set_bio', 'mbedtls_ssl_set_hostname',
  'mbedtls_ssl_handshake', 'mbedtls_ssl_handshake_step',
  'mbedtls_ssl_read', 'mbedtls_ssl_write', 'mbedtls_ssl_close_notify',
  'mbedtls_ssl_get_verify_result', 'mbedtls_ssl_get_ciphersuite',
  'mbedtls_ssl_get_session', 'mbedtls_ssl_set_session',
  'mbedtls_ssl_session_init', 'mbedtls_ssl_session_free',
  'mbedtls_ssl_cache_init', 'mbedtls_ssl_cookie_init',
  'mbedtls_ssl_ticket_parse', 'mbedtls_debug_print_buf',
  // net
  'mbedtls_net_init', 'mbedtls_net_connect', 'mbedtls_net_bind',
  'mbedtls_net_accept', 'mbedtls_net_poll', 'mbedtls_net_set_block',
  'mbedtls_net_set_nonblock', 'mbedtls_net_send', 'mbedtls_net_recv',
  'mbedtls_net_recv_timeout', 'mbedtls_net_close', 'mbedtls_net_free',
  'mbedtls_net_usleep',
  // acceleration selection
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
  const wasmDir = path.join(repo, 'libs-config', 'wasm32');
  for (const name of fs.readdirSync(wasmDir).sort()) {
    if (!name.endsWith('.c')) continue;
    fs.copyFileSync(path.join(wasmDir, name),
                    path.join(scratch, 'library', name));
  }
  // Split psa_crypto.c into a core file plus per-family
  // satellites (the same transform the native build runs) so
  // the crypto archive's extraction granularity follows the
  // PSA call families instead of the single translation unit.
  execFileSync('node',
    [path.join(repo, 'tools', 'split-psa-crypto.mjs'),
     path.join(scratch, 'library', 'psa_crypto.c')],
    { stdio: 'inherit' });
  return scratch;
}

function buildArchives(tmp, scratch) {
  const lib = (base) => path.join(scratch, 'library', `${base}.c`);
  const args = [
    '-nostdlib',
    '-I', path.join(repo, 'wasm-backend', 'include'),
    '-I', path.join(scratch, 'include'),
    '-I', path.join(scratch, 'library'),
    '-I', path.join(repo, 'vendor-tinycc', 'include'),
    '-I', path.join(repo, 'vendor-tinycc', 'win32', 'include'),
    // The native build's compile-line switch: bignum division
    // uses the portable limb algorithm instead of a double-
    // width division helper the sysroot does not provide.
    '-DMBEDTLS_NO_UDBL_DIVISION',
    // timing.c reads the wall clock through gettimeofday,
    // which the wasm C library does not supply; the call is
    // renamed to the build's own implementation in
    // tinyc_mbedtls_time.c so no libc name enters the archive.
    '-Dgettimeofday=tinyc_mbedtls_gettimeofday',
    // The wasm C library supplies no inet_pton either (the
    // sysroot's <arpa/inet.h> notes the bundled libraries
    // carry their own); this switch selects the software
    // inet_pton x509_crt.c itself carries for platforms
    // without a linkable one.
    '-DMBEDTLS_TEST_SW_INET_PTON',
    '-DMBEDTLS_TINYC_ACCEL',
    // The merged acceleration form: the v128 implementations
    // are compiled in and the dispatcher routes to them,
    // falling back to the portable side inside the library.
    '-DTINYC_ACCEL_HAVE_SIMD',
    '-DMBEDTLS_AES_WASM_SIMD',
    '-DMBEDTLS_SHA256_WASM_SIMD',
    '-DMBEDTLS_SHA512_WASM_SIMD',
  ];
  const groups = [
    { archive: 'libmbedcrypto.a', deps: null,
      modules: [...CRYPTO_MODULES, ...WASM_CRYPTO, ...WASM_SIMD] },
    { archive: 'libmbedx509.a', deps: ['mbedcrypto'],
      modules: [...X509_MODULES] },
    { archive: 'libmbedtls.a', deps: ['mbedx509', 'mbedcrypto'],
      modules: [...TLS_MODULES, ...WASM_TLS] },
  ];
  const built = [];
  for (const g of groups) {
    const objs = compileObjects(tcc, path.join(tmp, `build-${g.archive}`),
                                g.modules.map(lib), args);
    const out = path.join(tmp, g.archive);
    writeArchive(tcc, out, objs, g.deps);
    built.push(out);
  }
  // The required surface is the union of the three archives,
  // as it was the union unit's export list before.
  const all = new Set();
  for (const out of built)
    for (const sym of archiveSymbols(out)) all.add(sym);
  const missing = REQUIRED_EXPORTS.filter((n) => !all.has(n));
  if (missing.length) {
    console.error('build-wasm-mbedtls: the archives are missing ' +
      `exports: ${missing.join(' ')}`);
    process.exit(1);
  }
  return built;
}

// The scratch tree's path is fixed, not randomized: the
// library's self-test code carries __FILE__ strings, which the
// compiler takes from the source paths it is given — a random
// scratch suffix would make every build differ from the last
// and the --check below could never pass.
const tmp = path.join(os.tmpdir(), 'tinyc-wasm-mbedtls');
fs.rmSync(tmp, { recursive: true, force: true });
fs.mkdirSync(tmp, { recursive: true });
try {
  const scratch = stageScratch(tmp);
  const built = buildArchives(tmp, scratch);
  let drift = false;
  for (const fresh of built) {
    const out = path.join(outDir, path.basename(fresh));
    if (checkOnly) {
      if (!checkCurrent('build-wasm-mbedtls', out, fresh)) drift = true;
    } else {
      commitOutput(out, fresh);
    }
  }
  if (drift) process.exit(1);
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
