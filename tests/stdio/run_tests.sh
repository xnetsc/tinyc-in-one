#!/bin/bash
# Acceptance suite for the platform library's stdio surface
# (tinycplat-stdio.h + the standard stdio / fcntl / unistd /
# dirent / sys/stat headers): for every architecture a bare
# flat program boots under qemu-system and
#   - prints the printf battery (full conversion set, exact
#     float formatting) to the console - serial AND display;
#     the harness compares the serial transcript verbatim
#     and proves the text reached the screen on a screendump;
#   - parses it back with the scanf family (asserted in the
#     payload, digested to the console);
#   - reads two lines the harness types into the serial line
#     through getchar / ungetc / fgets / fscanf(stdin);
#   - runs the file legs - fopen/fread/fseek/ftell, the fd
#     layer on the same objects, writes that must land, stat
#     against the fixture facts, directory enumeration -
#     over the suite's stand-in file-service backend
#     (testfs.c, a test fixture, not shipped surface), then
#     dumps the backing image over the serial line for the
#     harness to verify byte for byte.
#
# Staging mirrors tests/display: per-architecture test
# compilers stage libtinycplat.a (now including the stdio
# translation units), flatstart.o and libtcc1.a under
# <stage>/lib, headers under <stage>/include[-libc] - the
# include-libc copy includes the sys/ subtree.
#
# A missing qemu-system or cross assembler for an
# architecture is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/stdio
PLAT=$ROOT/tests/tinycplat
WORK=$ROOT/build/stdio-tests
STAGE=$WORK/stage
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

# ----------------------------------------------------------------
# staging (mirrors tests/display/run_tests.sh, plus stdio TUs)
# ----------------------------------------------------------------

