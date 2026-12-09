#!/usr/bin/env python3
"""Hand-build the two parser-probe ELF blobs:
   be64.so - ELF64, big-endian, PT_DYNAMIC with DT_NEEDED
             libbe.so.1 and DT_RUNPATH /be/lib
   le32.so - ELF32, little-endian, DT_NEEDED lib32.so.1
             and DT_RPATH /r32
They are inspect() fixtures only; nothing ever loads them.
"""
import struct
import sys
import os


def build(path, is64, big_endian, needed, tag2, tag2val):
    en = ">" if big_endian else "<"
    strtab = b"\x00"
    off_needed = len(strtab)
    strtab += needed.encode() + b"\x00"
    off_tag2 = len(strtab)
    strtab += tag2val.encode() + b"\x00"

    if is64:
        ehsize, phentsize, dynent = 64, 56, 16
    else:
        ehsize, phentsize, dynent = 52, 32, 8
    phoff = ehsize
    dynoff = phoff + 2 * phentsize
    dyn = b""
    entries = [(5, 0), (10, len(strtab)), (1, off_needed),
               (tag2, off_tag2), (0, 0)]
    strtab_addr = dynoff + len(entries) * dynent
    entries[0] = (5, strtab_addr)  # DT_STRTAB (vaddr == offset)
    for tag, val in entries:
        if is64:
            dyn += struct.pack(en + "qQ", tag, val)
        else:
            dyn += struct.pack(en + "iI", tag, val)
    total = strtab_addr + len(strtab)

    ident = bytearray(16)
    ident[0:4] = b"\x7fELF"
    ident[4] = 2 if is64 else 1
    ident[5] = 2 if big_endian else 1
    ident[6] = 1
    if is64:
        eh = struct.pack(en + "16sHHIQQQIHHHHHH", bytes(ident), 3,
                         0x3E, 1, 0, phoff, 0, 0, ehsize, phentsize,
                         2, 0, 0, 0)
        ph_load = struct.pack(en + "IIQQQQQQ", 1, 5, 0, 0, 0,
                              total, total, 0x1000)
        ph_dyn = struct.pack(en + "IIQQQQQQ", 2, 4, dynoff, dynoff,
                             dynoff, len(dyn), len(dyn), 8)
    else:
        eh = struct.pack(en + "16sHHIIIIIHHHHHH", bytes(ident), 3,
                         0x28, 1, 0, phoff, 0, 0, ehsize, phentsize,
                         2, 0, 0, 0)
        ph_load = struct.pack(en + "IIIIIIII", 1, 0, 0, 0, total,
                              total, 5, 0x1000)
        ph_dyn = struct.pack(en + "IIIIIIII", 2, dynoff, dynoff,
                             dynoff, len(dyn), len(dyn), 4, 4)
    blob = eh + ph_load + ph_dyn + dyn + strtab
    assert len(blob) == total, (len(blob), total)
    with open(path, "wb") as f:
        f.write(blob)


def main():
    outdir = sys.argv[1]
    os.makedirs(outdir, exist_ok=True)
    build(os.path.join(outdir, "be64.so"), True, True,
          "libbe.so.1", 29, "/be/lib")     # DT_RUNPATH
    build(os.path.join(outdir, "le32.so"), False, False,
          "lib32.so.1", 15, "/r32")        # DT_RPATH
    print("mkblobs: wrote be64.so and le32.so")


if __name__ == "__main__":
    main()
