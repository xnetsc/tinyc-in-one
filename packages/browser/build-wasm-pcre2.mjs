#!/usr/bin/env node
/*
 * Generate the wasm32 sysroot's PCRE2 unit:
 * sysroot-lib/wasm32-wasi/libpcre2.tinyc.js.
 *
 * The unit is the vendored PCRE2 library (8-bit code units)
 * compiled by the wasm32 compiler as a shared (dylink side)
 * module — the C form of the regex surface the js-kind unit
 * from libsrc/libpcre2.js used to supply. The library sources
 * are copied to a scratch tree and compiled there; the
 * vendored tree is never written.
 *
 * The module set is the one the bundled native build uses
 * (tools/build_default_libs.sh, build_pcre2): the 27 library
 * modules plus the pre-generated character tables in
 * libs-config/pcre2_chartables.c. pcre2posix is a separate
 * native archive and is not part of this unit.
 *
 * Before compiling, split-pcre2-match.mjs rewrites the staged
 * copy of pcre2_match.c: the matcher interpreter (a single
 * ~6,200-line function) becomes a small core plus per-family
 * handler functions, so the side module contains no function
 * anywhere near the size that makes V8's TurboFan tier-up
 * allocate without bound. The rewrite is structural only (the
 * interpreter's statements move verbatim; control transfers
 * become action codes between the core and the handlers) and
 * the script aborts the build if the sources no longer match
 * the shape it checks for. The native build compiles the
 * vendored sources as they are and does not run the split.
 *
 * Configuration follows the native bundled build: the sources
 * are compiled with HAVE_CONFIG_H and
 * PCRE2_CODE_UNIT_WIDTH=8 against the family config.h staged
 * into the scratch tree. There is no wasm32 family directory
 * under libs-config; the staged config.h is the linux-gnu
 * family's, whose values are the upstream defaults for a
 * Unicode, non-JIT, 8-bit build (SUPPORT_UNICODE set,
 * SUPPORT_JIT unset, LINK_SIZE 2, NEWLINE_DEFAULT 2/LF).
 * Its HAVE_* macros name headers the library includes only
 * where the code asks for them; the wasm32 include tree
 * carries the ones the library actually reaches in this
 * configuration. The public header is the shipped wasm32 one:
 * the include order puts wasm-backend/include first, so its
 * pcre2.h (which defaults the code unit width to 8) is what
 * both the library and guests see.
 *
 * The output is a committed file; this script is run by hand
 * after a library or backend change, not by the sysroot
 * envelope build. The compiler is taken from
 * $TINYC_WASM32_TCC when set, else the backend's build tree.
 *
 * Usage: node build-wasm-pcre2.mjs [--check]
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
  console.error(`build-wasm-pcre2: wasm32-tcc not found at ${tcc}; ` +
    'run wasm-backend/build.sh first');
  process.exit(2);
}

// The build_pcre2 module list from tools/build_default_libs.sh.
const MODULES = [
  'pcre2_auto_possess', 'pcre2_chkdint', 'pcre2_compile',
  'pcre2_compile_class', 'pcre2_config', 'pcre2_context',
  'pcre2_convert', 'pcre2_dfa_match', 'pcre2_error',
  'pcre2_extuni', 'pcre2_find_bracket', 'pcre2_jit_compile',
  'pcre2_maketables', 'pcre2_match', 'pcre2_match_data',
  'pcre2_newline', 'pcre2_ord2utf', 'pcre2_pattern_info',
  'pcre2_script_run', 'pcre2_serialize', 'pcre2_string_utils',
  'pcre2_study', 'pcre2_substitute', 'pcre2_substring',
  'pcre2_tables', 'pcre2_ucd', 'pcre2_valid_utf', 'pcre2_xclass',
];

// The function surface the js-kind unit exported; the C unit
// must carry every one of these names.
const REQUIRED_EXPORTS = [
  'pcre2_compile_8', 'pcre2_code_free_8', 'pcre2_match_8',
  'pcre2_match_data_create_from_pattern_8',
  'pcre2_match_data_create_8', 'pcre2_match_data_free_8',
  'pcre2_get_ovector_pointer_8', 'pcre2_get_ovector_count_8',
  'pcre2_substring_get_bynumber_8', 'pcre2_substring_get_byname_8',
  'pcre2_substring_free_8', 'pcre2_get_error_message_8',
  'pcre2_pattern_info_8',
];

function stageScratch(tmp) {
  const scratch = path.join(tmp, 'pcre2-src');
  fs.cpSync(path.join(repo, 'vendor-pcre2', 'src'), scratch,
            { recursive: true });
  fs.copyFileSync(path.join(repo, 'libs-config', 'pcre2_chartables.c'),
                  path.join(scratch, 'pcre2_chartables.c'));
  fs.copyFileSync(path.join(repo, 'libs-config', 'linux-gnu', 'pcre2', 'config.h'),
                  path.join(scratch, 'config.h'));
  return scratch;
}

// Split the staged matcher interpreter (see the header
// comment). Runs on the scratch copy only.
function splitMatch(scratch) {
  execFileSync(process.execPath,
    [path.join(here, 'split-pcre2-match.mjs'), path.join(scratch, 'pcre2_match.c')],
    { stdio: 'inherit' });
}

function buildUnit(tmp, scratch) {
  const buildDir = path.join(tmp, 'build');
  fs.mkdirSync(buildDir, { recursive: true });
  const fileName = 'libpcre2.tinyc.js';
  const sources = MODULES.map((m) => path.join(scratch, `${m}.c`));
  sources.push(path.join(scratch, 'pcre2_chartables.c'));
  const args = [
    '-nostdlib', '-shared',
    '-I', path.join(repo, 'wasm-backend', 'include'),
    '-I', scratch,
    '-I', path.join(repo, 'vendor-tinycc', 'include'),
    '-I', path.join(repo, 'vendor-tinycc', 'win32', 'include'),
    '-DHAVE_CONFIG_H',
    '-DPCRE2_CODE_UNIT_WIDTH=8',
    ...sources, '-o', fileName,
  ];
  // The envelope registers itself under the -o spelling, so
  // compile from inside the build dir with a bare file name:
  // the unit's registry key is its file name.
  execFileSync(tcc, args, { stdio: 'inherit', cwd: buildDir });
  const text = fs.readFileSync(path.join(buildDir, fileName), 'utf8');
  const meta = JSON.parse(text.slice(text.indexOf(' = ') + 3,
                                     text.lastIndexOf(';')));
  if (typeof meta.body !== 'string' || meta.js !== undefined) {
    console.error(`build-wasm-pcre2: ${fileName} is not a wasm-kind unit`);
    process.exit(1);
  }
  const exported = new Set(meta.exports.filter((e) => e.kind === 0).map((e) => e.name));
  const missing = REQUIRED_EXPORTS.filter((n) => !exported.has(n));
  if (missing.length) {
    console.error(`build-wasm-pcre2: ${fileName} is missing exports: ${missing.join(' ')}`);
    process.exit(1);
  }
  return text;
}

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-wasm-pcre2-'));
try {
  const scratch = stageScratch(tmp);
  splitMatch(scratch);
  const text = buildUnit(tmp, scratch);
  const out = path.join(outDir, 'libpcre2.tinyc.js');
  if (checkOnly) {
    const committed = fs.existsSync(out) ? fs.readFileSync(out, 'utf8') : null;
    if (committed !== text) {
      console.error('build-wasm-pcre2: committed libpcre2.tinyc.js has drifted; ' +
        'regenerate with: node build-wasm-pcre2.mjs');
      process.exit(1);
    }
    console.log('build-wasm-pcre2: committed libpcre2.tinyc.js is current');
  } else {
    fs.writeFileSync(out, text);
    console.log(`build-wasm-pcre2: wrote ${out} (${text.length} bytes)`);
  }
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
