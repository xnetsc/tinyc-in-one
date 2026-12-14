#!/usr/bin/env python3
"""Structural verification of a disk image built by the
packaged deployment surface (tests/tools-package leg (a)/(b)).

Checks, from the image bytes alone:
  - protective MBR (0x55AA, one 0xEE entry);
  - GPT header and partition table parse;
  - an EFI system partition exists;
  - inside its FAT volume: EFI/BOOT/<stub name> is
    byte-identical to the stub file, payload.bin to the
    payload file, and svcimg.bin (when expected) to the
    service image file.

usage: verify_image.py <image> <stub-name> <stub-file>
       <payload-file> [svcimg-file]
Exits 0 and prints one ok line per check; exits 1 naming
the first failed check.
"""
import hashlib
import struct
import sys

ESP_TYPE = bytes.fromhex("28732ac11ff8d211ba4b00a0c93ec93b")


def fail(msg):
    print("verify_image: FAIL: " + msg)
    sys.exit(1)


def sha256(b):
    return hashlib.sha256(b).hexdigest()


class Fat:
    def __init__(self, img, off):
        self.img = img
        bs = img[off:off + 512]
        if bs[510:512] != b"\x55\xaa":
            fail("ESP boot sector has no 0x55AA signature")
        self.bps = struct.unpack_from("<H", bs, 11)[0]
        self.spc = bs[13]
        self.reserved = struct.unpack_from("<H", bs, 14)[0]
        self.nfats = bs[16]
        self.root_entries = struct.unpack_from("<H", bs, 17)[0]
        self.fat_size = struct.unpack_from("<H", bs, 22)[0]
        if self.fat_size == 0:
            self.fat_size = struct.unpack_from("<I", bs, 36)[0]
        total16 = struct.unpack_from("<H", bs, 19)[0]
        total32 = struct.unpack_from("<I", bs, 32)[0]
        self.total = total16 or total32
        self.base = off
        self.fat_off = off + self.reserved * self.bps
        self.root_off = self.fat_off + \
            self.nfats * self.fat_size * self.bps
        self.root_bytes = self.root_entries * 32
        self.data_off = self.root_off + self.root_bytes
        if self.root_entries == 0:      # FAT32: root is a cluster
            self.root_cluster = struct.unpack_from("<I", bs, 44)[0]
            self.data_off = self.root_off
        data_secs = self.total - (self.data_off - off) // self.bps
        self.clusters = data_secs // self.spc
        self.fat32 = self.clusters >= 65525
        self.eoc = 0x0FFFFFF8 if self.fat32 else 0xFFF8

    def fat_entry(self, cluster):
        if self.fat32:
            v = struct.unpack_from(
                "<I", self.img, self.fat_off + cluster * 4)[0]
            return v & 0x0FFFFFFF
        v = struct.unpack_from(
            "<H", self.img, self.fat_off + cluster * 2)[0]
        return v

    def cluster_bytes(self, cluster):
        off = self.data_off + (cluster - 2) * self.spc * self.bps
        return self.img[off:off + self.spc * self.bps]

    def read_chain(self, first, size):
        out = bytearray()
        c = first
        seen = set()
        while 2 <= c < self.eoc and c not in seen:
            seen.add(c)
            out += self.cluster_bytes(c)
            c = self.fat_entry(c)
        return bytes(out[:size])

    def dir_entries(self, data):
        """(name, first_cluster, size) for one directory's
        raw bytes; LFN entries are reassembled."""
        out = []
        lfn = ""
        for i in range(0, len(data) - 31, 32):
            e = data[i:i + 32]
            if e[0] == 0x00:
                break
            if e[0] == 0xE5:
                lfn = ""
                continue
            attr = e[11]
            if attr == 0x0F:
                part = b""
                for lo, hi in ((1, 11), (14, 26), (28, 32)):
                    part += e[lo:hi]
                lfn = part.decode("utf-16-le",
                                  "ignore").split("\x00")[0] + lfn
                continue
            raw = e[0:8].decode("ascii", "replace").rstrip()
            ext = e[8:11].decode("ascii", "replace").rstrip()
            short = raw + ("." + ext if ext else "")
            name = lfn if lfn else short
            lfn = ""
            cluster = struct.unpack_from("<H", e, 26)[0]
            if self.fat32:
                cluster |= struct.unpack_from("<H", e, 20)[0] << 16
            size = struct.unpack_from("<I", e, 28)[0]
            out.append((name, cluster, size, attr & 0x10))
        return out

    def list_root(self):
        if self.fat32:
            return self.dir_entries(
                self.read_chain(self.root_cluster, 1 << 24))
        return self.dir_entries(
            self.img[self.root_off:self.root_off + self.root_bytes])

    def find(self, path):
        """Resolve /A/B/C (case-insensitive) to file bytes."""
        parts = [p for p in path.split("/") if p]
        entries = self.list_root()
        for depth, part in enumerate(parts):
            hit = None
            for name, cluster, size, is_dir in entries:
                if name.upper() == part.upper():
                    hit = (name, cluster, size, is_dir)
                    break
            if hit is None:
                return None
            name, cluster, size, is_dir = hit
            data = self.read_chain(cluster, size if not is_dir
                                   else 1 << 24)
            if depth == len(parts) - 1:
                return data
            entries = self.dir_entries(data)
        return None


