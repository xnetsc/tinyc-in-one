#!/bin/bash
# Acceptance suite for the PCIe host bridge surface of the
# platform library (tinycplat-pci.h): for every architecture a
# bare flat program boots under qemu-system with a real PCIe
# device attached (qemu's edu device: MMIO + DMA engine + MSI,
# behind a PCIe-to-PCI bridge on x86/q35, directly on the gpex
# root bus on arm/riscv virt; a virtio-blk-pci rides along as
# the MSI-X configuration sample), enumerates it, maps its
# BAR, proves MMIO against it, runs a DMA round trip through
# it and takes its interrupt through the library IRQ machinery.
#
# Staging is the same layout as tests/tinycplat (see that
# script's header): per-architecture test compilers built from
# this tree stage libtinycplat.a (now including the PCIe
# translation unit), flatstart.o and libtcc1.a under
#   <stage>/lib, headers under <stage>/include[-libc].
#
# Exit paths (the stub reports the payload's return value):
#   x86_64:  isa-debug-exit - qemu exits with (rc << 1) | 1
#   aarch64: semihosting SYS_EXIT - qemu exits with rc
#   riscv64: virt test finisher - qemu exits with rc
# The payload returns 0 only after printing PCI-OK; every
# failing step has its own nonzero code (see pci.c).
#
# A missing qemu-system or cross assembler for an architecture
# is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/pci
PLAT=$ROOT/tests/tinycplat
WORK=$ROOT/build/pci-tests
STAGE=$WORK/stage
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

# ----------------------------------------------------------------
# staging (mirrors tests/tinycplat/run_tests.sh, plus the PCIe TU)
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
    (cd vendor-tinycc && make "cross-$ct-none" >/dev/null 2>&1) \
        || { say_fail "$name: libtcc1 build"; return 1; }
    cp "vendor-tinycc/$ct-none-libtcc1.a" "$sroot/lib/libtcc1.a" \
        || { say_fail "$name: libtcc1 stage"; return 1; }
    "$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
        || { say_fail "$name: flatstart build"; return 1; }
    local objs="" f
    for f in tinycplat "tinycplat-$name" tinycplat-pci; do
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
    say_ok "$name: stage built (libtinycplat.a with PCIe TU)"
    return 0
}

link_payload() {
    local name=$1 base=$2
    "$STAGE/tcc-$name-none" "$TD/pci.c" -Wl,-Ttext=$base \
        -o "$WORK/$name-pci.bin" 2>"$WORK/$name-pci.linklog"
}

# ----------------------------------------------------------------
# x86_64: BIOS boot on q35, edu behind a PCIe-to-PCI bridge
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
    # SeaBIOS's AHCI path (the q35 disk lands on it) refuses to
    # read the boot sector of a sub-cylinder-sized image; pad
    # the disk to a mundane size - the stub reads only the
    # sectors it needs either way.
    truncate -s 16M "$img"
}

run_x86() {
    local img="$WORK/x86_64-pci.img" log="$WORK/x86_64-pci.serial"
    build_x86_image "$WORK/x86_64-pci.bin" "$img" \
        || { say_fail "x86_64: disk image build"; return; }
    timeout 60 qemu-system-x86_64 -machine q35 -m 256 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -drive file="$WORK/blk.img",format=raw,if=none,id=blk0 \
        -device pcie-pci-bridge,id=br0 \
        -device edu,bus=br0,dma_mask=0xFFFFFFFFFFFF \
        -device virtio-blk-pci,drive=blk0 \
        -serial file:"$log" -display none \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 1 ]; then
        say_fail "x86_64: qemu exit $rc, want 1 (payload rc 0); serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -40
    elif ! grep -q "PCI-OK" "$log"; then
        say_fail "x86_64: marker PCI-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -40
    else
        say_ok "x86_64: PCI-OK (enumerate/BAR/MMIO/DMA/MSI all proven)"
    fi
}

run_aarch64() {
    local log="$WORK/aarch64-pci.serial"
    timeout 60 qemu-system-aarch64 -machine virt,gic-version=2,highmem=off \
        -cpu cortex-a57 -m 256 \
        -kernel "$WORK/a64-stub.bin" \
        -device loader,file="$WORK/aarch64-pci.bin",addr=0x40100000 \
        -drive file="$WORK/blk.img",format=raw,if=none,id=blk0 \
        -device edu,dma_mask=0xFFFFFFFFFFFF \
        -device virtio-blk-pci,drive=blk0 \
        -serial file:"$log" -display none -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "aarch64: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -40
    elif ! grep -q "PCI-OK" "$log"; then
        say_fail "aarch64: marker PCI-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -40
    else
        say_ok "aarch64: PCI-OK (enumerate/BAR/MMIO/DMA/MSI all proven)"
    fi
}

run_riscv64() {
    local log="$WORK/riscv64-pci.serial"
    timeout 60 qemu-system-riscv64 -machine virt -cpu rv64 -m 256 \
        -bios none -kernel "$WORK/rv-stub.bin" \
        -device loader,file="$WORK/riscv64-pci.bin",addr=0x80200000 \
        -drive file="$WORK/blk.img",format=raw,if=none,id=blk0 \
        -device edu,dma_mask=0xFFFFFFFFFFFF \
        -device virtio-blk-pci,drive=blk0 \
        -serial file:"$log" -display none \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "riscv64: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -40
    elif ! grep -q "PCI-OK" "$log"; then
        say_fail "riscv64: marker PCI-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -40
    else
        say_ok "riscv64: PCI-OK (enumerate/BAR/MMIO/DMA/INTx all proven)"
    fi
}

# ----------------------------------------------------------------

mkdir -p "$WORK" "$STAGE"
dd if=/dev/zero of="$WORK/blk.img" bs=1M count=4 2>/dev/null

# the test compilers are built from vendor-tinycc/tcc.c, which
# needs the configure-generated files of that tree; generate
# them once when a clean checkout does not have them yet
if [ ! -f vendor-tinycc/tccdefs_.h ] || [ ! -f vendor-tinycc/config.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null 2>&1 && make >/dev/null 2>&1) \
        || say_fail "vendor-tinycc: configure/build for generated files"
fi

build_stage x86_64   -DTCC_TARGET_X86_64   x86_64 \
    tinycplat-x86_64-ops tinycplat-x86_64-vectors || true
build_stage aarch64  -DTCC_TARGET_ARM64    arm64 \
    tinycplat-aarch64-ops tinycplat-aarch64-vectors || true
build_stage riscv64  -DTCC_TARGET_RISCV64  riscv64 \
    tinycplat-riscv64-ops tinycplat-riscv64-trap tinycplat-pci-riscv64 || true

link_payload x86_64   0x100000   || say_fail "x86_64: flat link: $(cat "$WORK/x86_64-pci.linklog")"
link_payload aarch64  0x40100000 || say_fail "aarch64: flat link: $(cat "$WORK/aarch64-pci.linklog")"
link_payload riscv64  0x80200000 || say_fail "riscv64: flat link: $(cat "$WORK/riscv64-pci.linklog")"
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
    run_x86
    run_aarch64
    run_riscv64
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "pci: ALL PASS"
else
    echo "pci: FAILURES (see above)"
fi
exit $FAIL
