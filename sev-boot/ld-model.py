#!/usr/bin/env python3
# Independent model of the SEV-SNP launch digest, written from
# the AMD SEV-SNP firmware ABI's launch-digest description for
# the round-159 acceptance tests.  This is a test artifact,
# not shipped code: its only job is to be a second, separate
# implementation the shared C implementation is checked
# against, page sequence by page sequence.
#
# Usage: ld-model.py <seqfile>
#   seqfile lines: <page_type_decimal> <gpa_hex> <pagefile|ZERO>
# Output: the final launch digest as hex on stdout.
import hashlib
import struct
import sys

PAGE = 4096


def ld_add(ld, page_type, gpa, contents):
    if contents is None:
        contents = b"\x00" * PAGE
    assert len(contents) == PAGE
    content_hash = hashlib.sha384(contents).digest()
    info = bytearray()
    info += ld                      # DIGEST_CUR, 48 bytes
    info += content_hash            # CONTENTS, 48 bytes
    info += struct.pack("<H", 0x70)  # LENGTH
    info += struct.pack("B", page_type)
    info += struct.pack("B", 0)     # IMI_PAGE
    info += struct.pack("B", 0)     # VMPL3_PERMS
    info += struct.pack("B", 0)     # VMPL2_PERMS
    info += struct.pack("B", 0)     # VMPL1_PERMS
    info += struct.pack("B", 0)     # reserved
    info += struct.pack("<Q", gpa)  # GPA
    assert len(info) == 0x70
    return hashlib.sha384(bytes(info)).digest()


def main():
    ld = b"\x00" * 48
    with open(sys.argv[1]) as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            ptype, gpa, src = line.split()
            contents = None
            if src != "ZERO":
                with open(src, "rb") as pf:
                    contents = pf.read()
            ld = ld_add(ld, int(ptype), int(gpa, 16), contents)
    print(ld.hex())


if __name__ == "__main__":
    main()