def main():
    image, stub_name, stub_file, payload_file = sys.argv[1:5]
    svc_file = sys.argv[5] if len(sys.argv) > 5 else None
    img = open(image, "rb").read()

    if img[510:512] != b"\x55\xaa":
        fail("no 0x55AA MBR signature")
    if img[446 + 4] != 0xEE:
        fail("MBR entry 1 is not the protective 0xEE entry")
    print("ok: protective MBR")

    if img[512:520] != b"EFI PART":
        fail("no GPT header at LBA 1")
    part_lba = struct.unpack_from("<Q", img, 512 + 72)[0]
    part_count = struct.unpack_from("<I", img, 512 + 80)[0]
    part_size = struct.unpack_from("<I", img, 512 + 84)[0]
    esp = None
    for i in range(part_count):
        e = img[part_lba * 512 + i * part_size:
                part_lba * 512 + (i + 1) * part_size]
        if e[0:16] == ESP_TYPE:
            first = struct.unpack_from("<Q", e, 32)[0]
            last = struct.unpack_from("<Q", e, 40)[0]
            esp = (first * 512, (last - first + 1) * 512)
            break
    if esp is None:
        fail("no EFI system partition in the GPT")
    print("ok: GPT with an EFI system partition at %d (%d bytes)"
          % esp)

    fat = Fat(img, esp[0])
    for path, want_file, label in (
            ("/EFI/BOOT/" + stub_name, stub_file, "stub"),
            ("/EFI/BOOT/payload.bin", payload_file, "payload")):
        got = fat.find(path)
        if got is None:
            fail("%s not found at %s" % (label, path))
        want = open(want_file, "rb").read()
        if got != want:
            fail("%s bytes differ (image sha256 %s, file %s)"
                 % (label, sha256(got), sha256(want)))
        print("ok: %s at %s byte-identical (%d bytes, sha256 %s)"
              % (label, path, len(want), sha256(want)))
    if svc_file:
        got = fat.find("/EFI/BOOT/svcimg.bin")
        if got is None:
            fail("svcimg.bin not found")
        want = open(svc_file, "rb").read()
        if got != want:
            fail("svcimg bytes differ")
        print("ok: svcimg at /EFI/BOOT/svcimg.bin "
              "byte-identical (%d bytes, sha256 %s)"
              % (len(want), sha256(want)))
    print("verify_image: PASS")


if __name__ == "__main__":
    main()
