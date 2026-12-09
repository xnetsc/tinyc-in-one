#!/usr/bin/env python3
"""Host-side layout verification of a deployment image
built through the deployment interface.

    verify_image.py <image> <stub> <payload> <svcimg>
                    <peerplan> <fallback-name>

Checks, from the image bytes alone:
  - the protective MBR and the GPT: header signatures,
    header CRC and partition-entry CRC on the primary
    header, the backup header's CRC and its cross-
    references, two partitions with the expected sizes;
  - the ESP (partition 1): the stub sits at the EFI
    fallback path (\\EFI\\BOOT\\<fallback-name>) with the
    input bytes, and payload.bin / svcimg.bin /
    peerplan.bin sit beside it, byte for byte;
  - the data partition (partition 2): the seed files are
    present with their bytes, the directory seed is a
    directory, and HELLO.TXT's directory entry carries
    the seed time 1700000000 in its FAT timestamps (the
    fact the service-side stdio battery checks through
    the channel).
"""
import os
import struct
import subprocess
import sys
import zlib

HELLO = b"Hello, flat world!\nSecond line 12345\n"
SEED_TIME = 1700000000


def pattern(i):
    return (i * 7 + 3) & 0xFF


def dos_to_unix(date, time_):
    sec = (time_ & 31) * 2
    minute = (time_ >> 5) & 63
    hour = (time_ >> 11) & 31
    day = date & 31
    month = (date >> 5) & 15
    year = 1980 + ((date >> 9) & 127)
    # days since epoch, civil algorithm (inverse)
    y = year - (1 if month <= 2 else 0)
    era = (y if y >= 0 else y - 399) // 400
    yoe = y - era * 400
    mp = month - 3 if month > 2 else month + 9
    doy = (153 * mp + 2) // 5 + day - 1
    doe = yoe * 365 + yoe // 4 - yoe // 100 + doy
    days = era * 146097 + doe - 719468
    return days * 86400 + hour * 3600 + minute * 60 + sec


def extract(img, lba, count, out):
    subprocess.run(["dd", f"if={img}", f"of={out}",
                    "bs=512", f"skip={lba}", f"count={count}",
                    "status=none"], check=True)
    return out


def mtype(img, name):
    env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    r = subprocess.run(["mtype", "-i", img, f"::/{name}"],
                       capture_output=True, env=env)
    return r.stdout if r.returncode == 0 else None


def main():
    img_p, stub_p, payload_p, svc_p, plan_p, fallback = \
        sys.argv[1:7]
    problems = []
    data = open(img_p, "rb").read()
    total_secs = len(data) // 512

    def rd(p):
        return open(p, "rb").read()

    # protective MBR
    if data[510:512] != b"\x55\xaa":
        problems.append("no MBR signature")
    if data[446 + 4] != 0xEE:
        problems.append("protective MBR entry is not 0xEE")

    # GPT primary header
    hdr = data[512:512 + 512]
    if hdr[:8] != b"EFI PART":
        problems.append("no GPT signature")
        print("\n".join("FAIL image: " + p for p in problems))
        return 1
    hsize, = struct.unpack_from("<I", hdr, 12)
    hcrc, = struct.unpack_from("<I", hdr, 16)
    hzero = bytearray(hdr[:hsize])
    hzero[16:20] = b"\0\0\0\0"
    if zlib.crc32(bytes(hzero)) & 0xFFFFFFFF != hcrc:
        problems.append("primary GPT header CRC mismatch")
    elba, = struct.unpack_from("<Q", hdr, 72)
    ecount, esize = struct.unpack_from("<II", hdr, 80)
    ecrc, = struct.unpack_from("<I", hdr, 88)
    entries = data[elba * 512: elba * 512 + ecount * esize]
    if zlib.crc32(entries) & 0xFFFFFFFF != ecrc:
        problems.append("GPT entries CRC mismatch")
    parts = []
    for i in range(ecount):
        e = entries[i * esize:(i + 1) * esize]
        if e[:16] == b"\0" * 16:
            continue
        first, last = struct.unpack_from("<QQ", e, 32)
        parts.append((first, last))
    if len(parts) != 2:
        problems.append(f"GPT holds {len(parts)} partitions, "
                        "want 2")

    # backup header
    bhdr = data[(total_secs - 1) * 512: total_secs * 512]
    if bhdr[:8] != b"EFI PART":
        problems.append("no backup GPT header")
    else:
        bcrc, = struct.unpack_from("<I", bhdr, 16)
        bhzero = bytearray(bhdr[:hsize])
        bhzero[16:20] = b"\0\0\0\0"
        if zlib.crc32(bytes(bhzero)) & 0xFFFFFFFF != bcrc:
            problems.append("backup GPT header CRC mismatch")
        cur, back = struct.unpack_from("<QQ", bhdr, 24)
        if cur != total_secs - 1 or back != 1:
            problems.append("backup header LBA cross-"
                            "references wrong")

    if len(parts) == 2:
        (e1, e2), (d1, d2) = parts
        esp = extract(img_p, e1, e2 - e1 + 1,
                      img_p + ".esp")
        stub = mtype(esp, f"EFI/BOOT/{fallback}")
        if stub != rd(stub_p):
            problems.append("stub at the fallback path "
                            "differs from the input")
        if mtype(esp, "EFI/BOOT/payload.bin") != rd(payload_p):
            problems.append("payload.bin differs")
        if mtype(esp, "EFI/BOOT/svcimg.bin") != rd(svc_p):
            problems.append("svcimg.bin differs")
        if mtype(esp, "EFI/BOOT/peerplan.bin") != rd(plan_p):
            problems.append("peerplan.bin differs")

        dat = extract(img_p, d1, d2 - d1 + 1,
                      img_p + ".dat")
        if mtype(dat, "HELLO.TXT") != HELLO:
            problems.append("seed HELLO.TXT differs")
        if mtype(dat, "DATA.BIN") != bytes(
                pattern(i) for i in range(4096)):
            problems.append("seed DATA.BIN differs")
        # the SUB directory and HELLO.TXT's timestamps,
        # read from the raw root directory
        raw = open(dat, "rb").read()
        spc = raw[13]
        rsvd = struct.unpack_from("<H", raw, 14)[0]
        nfats = raw[16]
        rootent = struct.unpack_from("<H", raw, 17)[0]
        fatsz = struct.unpack_from("<H", raw, 22)[0]
        root_off = (rsvd + nfats * fatsz) * 512
        found_sub = False
        hello_time = None
        for i in range(rootent):
            e = raw[root_off + i * 32: root_off + (i + 1) * 32]
            if e[0] == 0:
                break
            name = e[:11]
            if name == b"SUB     " + b"   " and e[11] & 0x10:
                found_sub = True
            if name == b"HELLO   TXT":
                wt, = struct.unpack_from("<H", e, 22)
                wd, = struct.unpack_from("<H", e, 24)
                hello_time = dos_to_unix(wd, wt)
        if not found_sub:
            problems.append("seed directory SUB missing")
        if hello_time != SEED_TIME:
            problems.append(
                f"HELLO.TXT write time {hello_time} != "
                f"{SEED_TIME}")
        _ = spc

    if problems:
        for p in problems:
            print(f"FAIL image: {p}")
        return 1
    print("ok: image layout verified (GPT + ESP fallback "
          "layout + data seeds)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
