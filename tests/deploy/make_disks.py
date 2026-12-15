#!/usr/bin/env python3
"""Build the deployment suite's two-partition disk fixtures.

    make_disks.py <uefi|bios> <work> <svcimg>

Each disk carries a target partition (number 1) and a
bystander partition (number 2) filled with a known byte
pattern, so the suite can prove the bystander never moves.

The target partition is sized from the content it must
hold once the deployment has run - the files the fixture
starts with plus the files the deployment writes into it,
the service image above all - with 4 MiB of headroom for
the FAT tables, directory clusters and per-file cluster
rounding, rounded up to whole MiB.  The historical sizes
(16 MiB and 32 MiB) are the floors: content under the
floor produces the historical fixture byte for byte.

uefi: partition 1 is a FAT16 ESP (built by
  tests/tinycplat/make_esp.py) holding an existing system:
  EFI/BOOT/BOOTX64.EFI (the UEFI stub) and its payload.bin
  (the EXISTING-OK payload).  After a deployment it must
  also hold the deployed stub, payload and service image
  and the .BAK copy of what overwrite replaced, so its
  content bill is the stub twice, both payloads and the
  service image.  The partition is marked active; OVMF
  boots its fallback path.
bios: partition 1 is a FAT32 volume with 1024 reserved
  sectors (room for stage 2 and the payload in the
  reserved area); its data area must hold the payload and
  the service image as root files.  Partition 2 starts
  out active, partition 1 does not.  Sector 0 is the
  chain-loading MBR (stubs/chain-mbr.S) with the table
  written here.
"""
import os
import struct
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__),
                                    "..", ".."))
MIB = 1024 * 1024
HEADROOM = 4 * MIB


def bystander(size):
    return bytes(((i * 13 + 7) & 0xFF) for i in range(size))


def entry(flag, typ, lba, secs):
    return struct.pack("<B3sB3sII", flag, b"\xfe\xff\xff", typ,
                       b"\xfe\xff\xff", lba, secs)


def assemble(path, mbr, parts):
    """parts: list of (lba, image_bytes)."""
    total = max(lba + len(img) // 512 for lba, img in parts)
    with open(path, "wb") as f:
        f.truncate(total * 512)
        f.seek(0)
        f.write(mbr)
        for lba, img in parts:
            f.seek(lba * 512)
            f.write(img)


def volume_bytes(content, floor):
    """The volume size for content bytes: the content plus
    headroom, rounded up to whole MiB, floored at the
    historical size."""
    need = content + HEADROOM
    return max(floor, (need + MIB - 1) // MIB * MIB)


def fsize(path):
    return os.path.getsize(path)


def make_uefi(work, svcimg):
    esp = os.path.join(work, "esp.img")
    content = 2 * fsize(os.path.join(work, "BOOTX64.EFI")) \
        + fsize(os.path.join(work, "existing.bin")) \
        + fsize(os.path.join(work, "uefi-payload.bin")) \
        + fsize(svcimg)
    total = volume_bytes(content, 16 * MIB)
    subprocess.run(
        [sys.executable,
         os.path.join(ROOT, "tests", "tinycplat", "make_esp.py"),
         f"--sectors={total // 512}",
         esp,
         f"EFI/BOOT/BOOTX64.EFI={work}/BOOTX64.EFI",
         f"EFI/BOOT/payload.bin={work}/existing.bin"],
        check=True)
    esp_bytes = open(esp, "rb").read()
    p1_secs = len(esp_bytes) // 512
    p2_lba = 2048 + p1_secs
    p2_secs = 16384
    mbr = bytearray(512)
    mbr[446:462] = entry(0x80, 0x0C, 2048, p1_secs)
    mbr[462:478] = entry(0x00, 0x83, p2_lba, p2_secs)
    mbr[510:512] = b"\x55\xaa"
    assemble(os.path.join(work, "disk-uefi.img"), bytes(mbr),
             [(2048, esp_bytes), (p2_lba, bystander(p2_secs * 512))])


def make_bios(work, svcimg):
    part = os.path.join(work, "fat32.img")
    content = fsize(os.path.join(work, "smoke.bin")) \
        + fsize(svcimg)
    total = volume_bytes(content, 32 * MIB)
    with open(part, "wb") as f:
        f.truncate(total)
    subprocess.run(["mkfs.vfat", "-F", "32", "-S", "512",
                    "-R", "1024", part],
                   check=True, stdout=subprocess.DEVNULL)
    fat = open(part, "rb").read()
    p1_secs = total // 512
    p2_lba = 2048 + p1_secs
    p2_secs = 16384
    mbr = bytearray(open(os.path.join(work, "chain-mbr.bin"),
                         "rb").read())
    assert len(mbr) == 512
    mbr[446:462] = entry(0x00, 0x0C, 2048, p1_secs)
    mbr[462:478] = entry(0x80, 0x83, p2_lba, p2_secs)
    assemble(os.path.join(work, "disk-bios.img"), bytes(mbr),
             [(2048, fat), (p2_lba, bystander(p2_secs * 512))])


if __name__ == "__main__":
    mode, work, svcimg = sys.argv[1], sys.argv[2], sys.argv[3]
    if mode == "uefi":
        make_uefi(work, svcimg)
    else:
        make_bios(work, svcimg)
    print(f"{mode} disk built")
