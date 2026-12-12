#!/bin/sh
# Example 05: a bare-metal (cpu-only) program.
#
# 1. Compile payload.c with the x86_64-none compiler. The
#    payload references the virtualization surface, so the
#    link forms a deployment unit: the compiler copies the
#    target's peer service image and its partition plan
#    next to the output binary; the entry stub starts the
#    service from the plan when the unit boots.
# 2. Pack the flat binary into a BIOS disk image behind the
#    repository's boot stubs (tests/tinycplat/stubs - the
#    stubs are part of the repository, not of this package)
#    and boot it under qemu-system-x86_64; the payload's
#    serial output is captured to serial.log.
set -eu
cd "$(dirname "$0")"
rm -f payload.bin service-x86_64-peer-none.img peerplan-x86_64.bin
if [ -n "${TINYC_NONE_DIST:-}" ]; then
    # A dist is self-contained (its sysroot carries the service
    # pair), so its bare compiler binary forms the deployment
    # unit on its own. The package layout carries the compiler
    # as toolchain/<target>/tinyc; a build dist root carries it
    # as bin/tinyc. Accept either.
    if [ -x "$TINYC_NONE_DIST/tinyc" ]; then
        TINYC="$TINYC_NONE_DIST/tinyc"
    elif [ -x "$TINYC_NONE_DIST/bin/tinyc" ]; then
        TINYC="$TINYC_NONE_DIST/bin/tinyc"
    else
        echo "x86_64-none compiler not found under $TINYC_NONE_DIST (looked for tinyc and bin/tinyc)" >&2
        exit 1
    fi
    "$TINYC" payload.c -Wl,-Ttext=0x100000 -o payload.bin
else
    # Through the package the compile goes through the API
    # (../run-cli.js): the payload references the service
    # surface, so the link needs the service pair beside the
    # output - the API fetches that component on demand and the
    # compiler places it. The bare compiler binary cannot do
    # this under the component packaging.
    PKG=${TINYC_PKG:-$(cd ../.. && pwd)}
    node ../run-cli.js "$PKG" x86_64-none -- \
        payload.c -Wl,-Ttext=0x100000 -o payload.bin
fi
echo "deployment unit:"
ls -l payload.bin service-x86_64-peer-none.img peerplan-x86_64.bin

STUBS=${TINYC_STUBS:-}
if [ -z "$STUBS" ]; then
    for cand in ../../../tests/tinycplat/stubs; do
        [ -d "$cand" ] && STUBS="$cand"
    done
fi
[ -n "$STUBS" ] || { echo "boot stubs not found (set TINYC_STUBS)" >&2; exit 1; }

WORK=$(mktemp -d)
as --32 --defsym STAGE2_SECTORS=16 -o "$WORK/stage1.o" "$STUBS/x86-stage1.S"
ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/stage1.elf" "$WORK/stage1.o"
objcopy -O binary "$WORK/stage1.elf" "$WORK/stage1.bin"
as --32 -o "$WORK/stage2.o" "$STUBS/x86-stage2.S"
ld -m elf_i386 -Ttext 0x7E00 -o "$WORK/stage2.elf" "$WORK/stage2.o"
objcopy -O binary "$WORK/stage2.elf" "$WORK/stage2.bin"
cp "$WORK/stage1.bin" boot.img
dd if="$WORK/stage2.bin" of=boot.img bs=512 seek=1 conv=notrunc 2>/dev/null
psz=$(stat -c %s payload.bin)
psec=$(( (psz + 511) / 512 ))
dd if=/dev/zero of=boot.img bs=512 seek=$((1 + 16)) count=0 2>/dev/null
dd if=payload.bin of=boot.img bs=512 seek=$((1 + 16)) conv=notrunc 2>/dev/null
python3 - boot.img "$psec" $((1 + 16)) "$psz" <<'PYEOF'
import struct, sys
img, psec, plba, psz = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
with open(img, "r+b") as f:
    f.seek(512 + 4)
    f.write(struct.pack("<H", psec))
    f.write(struct.pack("<H", plba))
    f.write(struct.pack("<I", psz))
PYEOF

set +e
timeout 30 qemu-system-x86_64 -machine pc -m 32 \
    -drive file=boot.img,format=raw,if=ide -boot order=c \
    -serial file:serial.log -display none \
    -device isa-debug-exit,iobase=0x501,iosize=0x04 \
    -no-reboot >/dev/null 2>&1
rc=$?
set -e
echo "qemu exit: $rc (isa-debug-exit encodes payload rc 0 as 1)"
echo "--- serial output ---"
cat serial.log
grep -q "flat: done" serial.log
