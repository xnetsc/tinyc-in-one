#!/usr/bin/env python3
# Build a minimal FAT16 "superfloppy" ESP image for the peer
# suite: the tinycplat suite's builder with a larger volume,
# because the peer service image carries the boot parts the
# service restarts itself from.  No partition table, one
# FAT16 volume, 8.3 names only.
#
#   make_esp.py <out.img> <RELPATH>=<hostfile> [...]
#
# Directories in RELPATH are created as FAT directories.
import struct
import sys

SECSZ = 512
RES = 1
NFAT = 2
ROOTN = 512
ROOTSECS = ROOTN * 32 // SECSZ
# the volume is sized from the content it must hold, with
# the historical 128 MiB as its floor: the peer service
# image carries its own boot parts, and since the x86_64
# image took on the SGX + Docker closure it alone is
# larger than the old fixed volume.  FAT16 addressing
# caps the cluster count, so the cluster size grows with
# the volume instead of the format changing.
MIN_TOTAL = 262144  # 128 MiB
SPC = 8


def clusters(n):
    return (n + SPC * SECSZ - 1) // (SPC * SECSZ)


def main():
    global SPC
    files = {}
    for spec in sys.argv[2:]:
        rel, src = spec.split("=", 1)
        files[rel] = open(src, "rb").read()
    out = sys.argv[1]
    dirs = {}
    for rel in files:
        parts = rel.split("/")
        for i in range(1, len(parts)):
            dirs["/".join(parts[:i])] = True
    content = sum(len(b) for b in files.values())
    # data sectors the content needs, plus a directory
    # cluster per directory and slack
    need_secs = (content + SECSZ - 1) // SECSZ \
        + len(dirs) * SPC + 8192
    while need_secs // SPC + 2 > 65524:
        SPC *= 2
    TOTAL = max(MIN_TOTAL, RES + ROOTSECS + need_secs
                + NFAT * 300)
    fat_secs = 16
    while True:
        data_secs = TOTAL - RES - NFAT * fat_secs - ROOTSECS
        if data_secs < need_secs:
            TOTAL += need_secs - data_secs
            continue
        if (data_secs // SPC + 2) * 2 <= fat_secs * SECSZ:
            break
        fat_secs += 1
    img = bytearray(TOTAL * SECSZ)
    img[0:3] = b"\xeb\x3c\x90"
    img[3:11] = b"TINYCPLT"
    struct.pack_into("<H", img, 11, SECSZ)
    img[13] = SPC
    struct.pack_into("<H", img, 14, RES)
    img[16] = NFAT
    struct.pack_into("<H", img, 17, ROOTN)
    struct.pack_into("<H", img, 19, TOTAL if TOTAL < 65536 else 0)
    struct.pack_into("<I", img, 32, TOTAL)
    img[21] = 0xF8
    struct.pack_into("<H", img, 22, fat_secs)
    struct.pack_into("<H", img, 24, 63)
    struct.pack_into("<H", img, 26, 255)
    img[36] = 0x80
    img[38] = 0x29
    struct.pack_into("<I", img, 39, 0x14814814)
    img[43:54] = b"TINYC ESP  "
    img[54:62] = b"FAT16   "
    img[510:512] = b"\x55\xaa"
    fat_off = RES * SECSZ
    root_off = (RES + NFAT * fat_secs) * SECSZ
    data_off = root_off + ROOTSECS * SECSZ
    fat = bytearray(fat_secs * SECSZ)
    fat[0] = 0xF8
    fat[1] = 0xFF
    fat[2] = 0xFF
    fat[3] = 0xFF
    nextclus = [2]

    def alloc(nbytes):
        n = clusters(nbytes)
        start = nextclus[0]
        for i in range(n):
            c = start + i
            struct.pack_into("<H", fat, c * 2, c + 1 if i < n - 1 else 0xFFFF)
        nextclus[0] = start + n
        return start

    def name83(part):
        if "." in part:
            nm, ext = part.rsplit(".", 1)
        else:
            nm, ext = part, ""
        return nm.upper().ljust(8).encode() + ext.upper().ljust(3).encode()

    entries = {}

    def add_entry(dirpath, name, attr, cluster, size):
        entries.setdefault(dirpath, []).append((name83(name), attr, cluster, size))

    dir_cluster = {}
    for d in sorted(dirs, key=lambda p: p.count("/")):
        dir_cluster[d] = alloc(SECSZ * SPC)
    for d, dc in dir_cluster.items():
        parent = d.rsplit("/", 1)[0] if "/" in d else ""
        add_entry(parent, d.rsplit("/", 1)[-1], 0x10, dc, 0)
    file_cluster = {}
    for rel, blob in files.items():
        fc = alloc(len(blob)) if blob else 0
        file_cluster[rel] = fc
        parent = rel.rsplit("/", 1)[0] if "/" in rel else ""
        add_entry(parent, rel.rsplit("/", 1)[-1], 0x20, fc, len(blob))

    def write_dir(dirpath, first_cluster, off):
        ents = list(entries.get(dirpath, []))
        if dirpath:
            parc = dir_cluster.get(dirpath.rsplit("/", 1)[0], 0) if "/" in dirpath else 0
            ents = [(b".          ", 0x10, first_cluster, 0),
                    (b"..         ", 0x10, parc, 0)] + ents
        for i, (nm, attr, cl, sz) in enumerate(ents):
            e = off + i * 32
            img[e:e + 11] = nm
            img[e + 11] = attr
            struct.pack_into("<H", img, e + 26, cl)
            struct.pack_into("<I", img, e + 28, sz)

    write_dir("", 0, root_off)
    for d, dc in dir_cluster.items():
        write_dir(d, dc, data_off + (dc - 2) * SPC * SECSZ)
    for rel, blob in files.items():
        fc = file_cluster[rel]
        if fc:
            img[data_off + (fc - 2) * SPC * SECSZ:
                data_off + (fc - 2) * SPC * SECSZ + len(blob)] = blob
    for i in range(NFAT):
        img[fat_off + i * fat_secs * SECSZ: fat_off + (i + 1) * fat_secs * SECSZ] = fat
    open(out, "wb").write(img)


if __name__ == "__main__":
    main()
