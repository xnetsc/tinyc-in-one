#!/usr/bin/env python3
"""Build the service suite's disk fixtures.

disk1.img: an MBR disk with two partitions -
  p1 (LBA 2048, 32 MiB, type 0x0C): FAT32 holding the stdio
     suite's fixture facts - HELLO.TXT (37 bytes, mtime
     exactly 1700000000), DATA.BIN (4096 pattern bytes) and
     the SUB directory; the payload's writes land here and
     are verified host-side after the run;
  p2 (LBA 67584, 32 MiB, type 0x83): an empty ext4
     filesystem for the service's ext4 leg.
disk2.img: a whole-device NTFS filesystem (32 MiB) for the
     service's NTFS leg.

The FAT facts are the tests/stdio fixture facts, unchanged:
the same payload asserts them against whichever backend is
bound, and here the backend is the service daemon serving
this partition through the assigned NVMe disk.
"""
import os
import struct
import subprocess
import sys

HELLO = b"Hello, flat world!\nSecond line 12345\n"
MTIME = 1700000000
PART = 32 * 1024 * 1024
P1_LBA = 2048
P2_LBA = P1_LBA + PART // 512


def pattern(i):
    return (i * 7 + 3) & 0xFF


def run(*args, **kw):
    subprocess.run(args, check=True, **kw)


def build_fat(path, work):
    with open(path, "wb") as f:
        f.truncate(PART)
    run("mkfs.vfat", "-F", "32", "-S", "512", path,
        stdout=subprocess.DEVNULL)
    hello = os.path.join(work, "HELLO.TXT")
    with open(hello, "wb") as f:
        f.write(HELLO)
    os.utime(hello, (MTIME, MTIME))
    data = os.path.join(work, "DATA.BIN")
    with open(data, "wb") as f:
        f.write(bytes(pattern(i) for i in range(4096)))
    env = dict(os.environ, TZ="UTC", MTOOLS_SKIP_CHECK="1")
    run("mmd", "-i", path, "::/SUB", env=env)
    # -m keeps the source mtime; with TZ=UTC the FAT timestamp
    # is the epoch value the payload asserts
    run("mcopy", "-m", "-i", path, hello, "::/HELLO.TXT", env=env)
    run("mcopy", "-i", path, data, "::/DATA.BIN", env=env)


def build_disk1(fat, ext4, out):
    total = (P2_LBA + PART // 512) * 512
    with open(out, "wb") as f:
        f.truncate(total)
    with open(out, "r+b") as f:
        for lba, img in ((P1_LBA, fat), (P2_LBA, ext4)):
            with open(img, "rb") as src:
                f.seek(lba * 512)
                f.write(src.read())
        def entry(boot, typ, lba, secs):
            return struct.pack("<B3sB3sII", boot,
                               b"\xfe\xff\xff", typ,
                               b"\xfe\xff\xff", lba, secs)
        f.seek(446)
        f.write(entry(0, 0x0C, P1_LBA, PART // 512))
        f.write(entry(0, 0x83, P2_LBA, PART // 512))
        f.write(b"\x00" * 32)
        f.seek(510)
        f.write(b"\x55\xaa")


def main():
    work = sys.argv[1]
    os.makedirs(work, exist_ok=True)
    fat = os.path.join(work, "fat.img")
    ext4 = os.path.join(work, "ext4.img")
    ntfs = os.path.join(work, "disk2.img")
    build_fat(fat, work)
    with open(ext4, "wb") as f:
        f.truncate(PART)
    run("mkfs.ext4", "-q", ext4, stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL)
    with open(ntfs, "wb") as f:
        f.truncate(PART)
    run("mkntfs", "-Q", "-F", "-s", "512", ntfs,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    build_disk1(fat, ext4, os.path.join(work, "disk1.img"))
    print("fixtures built")


if __name__ == "__main__":
    main()