build_stage() {
    local name=$1 tdef=$2 ct=$3
    shift 3
    local sroot=$STAGE/$name
    local cc=$STAGE/tcc-$name-none
    mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
             "$WORK/obj-$name"
    if [ ! -x "$cc" ]; then
        gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
            $tdef -DTARGETOS_NONE=1 \
            -DCONFIG_SYSROOT="\"$sroot\"" \
            -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
            -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
            -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
            -ldl -lm -lpthread \
            || { say_fail "$name: test compiler build"; return 1; }
    fi
    cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$sroot/include/"
    cp freestanding-include/*.h "$sroot/include-libc/"
    cp -r freestanding-include/sys "$sroot/include-libc/"
    (cd vendor-tinycc && make "cross-$ct-none" >/dev/null 2>&1) \
        || { say_fail "$name: libtcc1 build"; return 1; }
    cp "vendor-tinycc/$ct-none-libtcc1.a" "$sroot/lib/libtcc1.a" \
        || { say_fail "$name: libtcc1 stage"; return 1; }
    "$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
        || { say_fail "$name: flatstart build"; return 1; }
    local objs="" f
    for f in tinycplat "tinycplat-$name" tinycplat-pci \
             tinycplat-display tinycplat-display-font \
             tinycplat-stdio tinycplat-stdio-fmt; do
        "$cc" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj-$name/$f.o" \
            -Ivendor-tinycc/lib \
            || { say_fail "$name: $f.c build"; return 1; }
        objs="$objs $WORK/obj-$name/$f.o"
    done
    for f in "$@"; do
        "$cc" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj-$name/$f.o" \
            || { say_fail "$name: $f.s build"; return 1; }
        objs="$objs $WORK/obj-$name/$f.o"
    done
    ar rcs "$sroot/lib/libtinycplat.a" $objs \
        || { say_fail "$name: libtinycplat archive"; return 1; }
    say_ok "$name: stage built (libtinycplat.a with stdio TUs)"
    return 0
}

link_payload() {
    local name=$1 base=$2
    "$STAGE/tcc-$name-none" "$TD/stdio.c" "$TD/testfs.c" \
        -I"$TD" -I"$WORK" \
        "$STAGE/$name/lib/libtinycplat.a" \
        -Wl,-Ttext=$base \
        -o "$WORK/$name-stdio.bin" 2>"$WORK/$name-stdio.linklog"
}

# ----------------------------------------------------------------
# x86_64 disk image (same construction as tests/display)
# ----------------------------------------------------------------

STAGE2_SECTORS=16
build_x86_image() {
    local payload=$1 img=$2
    as --32 --defsym STAGE2_SECTORS=$STAGE2_SECTORS \
        -o "$WORK/stage1.o" "$PLAT/stubs/x86-stage1.S" || return 1
    ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/stage1.elf" "$WORK/stage1.o" \
        && objcopy -O binary "$WORK/stage1.elf" "$WORK/stage1.bin" || return 1
    [ "$(stat -c %s "$WORK/stage1.bin")" = 512 ] || return 1
    as --32 -o "$WORK/stage2.o" "$PLAT/stubs/x86-stage2.S" || return 1
    ld -m elf_i386 -Ttext 0x7E00 -o "$WORK/stage2.elf" "$WORK/stage2.o" \
        && objcopy -O binary "$WORK/stage2.elf" "$WORK/stage2.bin" || return 1
    local s2sz psec psz
    s2sz=$(stat -c %s "$WORK/stage2.bin")
    [ "$s2sz" -le $((STAGE2_SECTORS * 512)) ] || return 1
    psz=$(stat -c %s "$payload")
    psec=$(( (psz + 511) / 512 ))
    cp "$WORK/stage1.bin" "$img"
    dd if="$WORK/stage2.bin" of="$img" bs=512 seek=1 conv=notrunc 2>/dev/null
    dd if=/dev/zero of="$img" bs=512 seek=$((1 + STAGE2_SECTORS)) count=0 2>/dev/null
    dd if="$payload" of="$img" bs=512 seek=$((1 + STAGE2_SECTORS)) conv=notrunc 2>/dev/null
    python3 - "$img" "$psec" "$((1 + STAGE2_SECTORS))" "$psz" <<'EOF'
import struct, sys
img, psec, plba, psz = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
with open(img, "r+b") as f:
    f.seek(512 + 4)
    f.write(struct.pack("<H", psec))
    f.write(struct.pack("<H", plba))
    f.write(struct.pack("<I", psz))
EOF
    truncate -s 16M "$img"
}

# ----------------------------------------------------------------

mkdir -p "$WORK" "$STAGE"

if [ ! -f vendor-tinycc/tccdefs_.h ] || [ ! -f vendor-tinycc/config.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null 2>&1 && make >/dev/null 2>&1) \
        || say_fail "vendor-tinycc: configure/build for generated files"
fi

python3 "$TD/gen_image.py" "$WORK/tfs_image.bin" "$WORK/tfs_image.inc" \
    || say_fail "fixture image generation"

build_stage x86_64   -DTCC_TARGET_X86_64   x86_64 \
    tinycplat-x86_64-ops tinycplat-x86_64-vectors || true
build_stage aarch64  -DTCC_TARGET_ARM64    arm64 \
    tinycplat-aarch64-ops tinycplat-aarch64-vectors || true
build_stage riscv64  -DTCC_TARGET_RISCV64  riscv64 \
    tinycplat-riscv64-ops tinycplat-riscv64-trap tinycplat-pci-riscv64 || true

link_payload x86_64   0x100000   || say_fail "x86_64: flat link: $(cat "$WORK/x86_64-stdio.linklog")"
link_payload aarch64  0x40100000 || say_fail "aarch64: flat link: $(cat "$WORK/aarch64-stdio.linklog")"
link_payload riscv64  0x80200000 || say_fail "riscv64: flat link: $(cat "$WORK/riscv64-stdio.linklog")"
[ $FAIL -eq 0 ] && say_ok "all payloads linked against libtinycplat.a"

if command -v aarch64-linux-gnu-as >/dev/null && command -v qemu-system-aarch64 >/dev/null; then
    aarch64-linux-gnu-as -o "$WORK/a64-stub.o" "$PLAT/stubs/aarch64-stub.S" \
        && aarch64-linux-gnu-ld -Ttext 0x40080000 \
             -o "$WORK/a64-stub.elf" "$WORK/a64-stub.o" \
        && aarch64-linux-gnu-objcopy -O binary \
             "$WORK/a64-stub.elf" "$WORK/a64-stub.bin" \
        || say_fail "aarch64: stub build"
else
    say_named "aarch64: qemu-system-aarch64 or aarch64-linux-gnu binutils missing - architecture not run here; CI leg: install qemu-system-arm + gcc-aarch64-linux-gnu and run this script"
fi
if command -v riscv64-linux-gnu-as >/dev/null && command -v qemu-system-riscv64 >/dev/null; then
    riscv64-linux-gnu-as -o "$WORK/rv-stub.o" "$PLAT/stubs/riscv64-stub.S" \
        && riscv64-linux-gnu-ld -Ttext 0x80000000 \
             -o "$WORK/rv-stub.elf" "$WORK/rv-stub.o" \
        && riscv64-linux-gnu-objcopy -O binary \
             "$WORK/rv-stub.elf" "$WORK/rv-stub.bin" \
        || say_fail "riscv64: stub build"
else
    say_named "riscv64: qemu-system-riscv64 or riscv64-linux-gnu binutils missing - architecture not run here; CI leg: install qemu-system-misc + gcc-riscv64-linux-gnu and run this script"
fi
if ! command -v qemu-system-x86_64 >/dev/null; then
    say_named "x86_64: qemu-system-x86_64 missing - architecture not run here; CI leg: install qemu-system-x86 and run this script"
fi

if [ $FAIL -eq 0 ]; then
    build_x86_image "$WORK/x86_64-stdio.bin" "$WORK/x86_64-stdio.img" \
        || say_fail "x86_64: disk image build"
fi

if [ $FAIL -eq 0 ]; then
    python3 "$TD/drive.py" x86_64 "$WORK" || FAIL=1
    python3 "$TD/drive.py" aarch64 "$WORK" || FAIL=1
    python3 "$TD/drive.py" riscv64 "$WORK" || FAIL=1
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "stdio: ALL PASS"
else
    echo "stdio: FAILURES (see above)"
fi
exit $FAIL
