#!/usr/bin/env python3
"""Extract the /OUT products from a flatlib service disk.

    extract_out.py <disk1.img> <outdir>

A small read-only FAT32 walk, written for this suite
because the service volume's directory, after several
remount cycles, was measured carrying zeroed slots in
the middle of the /OUT directory (one file's long-name
entries): spec-conformant readers stop at the first
zeroed slot and miss every later file, though the short
entries and the data are intact.  This walk does not
stop at zeroed slots - it scans the whole directory
cluster chain, skips deleted entries, assembles long
names where their entries survive and otherwise falls
back to the short name.
"""
import os
import struct
import sys


def main():
    disk, outdir = sys.argv[1], sys.argv[2]
    img = open(disk, "rb").read()
    part_off = 2048 * 512
    bs = img[part_off:part_off + 512]
    bps = struct.unpack_from("<H", bs, 11)[0]
    spc = bs[13]
    rsvd = struct.unpack_from("<H", bs, 14)[0]
    nfats = bs[16]
    fatsz = struct.unpack_from("<I", bs, 36)[0]
    root_cluster = struct.unpack_from("<I", bs, 44)[0]
    data_start = part_off + (rsvd + nfats * fatsz) * bps
    fat_start = part_off + rsvd * bps

    def coff(c):
        return data_start + (c - 2) * spc * bps

    def fnext(c):
        return struct.unpack_from(
            "<I", img, fat_start + c * 4)[0] & 0x0FFFFFFF

    def chain(c):
        out = bytearray()
        seen = set()
        while 2 <= c < 0x0FFFFFF8 and c not in seen:
            seen.add(c)
            out += img[coff(c):coff(c) + spc * bps]
            c = fnext(c)
        return bytes(out)

    def entries(data):
        result = []
        lfn = []
        for off in range(0, len(data), 32):
            e = data[off:off + 32]
            if len(e) < 32:
                break
            if e[0] == 0x00:
                # a zeroed slot: not the end of the
                # directory for this walk (see docstring)
                lfn = []
                continue
            if e[0] == 0xE5:
                lfn = []
                continue
            if e[11] == 0x0F:
                chars = e[1:11] + e[14:26] + e[28:32]
                lfn.append(chars.decode(
                    "utf-16-le", "replace").rstrip("\x00\uffff"))
                continue
            name = e[0:8].decode("ascii", "replace").strip()
            ext = e[8:11].decode("ascii", "replace").strip()
            sfn = name + ("." + ext if ext else "")
            size = struct.unpack_from("<I", e, 28)[0]
            clus = (struct.unpack_from("<H", e, 20)[0] << 16) \
                | struct.unpack_from("<H", e, 26)[0]
            result.append(("".join(reversed(lfn)) if lfn else sfn,
                           sfn, size, clus, e[11]))
            lfn = []
        return result

    os.makedirs(outdir, exist_ok=True)
    root = entries(chain(root_cluster))
    count = 0
    for name, sfn, size, clus, attr in root:
        if name.upper() != "OUT" or not (attr & 0x10):
            continue
        for n2, s2, sz2, c2, a2 in entries(chain(clus)):
            if a2 & 0x10:
                continue
            data = chain(c2)[:sz2] if sz2 else b""
            with open(os.path.join(outdir, n2), "wb") as f:
                f.write(data)
            count += 1
            print("extracted", n2, sz2)
    print("products extracted:", count)
    return 0 if count else 1


if __name__ == "__main__":
    sys.exit(main())
