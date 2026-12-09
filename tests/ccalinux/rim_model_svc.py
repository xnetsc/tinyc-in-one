#!/usr/bin/env python3
"""rim_model_svc.py - round 194: the offline RIM model for
the two upper-face legs (ccalinuxsvc.c, ccalinuxcc.c).

The faces' launch sequence is fixed, so unlike round
188's model (which replays the steps its payload printed)
this one computes the sequence the faces issue:

  - the RIM starts as 32 zero bytes at REALM_CREATE;
  - one RMI_RTT_INIT_RIPAS over the whole RAM extends it
    with a type-2 descriptor over (0, RAM top) - the one
    completed call round 188's log records for this range;
  - every granule of the image is then created measured,
    in IPA order (both faces create the whole image
    measured): a type-0 descriptor over (IPA, flags=1,
    SHA-256 of the composed image's granule) - the kernel
    Image at offset 0, the device tree at DTB_IPA, zeros
    elsewhere, exactly the buffer the payloads compose;
  - RMI_REC_CREATE extends it with a type-1 descriptor
    whose content is the SHA-256 of the 4 KiB REC-params
    structure reduced to flags/pc/gprs: flags=1 (runnable),
    pc=0 (the image base), gprs[0]=DTB_IPA, the rest zero.

The result is compared against the attestation token the
guest obtained through the TSM interface and printed in
hex: the model value must appear verbatim in the token,
and the token's length and FNV-1a must match the guest's
own printout - which binds this check to the token the
guest actually received, not to a transcription.

Usage: rim_model_svc.py <serial-log> <kernel-Image> <realm.dtb>
Exit status 0 iff every check passes.
"""

import hashlib
import re
import struct
import sys

GRAN = 0x1000
RAM_SIZE = 0x2000000
DTB_IPA = 0x1800000


def desc(rim, dtype, fields):
    """A 256-byte measurement descriptor: type byte, length,
    current RIM at 0x10, then the type's own fields."""
    d = bytearray(0x100)
    d[0] = dtype
    struct.pack_into("<Q", d, 0x08, 0x100)
    d[0x10:0x10 + len(rim)] = rim
    for off, blob in fields:
        d[off:off + len(blob)] = blob
    return bytes(d)


def u64(v):
    return struct.pack("<Q", v)


def fnv1a(data):
    h = 2166136261
    for b in data:
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def main():
    log_path, kernel_path, dtb_path = sys.argv[1:4]
    log = open(log_path, "r", errors="replace").read()
    kernel = open(kernel_path, "rb").read()
    dtb = open(dtb_path, "rb").read()

    ok = True

    def check(cond, what):
        nonlocal ok
        print(("ok: " if cond else "FAIL: ") + what)
        if not cond:
            ok = False

    check(len(kernel) <= RAM_SIZE, "kernel fits the realm RAM")
    check(DTB_IPA + len(dtb) <= RAM_SIZE,
          "device tree fits the realm RAM")

    # The composed image, byte for byte as the payloads
    # build it.
    img = bytearray(RAM_SIZE)
    img[0:len(kernel)] = kernel
    img[DTB_IPA:DTB_IPA + len(dtb)] = dtb

    rim = bytes(32)
    rim = hashlib.sha256(desc(rim, 2, [(0x50, u64(0)),
                                       (0x58, u64(RAM_SIZE))])).digest()
    for i in range(RAM_SIZE // GRAN):
        page = bytes(img[i * GRAN:(i + 1) * GRAN])
        content = hashlib.sha256(page).digest()
        rim = hashlib.sha256(desc(rim, 0, [(0x50, u64(i * GRAN)),
                                           (0x58, u64(1)),
                                           (0x60, content)])).digest()
    params = bytearray(0x1000)
    struct.pack_into("<Q", params, 0x000, 1)        # flags: runnable
    struct.pack_into("<Q", params, 0x200, 0)        # pc: image base
    struct.pack_into("<Q", params, 0x300, DTB_IPA)  # gprs[0]: the DTB
    content = hashlib.sha256(bytes(params)).digest()
    rim = hashlib.sha256(desc(rim, 1, [(0x50, content)])).digest()

    print("model RIM: " + rim.hex())

    # --- the guest's token, as the guest printed it -------
    m = re.search(r"CCALINUX-TOKEN len=(\d+) fnv1a=([0-9a-f]{8})", log)
    check(m is not None, "guest printed a token summary")
    hexstr = "".join(re.findall(r"CCALINUX-TOKEN-HEX ([0-9a-f]+)", log))
    token = bytes.fromhex(hexstr) if hexstr else b""
    if m:
        check(len(token) == int(m.group(1)),
              "token hex transcribes to the guest's length (%d)"
              % len(token))
        check(fnv1a(token) == int(m.group(2), 16),
              "token FNV-1a matches the guest's own value")
    check(len(token) > 500, "token is a plausible CCA token (%d bytes)"
          % len(token))
    check(rim in token,
          "model RIM appears verbatim in the guest's token "
          "(the initial-measurement claim)")

    print("rim-model-svc: " + ("ALL PASS" if ok else "FAILURES"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
