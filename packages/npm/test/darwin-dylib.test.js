'use strict';
/* Unit test for the macOS dual-form extraction (darwin-dylib.js):
 * the Mach-O parsing is exercised against a synthetic dual-form
 * file built in this test (no toolchain needed), plus negative
 * cases. The cross-check against a real toolchain-built dual
 * (NDK clang + ld64.lld) is run separately against the fixture in
 * scratch, not committed. */
const assert = require('node:assert');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');

const {
  findEmbeddedDylibSection,
  isMachODylib,
  extractEmbeddedDylib,
  extractEmbeddedDylibDetailed,
} = require('../darwin-dylib');

const MH_MAGIC_64 = 0xfeedfacf;

/* Build a minimal Mach-O 64-bit executable: a __TEXT segment with
 * one __text section, then a __TINYC segment with one __dylib
 * section whose bytes are the given payload (a fake dylib header
 * + filler). Returns { file, payloadOffset, payload }. */
function buildSyntheticDual(payload) {
  const headerSize = 32;
  const segSize = 72 + 80; // LC_SEGMENT_64 + one section_64
  const payloadOffset = 4096;
  const total = payloadOffset + payload.length;
  const buf = Buffer.alloc(total);

  // mach_header_64: magic, cputype, cpusubtype, filetype, ncmds,
  // sizeofcmds, flags, reserved.
  buf.writeUInt32LE(MH_MAGIC_64, 0);
  buf.writeUInt32LE(0x01000007, 4); // CPU_TYPE_X86_64
  buf.writeUInt32LE(3, 8);
  buf.writeUInt32LE(2, 12); // MH_EXECUTE
  buf.writeUInt32LE(2, 16); // ncmds
  buf.writeUInt32LE(segSize * 2, 20); // sizeofcmds
  buf.writeUInt32LE(0, 24);
  buf.writeUInt32LE(0, 28);

  // LC_SEGMENT_64 __TEXT with one __text section (a segment the
  // parser must skip).
  let off = headerSize;
  buf.writeUInt32LE(0x19, off); // LC_SEGMENT_64
  buf.writeUInt32LE(segSize, off + 4);
  buf.write('__TEXT', off + 8, 'latin1');
  buf.writeUInt32LE(1, off + 64); // nsects
  let sec = off + 72;
  buf.write('__text', sec, 'latin1');
  buf.write('__TEXT', sec + 16, 'latin1');
  buf.writeBigUInt64LE(0x100000000n, sec + 32); // addr
  buf.writeBigUInt64LE(0x10n, sec + 40); // size
  buf.writeUInt32LE(payloadOffset, sec + 48); // offset

  // LC_SEGMENT_64 __TINYC with one __dylib section.
  off += segSize;
  buf.writeUInt32LE(0x19, off);
  buf.writeUInt32LE(segSize, off + 4);
  buf.write('__TINYC', off + 8, 'latin1');
  buf.writeUInt32LE(1, off + 64);
  sec = off + 72;
  buf.write('__dylib', sec, 'latin1');
  buf.write('__TINYC', sec + 16, 'latin1');
  buf.writeBigUInt64LE(0x100000000n + BigInt(payloadOffset), sec + 32);
  buf.writeBigUInt64LE(BigInt(payload.length), sec + 40);
  buf.writeUInt32LE(payloadOffset, sec + 48);

  payload.copy(buf, payloadOffset);
  return { file: buf, payloadOffset, payload };
}

/* A fake dylib payload: a real Mach-O dylib header (magic +
 * MH_DYLIB filetype) followed by filler. */
function fakeDylibPayload(size = 512) {
  const payload = Buffer.alloc(size, 0xab);
  payload.writeUInt32LE(MH_MAGIC_64, 0);
  payload.writeUInt32LE(0x01000007, 4);
  payload.writeUInt32LE(3, 8);
  payload.writeUInt32LE(6, 12); // MH_DYLIB
  return payload;
}

test('findEmbeddedDylibSection locates the section in a synthetic dual', () => {
  const payload = fakeDylibPayload();
  const { file, payloadOffset } = buildSyntheticDual(payload);
  assert.deepStrictEqual(findEmbeddedDylibSection(file), {
    offset: payloadOffset,
    size: payload.length,
  });
});

