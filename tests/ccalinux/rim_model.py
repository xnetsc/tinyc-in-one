#!/usr/bin/env python3
"""rim_model.py - round 188: the offline RIM model.

Recomputes the realm's initial measurement from first
principles, following the measurement algorithm of the
resident TF-RMM build (app/attestation/rmm_stub/src/rim.c):

  - the RIM starts as 32 zero bytes at REALM_CREATE;
  - each completed RMI_RTT_INIT_RIPAS call extends it with
    a type-2 descriptor over (base, processed top);
  - each measured RMI_DATA_CREATE extends it with a type-0
    descriptor over (current RIM, IPA, flags, SHA-256 of
    the granule's contents);
  - each unmeasured data creation (the same command with
    the measure flag clear - the 2.0 interface has no
    separate unknown-create) extends it with a type-0
    descriptor whose content field is zero;
  - RMI_REC_CREATE extends it with a type-1 descriptor
    whose content is the SHA-256 of the 4 KiB REC-params
    structure reduced to flags/pc/gprs.

The inputs are the host payload's own printed record of
the measured steps (parsed from the serial log, in order)
and the fixture files themselves (kernel Image, device
tree).  The result is compared against the attestation
token the guest obtained through the TSM interface and
printed in hex: the model value must appear verbatim in
the token (it is the realm token's initial-measurement
claim), and the token's length and FNV-1a must match the
guest's own printout - which binds this check to the
token the guest actually received, not to a transcription.

Usage: rim_model.py <serial-log> <kernel-Image> <realm.dtb>
Exit status 0 iff every check passes.
"""

import hashlib
import re
import struct
import sys

GRAN = 0x1000
SRC_KERNEL = 0x90000000
SRC_DTB = 0x91000000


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
    files = {
        SRC_KERNEL: open(kernel_path, "rb").read(),
        SRC_DTB: open(dtb_path, "rb").read(),
    }

    ok = True

    def check(cond, what):
        nonlocal ok
        print(("ok: " if cond else "FAIL: ") + what)
        if not cond:
            ok = False

    # --- replay the measured steps in the log's order ----
    rim = bytes(32)
    events = []
    for line in log.splitlines():
        m = re.search(r"CCALINUX RIPAS base=(0x[0-9a-f]+) top=(0x[0-9a-f]+)",
                      line)
        if m:
            events.append(("ripas", int(m.group(1), 16),
                           int(m.group(2), 16)))
            continue
        m = re.search(r"CCALINUX MEASURED src=(0x[0-9a-f]+) ipa=(0x[0-9a-f]+)"
                      r" pages=(0x[0-9a-f]+)", line)
        if m:
            events.append(("data", int(m.group(1), 16),
                           int(m.group(2), 16), int(m.group(3), 16)))
            continue
        m = re.search(r"CCALINUX UNMEASURED pages=(0x[0-9a-f]+)", line)
        if m:
            events.append(("unmeasured", int(m.group(1), 16)))
            continue
        m = re.search(r"CCALINUX REC flags=(0x[0-9a-f]+) pc=(0x[0-9a-f]+)"
                      r" gprs0=(0x[0-9a-f]+)", line)
        if m:
            events.append(("rec", int(m.group(1), 16),
                           int(m.group(2), 16), int(m.group(3), 16)))
            continue

    kinds = [e[0] for e in events]
    check("ripas" in kinds, "model saw at least one RIPAS step")
    check(kinds.count("data") == 2, "model saw both measured ranges")
    check(kinds.count("unmeasured") == 1, "model saw the unmeasured block")
    check(kinds.count("rec") == 1, "model saw the REC step")

    ram_top = max((e[2] for e in events if e[0] == "ripas"), default=0)
    measured_ipas = set()
    for e in events:
        if e[0] == "data":
            for i in range(e[3]):
                measured_ipas.add(e[2] + i * GRAN)

    for e in events:
        if e[0] == "ripas":
            _, base, top = e
            rim = hashlib.sha256(desc(rim, 2, [(0x50, u64(base)),
                                               (0x58, u64(top))])).digest()
        elif e[0] == "data":
            _, src, ipa, pages = e
            blob = files[src]
            for i in range(pages):
                page = blob[i * GRAN:(i + 1) * GRAN]
                page = page + bytes(GRAN - len(page))
                content = hashlib.sha256(page).digest()
                rim = hashlib.sha256(desc(rim, 0, [(0x50, u64(ipa + i * GRAN)),
                                                   (0x58, u64(1)),
                                                   (0x60, content)])).digest()
        elif e[0] == "unmeasured":
            _, count = e
            seen = 0
            for pg in range(ram_top // GRAN):
                ipa = pg * GRAN
                if ipa in measured_ipas:
                    continue
                rim = hashlib.sha256(desc(rim, 0, [(0x50, u64(ipa)),
                                                   (0x58, u64(0)),
                                                   (0x60, bytes(32))])).digest()
                seen += 1
            check(seen == count,
                  "model expanded the unmeasured block to the "
                  "payload's count (%d)" % seen)
        else:
            _, flags, pc, gprs0 = e
            params = bytearray(0x1000)
            struct.pack_into("<Q", params, 0x000, flags)
            struct.pack_into("<Q", params, 0x200, pc)
            struct.pack_into("<Q", params, 0x300, gprs0)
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

    print("rim-model: " + ("ALL PASS" if ok else "FAILURES"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
