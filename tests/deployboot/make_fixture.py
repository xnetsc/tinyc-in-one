#!/usr/bin/env python3
"""Build the deployboot suite's fixtures.

    make_fixture.py <work>

Geometry (the harness passes the same numbers to
seed.c and unit_boot.c as -D defines):

  MBR signature 0x27500001, partition 1 at LBA 2048
  with 65536 sectors (a 32 MiB ESP), partition 2 at
  LBA 67584 with 16384 sectors of known bystander
  bytes.

Outputs in <work>:

  disk-seed.img   the fixture disk: the ESP holds the
                  two "Linux" loaders under
                  EFI/ubuntu, a rescue loader, the
                  unit's file under EFI/TINYC and one
                  long-named diagnostics loader (its
                  LFN entries exercise the walk's
                  long-name assembly)
  disk-seedboot.img
                  a throwaway twin (same table, same
                  ESP size) whose ESP holds only the
                  seeding application at the fallback
                  path; booting it once leaves the
                  seeded VARS file behind
  disk-bios.img   a bare two-partition MBR for the
                  BIOS query (partition 2 flagged)
  disk-biospart.img
                  a BIOS deployment disk: two FAT32
                  volumes with 1024 reserved sectors
                  (the BIOS stub's home), partition 2
                  flagged active at the start
"""
import os
import struct
import subprocess
import sys

MIB = 1024 * 1024
SIG = 0x27500001
P1_LBA = 2048
P1_SECS = 65536
P2_LBA = P1_LBA + P1_SECS
P2_SECS = 16384


def bystander(size):
    return bytes(((i * 13 + 7) & 0xFF) for i in range(size))


def entry(flag, typ, lba, secs):
    return struct.pack("<B3sB3sII", flag, b"\xfe\xff\xff", typ,
                       b"\xfe\xff\xff", lba, secs)


def mbr(p1_flag, p2_flag):
    m = bytearray(512)
    struct.pack_into("<I", m, 440, SIG)
    m[446:462] = entry(p1_flag, 0x0C, P1_LBA, P1_SECS)
    m[462:478] = entry(p2_flag, 0x83, P2_LBA, P2_SECS)
    m[510:512] = b"\x55\xaa"
    return bytes(m)


def assemble(path, mbr_bytes, parts):
    total = max([1] + [lba + len(img) // 512
                       for lba, img in parts])
    with open(path, "wb") as f:
        f.truncate(total * 512)
        f.seek(0)
        f.write(mbr_bytes)
        for lba, img in parts:
            f.seek(lba * 512)
            f.write(img)


def make_esp(path, files):
    """files: list of (esp path, host file).  Built with
    mkfs.vfat + mtools so directory entries - including
    the LFN entries of the long-named file - are the
    real on-disk forms."""
    with open(path, "wb") as f:
        f.truncate(P1_SECS * 512)
    subprocess.run(["mkfs.vfat", "-F", "16", "-S", "512",
                    path], check=True,
                   stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    dirs = set()
    for esp_path, _ in files:
        parts = esp_path.split("/")[:-1]
        for i in range(1, len(parts) + 1):
            dirs.add("/".join(parts[:i]))
    for d in sorted(dirs):
        subprocess.run(["mmd", "-i", path, "::/" + d],
                       check=True)
    for esp_path, host in files:
        subprocess.run(["mcopy", "-i", path, host,
                        "::/" + esp_path], check=True)


def main():
    work = sys.argv[1]
    marker_a = os.path.join(work, "marker-linux-a.efi")
    marker_b = os.path.join(work, "marker-linux-b.efi")
    marker_r = os.path.join(work, "marker-rescue.efi")
    marker_u = os.path.join(work, "marker-unit.efi")
    seed = os.path.join(work, "seed.efi")

    esp = os.path.join(work, "esp.img")
    make_esp(esp, [
        ("EFI/ubuntu/SHIMX64.EFI", marker_a),
        ("EFI/ubuntu/GRUBX64.EFI", marker_b),
        ("EFI/RESCUE/RESCUE.EFI", marker_r),
        ("EFI/TINYC/BOOTX64.EFI", marker_u),
        ("EFI/diagnostics/memory-test.efi", marker_a),
    ])
    esp_bytes = open(esp, "rb").read()
    assert len(esp_bytes) == P1_SECS * 512
    assemble(os.path.join(work, "disk-seed.img"),
             mbr(0x80, 0x00),
             [(P1_LBA, esp_bytes),
              (P2_LBA, bystander(P2_SECS * 512))])

    esp2 = os.path.join(work, "esp-seed.img")
    make_esp(esp2, [("EFI/BOOT/BOOTX64.EFI", seed)])
    assemble(os.path.join(work, "disk-seedboot.img"),
             mbr(0x80, 0x00),
             [(P1_LBA, open(esp2, "rb").read()),
              (P2_LBA, bystander(P2_SECS * 512))])

    assemble(os.path.join(work, "disk-bios.img"),
             mbr(0x00, 0x80), [])

    # the BIOS deployment disk: both partitions are
    # FAT32 volumes with a 1024-sector reserved area;
    # partition 2 starts out flagged
    def fat32(path, mib):
        with open(path, "wb") as f:
            f.truncate(mib * MIB)
        subprocess.run(["mkfs.vfat", "-F", "32", "-S",
                        "512", "-R", "1024", path],
                       check=True,
                       stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        return open(path, "rb").read()

    v1 = fat32(os.path.join(work, "bios-v1.img"), 8)
    v2 = fat32(os.path.join(work, "bios-v2.img"), 32)
    m = bytearray(512)
    struct.pack_into("<I", m, 440, SIG)
    m[446:462] = entry(0x00, 0x0C, P1_LBA,
                       len(v1) // 512)
    m[462:478] = entry(0x80, 0x0C, P1_LBA + len(v1) // 512,
                       len(v2) // 512)
    m[510:512] = b"\x55\xaa"
    assemble(os.path.join(work, "disk-biospart.img"),
             bytes(m),
             [(P1_LBA, v1),
              (P1_LBA + len(v1) // 512, v2)])
    print("deployboot fixtures built")


if __name__ == "__main__":
    main()
