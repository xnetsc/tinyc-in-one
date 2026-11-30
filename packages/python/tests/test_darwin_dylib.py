"""Unit test for the macOS dual-form extraction in tinyc/__init__.py:
the Mach-O parsing is exercised against a synthetic dual-form file
built in this test (no toolchain needed), plus negative cases. The
cross-check against a real toolchain-built dual (NDK clang +
ld64.lld) is run separately against the fixture in scratch, not
committed."""
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import tinyc

MH_MAGIC_64 = 0xfeedfacf


def _fake_dylib_payload(size=512):
    payload = bytearray(b"\xab" * size)
    struct.pack_into("<IIII", payload, 0,
                     MH_MAGIC_64, 0x01000007, 3, 6)  # MH_DYLIB
    return bytes(payload)


def _build_synthetic_dual(payload):
    """Minimal Mach-O 64-bit executable: a __TEXT segment with one
    __text section, then a __TINYC segment with one __dylib section
    whose bytes are the payload. Returns (file_bytes, offset)."""
    header_size = 32
    seg_size = 72 + 80  # LC_SEGMENT_64 + one section_64
    payload_offset = 4096
    buf = bytearray(payload_offset + len(payload))
    struct.pack_into("<IIIIIIII", buf, 0,
                     MH_MAGIC_64, 0x01000007, 3, 2,  # MH_EXECUTE
                     2, seg_size * 2, 0, 0)
    # LC_SEGMENT_64 __TEXT with one __text section (must be skipped).
    off = header_size
    struct.pack_into("<II", buf, off, 0x19, seg_size)
    buf[off + 8:off + 24] = b"__TEXT" + b"\0" * 10
    struct.pack_into("<I", buf, off + 64, 1)  # nsects
    sec = off + 72
    buf[sec:sec + 16] = b"__text" + b"\0" * 10
    buf[sec + 16:sec + 32] = b"__TEXT" + b"\0" * 10
    struct.pack_into("<QQI", buf, sec + 32, 0x100000000, 0x10,
                     payload_offset)
    # LC_SEGMENT_64 __TINYC with one __dylib section.
    off += seg_size
    struct.pack_into("<II", buf, off, 0x19, seg_size)
    buf[off + 8:off + 24] = b"__TINYC" + b"\0" * 9
    struct.pack_into("<I", buf, off + 64, 1)
    sec = off + 72
    buf[sec:sec + 16] = b"__dylib" + b"\0" * 9
    buf[sec + 16:sec + 32] = b"__TINYC" + b"\0" * 9
    struct.pack_into("<QQI", buf, sec + 32,
                     0x100000000 + payload_offset, len(payload),
                     payload_offset)
    buf[payload_offset:payload_offset + len(payload)] = payload
    return bytes(buf), payload_offset


