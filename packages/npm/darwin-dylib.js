'use strict';
/* macOS dual-form extraction.
 *
 * The language packages must not dlopen the dual-form file itself.
 * dyld loads the Mach-O executable and most of its exports resolve,
 * but tcc_run_mode does not resolve through dlsym even though
 * dyld_info lists _tcc_run_mode in the executable's export trie
 * (CI runs 46448380892 and 46469456373: koffi could not find it
 * while tcc_new, tcc_compile_string and tcc_relocate resolved from
 * the same handle). The same holds for the tinyc_image_* symbols,
 * which like tcc_run_mode have no internal caller. So on macOS the
 * loadable image is the library form the dual-form file carries as
 * its (__TINYC,__dylib) section: extract those bytes to a cache file
 * and load that real dylib instead, exactly as the macOS bundle's
 * extract_dylib glue and its C/Python host tests do. Any failure
 * here returns null and the caller falls back to the dual file
 * itself, so this cannot break the symbols that resolve today.
 *
 * Layout (mach-o/loader.h): mach_header_64 (32 bytes), then load
 * commands; a LC_SEGMENT_64 (72 bytes) carries its section_64 array
 * (80 bytes each) right after it; section_64 has size at +40 and
 * file offset at +48. Only the 64-bit little-endian form is read:
 * every macOS host tinyc ships is one.
 */
const crypto = require('crypto');
const fs = require('fs');
const os = require('os');
const path = require('path');

const MH_MAGIC_64 = 0xfeedfacf;
const MH_DYLIB = 0x6;
const LC_SEGMENT_64 = 0x19;

/* Locate the (__TINYC,__dylib) section of a 64-bit Mach-O file:
 * { offset, size } in file bytes, or null when the file is not a
 * Mach-O executable carrying the embedded dylib. */
function findEmbeddedDylibSection(buf) {
  if (!Buffer.isBuffer(buf) || buf.length < 32) return null;
  if (buf.readUInt32LE(0) !== MH_MAGIC_64) return null;
  const ncmds = buf.readUInt32LE(16);
  let off = 32;
  for (let i = 0; i < ncmds; i++) {
    if (off + 8 > buf.length) return null;
    const cmd = buf.readUInt32LE(off);
    const cmdsize = buf.readUInt32LE(off + 4);
    if (cmdsize < 8 || off + cmdsize > buf.length) return null;
    if (cmd === LC_SEGMENT_64) {
      const segname = buf.toString('latin1', off + 8, off + 24).replace(/\0.*$/, '');
      const nsects = buf.readUInt32LE(off + 64);
      let sec = off + 72;
      for (let j = 0; j < nsects; j++) {
        if (sec + 80 > buf.length) return null;
        const sectname = buf.toString('latin1', sec, sec + 16).replace(/\0.*$/, '');
        if (segname === '__TINYC' && sectname === '__dylib') {
          const size = Number(buf.readBigUInt64LE(sec + 40));
          const offset = buf.readUInt32LE(sec + 48);
          if (size === 0 || offset + size > buf.length) return null;
          return { offset, size };
        }
        sec += 80;
      }
    }
    off += cmdsize;
  }
  return null;
}

/* Whether a byte range is a 64-bit Mach-O dylib (magic + filetype). */
function isMachODylib(buf) {
  if (!Buffer.isBuffer(buf) || buf.length < 32) return false;
  return buf.readUInt32LE(0) === MH_MAGIC_64 && buf.readUInt32LE(12) === MH_DYLIB;
}

function defaultCacheDir() {
  return path.join(os.tmpdir(), 'tinyc-dylib');
}

/* Extract the embedded dylib of a dual-form file to a cache file
 * named by the dual file's content hash, and return its path; null
 * on any failure (not a dual-form file, unreadable, unwritable
 * cache). The write is atomic (temp file + rename) and an already
 * extracted file of the right size is reused. */
function extractEmbeddedDylib(dualPath, cacheDir = defaultCacheDir()) {
  return extractEmbeddedDylibDetailed(dualPath, cacheDir).path;
}

/* Same extraction, with the outcome spelled out: { path, extracted,
 * reason }. path is the cache file when extracted is true, null
 * otherwise; reason is one of 'extracted', 'cached', 'read-failed',
 * 'not-a-macho', 'no-dylib-section', 'bad-dylib-magic',
 * 'cache-write-failed'. extractEmbeddedDylib above is this function
 * with the reason discarded, so the two can never disagree. The
 * caller prints the reason only when TINYC_DARWIN_DEBUG is set, so
 * normal output stays clean while a failing CI run can say whether
 * the consumer loaded the extracted dylib or fell back to the dual
 * file itself - and why. */
function extractEmbeddedDylibDetailed(dualPath, cacheDir = defaultCacheDir()) {
  let buf;
  try {
    buf = fs.readFileSync(dualPath);
  } catch {
    return { path: null, extracted: false, reason: 'read-failed' };
  }
  if (!Buffer.isBuffer(buf) || buf.length < 32
      || buf.readUInt32LE(0) !== MH_MAGIC_64) {
    return { path: null, extracted: false, reason: 'not-a-macho' };
  }
  const sect = findEmbeddedDylibSection(buf);
  if (!sect) {
    return { path: null, extracted: false, reason: 'no-dylib-section' };
  }
  const dylib = buf.subarray(sect.offset, sect.offset + sect.size);
  if (!isMachODylib(dylib)) {
    return { path: null, extracted: false, reason: 'bad-dylib-magic' };
  }
  const hash = crypto.createHash('sha256').update(buf).digest('hex').slice(0, 16);
  const outPath = path.join(cacheDir, `libtinyc-${hash}.dylib`);
  try {
    if (fs.existsSync(outPath) && fs.statSync(outPath).size === sect.size) {
      return { path: outPath, extracted: true, reason: 'cached' };
    }
    fs.mkdirSync(cacheDir, { recursive: true });
    const tmp = `${outPath}.tmp-${process.pid}`;
    fs.writeFileSync(tmp, dylib, { mode: 0o755 });
    fs.renameSync(tmp, outPath);
  } catch {
    return { path: null, extracted: false, reason: 'cache-write-failed' };
  }
  return { path: outPath, extracted: true, reason: 'extracted' };
}

module.exports = { findEmbeddedDylibSection, isMachODylib, extractEmbeddedDylib, extractEmbeddedDylibDetailed };