test('extractEmbeddedDylib writes the exact embedded bytes and reuses the cache', (t) => {
  const payload = fakeDylibPayload();
  const { file } = buildSyntheticDual(payload);
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-r37-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const dualPath = path.join(dir, 'dual');
  fs.writeFileSync(dualPath, file);
  const cacheDir = path.join(dir, 'cache');
  const out = extractEmbeddedDylib(dualPath, cacheDir);
  assert.ok(out, 'extraction returns a path');
  assert.deepStrictEqual(fs.readFileSync(out), payload);
  assert.strictEqual(extractEmbeddedDylib(dualPath, cacheDir), out);
  assert.ok(isMachODylib(fs.readFileSync(out)));
  assert.strictEqual(isMachODylib(file), false);
});

test('negative cases return null / false', () => {
  assert.strictEqual(findEmbeddedDylibSection(Buffer.alloc(0)), null);
  assert.strictEqual(findEmbeddedDylibSection(Buffer.alloc(16)), null);
  // ELF magic.
  const elf = Buffer.alloc(64);
  elf.writeUInt32LE(0x464c457f, 0);
  assert.strictEqual(findEmbeddedDylibSection(elf), null);
  // Mach-O with no __TINYC segment.
  const noTiny = Buffer.alloc(32 + 72);
  noTiny.writeUInt32LE(MH_MAGIC_64, 0);
  noTiny.writeUInt32LE(1, 16);
  noTiny.writeUInt32LE(72, 20);
  noTiny.writeUInt32LE(0x19, 32);
  noTiny.writeUInt32LE(72, 36);
  noTiny.write('__TEXT', 40, 'latin1');
  assert.strictEqual(findEmbeddedDylibSection(noTiny), null);
  // Section offset past the end of the file.
  const payload = fakeDylibPayload();
  const { file } = buildSyntheticDual(payload);
  const truncated = file.subarray(0, 100);
  assert.strictEqual(findEmbeddedDylibSection(truncated), null);
  // A dual whose embedded bytes are not a dylib.
  const bad = buildSyntheticDual(Buffer.alloc(64, 0));
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-r37-'));
  try {
    const dualPath = path.join(dir, 'dual');
    fs.writeFileSync(dualPath, bad.file);
    assert.strictEqual(extractEmbeddedDylib(dualPath, path.join(dir, 'c')), null);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
  assert.strictEqual(extractEmbeddedDylib('/nonexistent/tinyc'), null);
});

test('extractEmbeddedDylibDetailed spells out the outcome and the reason', (t) => {
  const payload = fakeDylibPayload();
  const { file } = buildSyntheticDual(payload);
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-r39-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const dualPath = path.join(dir, 'dual');
  fs.writeFileSync(dualPath, file);
  const cacheDir = path.join(dir, 'cache');
  const first = extractEmbeddedDylibDetailed(dualPath, cacheDir);
  assert.strictEqual(first.extracted, true);
  assert.strictEqual(first.reason, 'extracted');
  assert.ok(first.path);
  assert.deepStrictEqual(fs.readFileSync(first.path), payload);
  const second = extractEmbeddedDylibDetailed(dualPath, cacheDir);
  assert.strictEqual(second.extracted, true);
  assert.strictEqual(second.reason, 'cached');
  assert.strictEqual(second.path, first.path);
  // The plain wrapper agrees with the detailed outcome on every path.
  assert.strictEqual(extractEmbeddedDylib(dualPath, cacheDir), first.path);
  assert.strictEqual(extractEmbeddedDylibDetailed('/nonexistent/tinyc', cacheDir).reason, 'read-failed');
  const elf = Buffer.alloc(64);
  elf.writeUInt32LE(0x464c457f, 0);
  const elfPath = path.join(dir, 'elf');
  fs.writeFileSync(elfPath, elf);
  assert.strictEqual(extractEmbeddedDylibDetailed(elfPath, cacheDir).reason, 'not-a-macho');
  const noTiny = Buffer.alloc(32 + 72);
  noTiny.writeUInt32LE(MH_MAGIC_64, 0);
  noTiny.writeUInt32LE(1, 16);
  noTiny.writeUInt32LE(72, 20);
  noTiny.writeUInt32LE(0x19, 32);
  noTiny.writeUInt32LE(72, 36);
  noTiny.write('__TEXT', 40, 'latin1');
  const noTinyPath = path.join(dir, 'notiny');
  fs.writeFileSync(noTinyPath, noTiny);
  assert.strictEqual(extractEmbeddedDylibDetailed(noTinyPath, cacheDir).reason, 'no-dylib-section');
  const bad = buildSyntheticDual(Buffer.alloc(64, 0));
  const badPath = path.join(dir, 'bad');
  fs.writeFileSync(badPath, bad.file);
  assert.strictEqual(extractEmbeddedDylibDetailed(badPath, cacheDir).reason, 'bad-dylib-magic');
});
