#!/usr/bin/env python3
"""Verify a deployment against the disk image it started
from.

    verify.py <uefi|bios> <coexist|overwrite> <before> <after>
              <partno> <stub> <payload> <svcimg> <existing>

Checks:
  - every partition except the target is byte-identical;
  - the MBR: fully identical for uefi and for bios/coexist;
    for bios/overwrite identical except the four active-flag
    bytes, which then read: target 0x80, the rest 0x00;
  - the target partition's content matches the policy:
      uefi/overwrite: EFI/BOOT/BOOTX64.EFI is the stub,
        BOOTX64.BAK exists, PAYLOAD.BIN is the payload,
        PAYLOAD.BAK is the existing payload, SVCIMG.BIN is
        the service image;
      uefi/coexist: EFI/TINYC holds stub / payload / image
        and EFI/BOOT/PAYLOAD.BIN is still the existing
        payload;
      bios: the VBR boot code area (bytes 90..419) is stage
        1's, the BPB bytes (0..89) are unchanged, stage 2
        sits at sector 8 with its head fields patched to the
        payload, the payload sits at sector 24, and
        PAYLOAD.BIN / SVCIMG.BIN in the root directory hold
        the payload and the image.
"""
import os
import struct
import subprocess
import sys
import tempfile

problems = []


def fail(msg):
    problems.append(msg)


def parts(img):
    out = []
    for i in range(4):
        e = img[446 + i * 16:446 + (i + 1) * 16]
        out.append((e[0], e[4], struct.unpack_from("<I", e, 8)[0],
                    struct.unpack_from("<I", e, 12)[0]))
    return out


def mtype(part_img, name):
    env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    r = subprocess.run(["mtype", "-i", part_img, name],
                       capture_output=True, env=env)
    return r.stdout if r.returncode == 0 else None


def main():
    (mode, policy, before_p, after_p, partno_s, stub_p,
     payload_p, svc_p, existing_p) = sys.argv[1:10]
    partno = int(partno_s)
    before = open(before_p, "rb").read()
    after = open(after_p, "rb").read()
    if len(before) != len(after):
        fail("disk image size changed")
        return report()
    pb, pa = parts(before), parts(after)
    for i in range(4):
        if i == partno - 1:
            continue
        _, _, lba, secs = pb[i]
        if secs == 0:
            continue
        a = before[lba * 512:(lba + secs) * 512]
        b = after[lba * 512:(lba + secs) * 512]
        if a != b:
            fail(f"partition {i + 1} (bystander) changed")
    flags = [pa[i][0] for i in range(4)]
    if mode == "uefi" or policy == "coexist":
        if before[:512] != after[:512]:
            fail("MBR sector changed")
    else:
        for off in range(512):
            if off in (446, 462, 478, 494):
                continue
            if before[off] != after[off]:
                fail(f"MBR byte {off} changed")
                break
        want = [0x80 if i == partno - 1 else 0 for i in range(4)]
        if flags != want:
            fail(f"active flags {flags} != {want}")

    _, _, lba, secs = pa[partno - 1]
    part = after[lba * 512:(lba + secs) * 512]
    stub = open(stub_p, "rb").read()
    payload = open(payload_p, "rb").read()
    svc = open(svc_p, "rb").read()
    existing = open(existing_p, "rb").read()

    with tempfile.NamedTemporaryFile(suffix=".img",
                                     delete=False) as tf:
        tf.write(part)
        part_img = tf.name
    try:
        if mode == "uefi":
            if policy == "overwrite":
                if mtype(part_img, "::/EFI/BOOT/BOOTX64.EFI") != stub:
                    fail("EFI/BOOT/BOOTX64.EFI is not the stub")
                if mtype(part_img, "::/EFI/BOOT/BOOTX64.BAK") is None:
                    fail("BOOTX64.BAK missing (existing stub not kept)")
                if mtype(part_img, "::/EFI/BOOT/PAYLOAD.BIN") != payload:
                    fail("EFI/BOOT/PAYLOAD.BIN is not the payload")
                if mtype(part_img, "::/EFI/BOOT/PAYLOAD.BAK") != existing:
                    fail("PAYLOAD.BAK is not the existing payload")
                if mtype(part_img, "::/EFI/BOOT/SVCIMG.BIN") != svc:
                    fail("EFI/BOOT/SVCIMG.BIN is not the service image")
            else:
                if mtype(part_img, "::/EFI/TINYC/BOOTX64.EFI") != stub:
                    fail("EFI/TINYC/BOOTX64.EFI is not the stub")
                if mtype(part_img, "::/EFI/TINYC/PAYLOAD.BIN") != payload:
                    fail("EFI/TINYC/PAYLOAD.BIN is not the payload")
                if mtype(part_img, "::/EFI/TINYC/SVCIMG.BIN") != svc:
                    fail("EFI/TINYC/SVCIMG.BIN is not the service image")
                if mtype(part_img, "::/EFI/BOOT/PAYLOAD.BIN") != existing:
                    fail("existing EFI/BOOT/PAYLOAD.BIN changed")
                if mtype(part_img, "::/EFI/BOOT/BOOTX64.EFI") != stub:
                    fail("existing EFI/BOOT/BOOTX64.EFI changed")
        else:
            stage1 = stub[:512]
            stage2 = stub[512:]
            if part[90:420] != stage1[90:420]:
                fail("VBR boot code area is not stage 1's")
            bpart = before[lba * 512:(lba + secs) * 512]
            if part[0:90] != bpart[0:90]:
                fail("VBR BPB area changed")
            if part[510:512] != b"\x55\xaa":
                fail("VBR signature lost")
            s2 = part[8 * 512:8 * 512 + len(stage2)]
            psec = (len(payload) + 511) // 512
            if struct.unpack_from("<H", s2, 4)[0] != psec:
                fail("stage 2 payload sector count not patched")
            if struct.unpack_from("<I", s2, 8)[0] != len(payload):
                fail("stage 2 payload size not patched")
            masked_a = bytearray(s2)
            masked_b = bytearray(stage2)
            for lo, hi in ((4, 6), (8, 12)):
                masked_a[lo:hi] = b"\0" * (hi - lo)
                masked_b[lo:hi] = b"\0" * (hi - lo)
            if masked_a != masked_b:
                fail("stage 2 body differs beyond the patched fields")
            if part[24 * 512:24 * 512 + len(payload)] != payload:
                fail("payload not at partition sector 24")
            if mtype(part_img, "::/PAYLOAD.BIN") != payload:
                fail("root PAYLOAD.BIN is not the payload")
            if mtype(part_img, "::/SVCIMG.BIN") != svc:
                fail("root SVCIMG.BIN is not the service image")
    finally:
        os.unlink(part_img)
    return report()


def report():
    if problems:
        for p in problems:
            print(f"FAIL: {p}")
        return 1
    print("ok: deployment verified")
    return 0


if __name__ == "__main__":
    sys.exit(main())