class DarwinDylibTests(unittest.TestCase):
    def test_finds_section_in_synthetic_dual(self):
        payload = _fake_dylib_payload()
        data, offset = _build_synthetic_dual(payload)
        self.assertEqual(
            tinyc._find_embedded_dylib_section(data),
            (offset, len(payload)))

    def test_extracts_exact_bytes_and_reuses_cache(self):
        payload = _fake_dylib_payload()
        data, _ = _build_synthetic_dual(payload)
        with tempfile.TemporaryDirectory() as d:
            dual = os.path.join(d, "dual")
            with open(dual, "wb") as f:
                f.write(data)
            cache = os.path.join(d, "cache")
            out = tinyc._extract_darwin_dylib(dual, cache)
            self.assertIsNotNone(out)
            with open(out, "rb") as f:
                self.assertEqual(f.read(), payload)
            self.assertTrue(tinyc._is_macho_dylib(payload))
            self.assertFalse(tinyc._is_macho_dylib(data))
            self.assertEqual(
                tinyc._extract_darwin_dylib(dual, cache), out)

    def test_negative_cases(self):
        self.assertIsNone(tinyc._find_embedded_dylib_section(b""))
        self.assertIsNone(tinyc._find_embedded_dylib_section(b"\0" * 16))
        elf = bytearray(64)
        struct.pack_into("<I", elf, 0, 0x464c457f)
        self.assertIsNone(tinyc._find_embedded_dylib_section(bytes(elf)))
        # Mach-O with no __TINYC segment.
        no_tiny = bytearray(32 + 72)
        struct.pack_into("<II", no_tiny, 0, MH_MAGIC_64, 0x01000007)
        struct.pack_into("<II", no_tiny, 16, 1, 72)
        struct.pack_into("<II", no_tiny, 32, 0x19, 72)
        no_tiny[40:56] = b"__TEXT" + b"\0" * 10
        self.assertIsNone(
            tinyc._find_embedded_dylib_section(bytes(no_tiny)))
        # Truncated file.
        payload = _fake_dylib_payload()
        data, _ = _build_synthetic_dual(payload)
        self.assertIsNone(
            tinyc._find_embedded_dylib_section(data[:100]))
        # Embedded bytes that are not a dylib.
        bad, _ = _build_synthetic_dual(b"\0" * 64)
        with tempfile.TemporaryDirectory() as d:
            dual = os.path.join(d, "dual")
            with open(dual, "wb") as f:
                f.write(bad)
            self.assertIsNone(
                tinyc._extract_darwin_dylib(
                    dual, os.path.join(d, "c")))
        self.assertIsNone(
            tinyc._extract_darwin_dylib("/nonexistent/tinyc"))

    def test_detailed_spells_out_outcome_and_reason(self):
        payload = _fake_dylib_payload()
        data, _ = _build_synthetic_dual(payload)
        with tempfile.TemporaryDirectory() as d:
            dual = os.path.join(d, "dual")
            with open(dual, "wb") as f:
                f.write(data)
            cache = os.path.join(d, "cache")
            path, ok, reason = tinyc._extract_darwin_dylib_detailed(
                dual, cache)
            self.assertTrue(ok)
            self.assertEqual(reason, "extracted")
            self.assertIsNotNone(path)
            with open(path, "rb") as f:
                self.assertEqual(f.read(), payload)
            path2, ok2, reason2 = tinyc._extract_darwin_dylib_detailed(
                dual, cache)
            self.assertTrue(ok2)
            self.assertEqual(reason2, "cached")
            self.assertEqual(path2, path)
            # The plain wrapper agrees with the detailed outcome.
            self.assertEqual(
                tinyc._extract_darwin_dylib(dual, cache), path)
            self.assertEqual(
                tinyc._extract_darwin_dylib_detailed(
                    "/nonexistent/tinyc", cache)[2], "read-failed")
            elf_path = os.path.join(d, "elf")
            with open(elf_path, "wb") as f:
                f.write(struct.pack("<I", 0x464c457f) + b"\0" * 60)
            self.assertEqual(
                tinyc._extract_darwin_dylib_detailed(
                    elf_path, cache)[2], "not-a-macho")
            no_tiny = bytearray(32 + 72)
            struct.pack_into("<II", no_tiny, 0,
                             MH_MAGIC_64, 0x01000007)
            struct.pack_into("<II", no_tiny, 16, 1, 72)
            struct.pack_into("<II", no_tiny, 32, 0x19, 72)
            no_tiny[40:56] = b"__TEXT" + b"\0" * 10
            no_tiny_path = os.path.join(d, "notiny")
            with open(no_tiny_path, "wb") as f:
                f.write(bytes(no_tiny))
            self.assertEqual(
                tinyc._extract_darwin_dylib_detailed(
                    no_tiny_path, cache)[2], "no-dylib-section")
            bad, _ = _build_synthetic_dual(b"\0" * 64)
            bad_path = os.path.join(d, "bad")
            with open(bad_path, "wb") as f:
                f.write(bad)
            self.assertEqual(
                tinyc._extract_darwin_dylib_detailed(
                    bad_path, cache)[2], "bad-dylib-magic")


if __name__ == "__main__":
    unittest.main()
