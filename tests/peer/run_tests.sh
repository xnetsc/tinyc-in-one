#!/bin/bash
# Acceptance suite for the service component's peer seat
# (tinycsvc-peer.h): the entry stub partitions one machine
# between the flat program and the service Linux - equals,
# side by side, no hypervisor - and the two run the channel,
# the CPU and memory handovers, and the service's
# self-restart between them.
#
# Two aarch64 payloads boot through the UEFI stub under
# AAVMF on a 4-vCPU virt machine:
#
#   stdio - the round-151 acceptance payload, byte for byte
#     unmodified, bound at its testfs seam to the peer
#     channel backend: the printf / scanf / input battery
#     plus the file legs against the real FAT32 partition
#     on the service's own NVMe disk, verified afterwards
#     by decoding the disk image host-side;
#   peer - the peer surface itself: the descriptor, the
#     channel legs (files, DNS / TCP / UDP), the CPU
#     migration with work counters continuous across both
#     handovers, the frame-pool lending in both directions,
#     the daemon-kill leg, and the service kernel's
#     self-restart by kexec, watched from the flat side
#     only through the state sequence.
#
# A missing tool is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/peer
WORK=$ROOT/build/peer-tests
STAGE=$WORK/stage
SROOT=$STAGE/aarch64
CC=$STAGE/tcc-aarch64-none
SVC_IMG_SRC=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-aarch64-peer-none.img}
PLAN_SRC=${PEER_PLAN:-$HOME/workspace/envs/linux-svc/out/peerplan.bin}
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

for t in qemu-system-aarch64 \
         mkfs.vfat mcopy mdir mtype mkfs.ext4 debugfs \
         mkntfs ntfscat python3; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here; install qemu-system-arm, dosfstools, mtools, e2fsprogs, ntfs-3g and run this script"
done
UEFI_CLANG=$(command -v clang || true)
UEFI_LLD=$(command -v lld-link || true)
if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/wasi-sdk-25/bin/lld-link" ]; then
    UEFI_LLD="$HOME/workspace/envs/wasi-sdk-25/bin/lld-link"
fi
if [ -z "$UEFI_CLANG" ] || [ -z "$UEFI_LLD" ]; then
    say_named "clang or lld-link missing - UEFI stub not built here; install clang + lld and run this script"
fi
if [ ! -f /usr/share/AAVMF/AAVMF_CODE.fd ] \
    || [ ! -f /usr/share/AAVMF/AAVMF_VARS.fd ]; then
    say_named "AAVMF firmware missing - suite not run here; install qemu-efi-aarch64 and run this script"
fi
[ $FAIL -eq 0 ] || { echo "peer: FAILURES (see above)"; exit 1; }

if [ ! -f "$SVC_IMG_SRC" ] || [ ! -f "$PLAN_SRC" ]; then
    bash "$ROOT/service-image/build-peer-image.sh" \
        || say_fail "peer service image build"
fi
[ -f "$SVC_IMG_SRC" ] || say_fail "peer service image $SVC_IMG_SRC missing"
[ -f "$PLAN_SRC" ] || say_fail "partition plan $PLAN_SRC missing"
[ $FAIL -eq 0 ] || { echo "peer: FAILURES (see above)"; exit 1; }

# ----------------------------------------------------------------
# staging: the aarch64 test sysroot, with the peer service
# machine in the platform archive in place of the nested
# seat's machine (the client and the protocol are the same
# units in both seats)
# ----------------------------------------------------------------

mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc" \
         "$WORK/obj"
if [ ! -x "$CC" ]; then
    gcc -O2 -w -o "$CC" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_ARM64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || say_fail "aarch64: test compiler build"
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
cp -r freestanding-include/sys "$SROOT/include-libc/"
(cd vendor-tinycc && make cross-arm64-none >/dev/null 2>&1) \
    || say_fail "aarch64: libtcc1 build"
cp vendor-tinycc/arm64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || say_fail "aarch64: libtcc1 stage"
"$CC" -c vendor-tinycc/lib/flatstart.c -o "$SROOT/lib/flatstart.o" \
    || say_fail "aarch64: flatstart build"
objs=""
for f in tinycplat tinycplat-aarch64 tinycplat-pci \
         tinycplat-display tinycplat-display-font \
         tinycplat-stdio tinycplat-stdio-fmt \
         tinycvirt tinycvirt-aarch64 tinycvirt-pt-aarch64 \
         tinycplat-heap tinycplat-wq \
         tinycvirt-svc tinycvirt-svc-peer-aarch64 \
         tinycsvc-peer-aarch64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib \
        || say_fail "aarch64: $f.c build"
    objs="$objs $WORK/obj/$f.o"
done
for f in tinycplat-aarch64-ops tinycplat-aarch64-vectors \
         tinycvirt-aarch64-ops tinycvirt-aarch64-vectors \
         tinycsvc-peer-aarch64-ops; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || say_fail "aarch64: $f.s build"
    objs="$objs $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $objs \
    || say_fail "aarch64: libtinycplat archive"
cp "$SVC_IMG_SRC" "$SROOT/lib/service-aarch64-peer-none.img" \
    || say_fail "aarch64: service image stage"
cp "$PLAN_SRC" "$SROOT/lib/peerplan-aarch64.bin" \
    || say_fail "aarch64: peerplan stage"
[ $FAIL -eq 0 ] && say_ok "aarch64: stage built (libtinycplat.a with the peer service machine, peer image in the library path)"

# ----------------------------------------------------------------
# payloads (linked at the plan's flat payload base)
# ----------------------------------------------------------------

"$CC" "$ROOT/tests/stdio/stdio.c" "$ROOT/tests/svc/svc_shim.c" \
    -I"$ROOT/tests/stdio" -I"$ROOT/tests/svc" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x60100000 -o "$WORK/aarch64-stdio.bin" \
    2>"$WORK/stdio.linklog" \
    || say_fail "stdio payload link: $(cat "$WORK/stdio.linklog")"
"$CC" "$TD/peer.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x60100000 -o "$WORK/aarch64-peer.bin" \
    2>"$WORK/peer.linklog" \
    || say_fail "peer payload link: $(cat "$WORK/peer.linklog")"
[ $FAIL -eq 0 ] && say_ok "payloads linked"

# ----------------------------------------------------------------
# the entry stub, the firmware, the fixtures, the ESPs
# ----------------------------------------------------------------

"$UEFI_CLANG" --target=aarch64-windows-msvc -ffreestanding \
    -fno-stack-protector -fno-builtin -nostdlib -O2 \
    -c "$ROOT/tests/tinycplat/stubs/uefi-stub.c" \
    -o "$WORK/uefi-stub.o" \
    || say_fail "uefi stub build (clang)"
"$UEFI_CLANG" --target=aarch64-windows-msvc -ffreestanding \
    -nostdlib \
    -c "$ROOT/tests/tinycplat/stubs/uefi-trampoline-aarch64.S" \
    -o "$WORK/uefi-tramp.o" \
    || say_fail "uefi trampoline build (clang)"
"$UEFI_LLD" /subsystem:efi_application /entry:efi_main \
    /out:"$WORK/BOOTAA64.EFI" "$WORK/uefi-stub.o" \
    "$WORK/uefi-tramp.o" \
    || say_fail "uefi stub link (lld)"
cp /usr/share/AAVMF/AAVMF_CODE.fd "$WORK/aavmf-code.fd" \
    && cp /usr/share/AAVMF/AAVMF_VARS.fd "$WORK/aavmf-vars.fd" \
    && truncate -s 64M "$WORK/aavmf-code.fd" "$WORK/aavmf-vars.fd" \
    || say_fail "AAVMF flash copy"

python3 "$ROOT/tests/svc/gen_fixtures.py" "$WORK/fx" \
    || say_fail "fixture build"

for mode in stdio peer; do
    python3 "$TD/make_esp.py" "$WORK/esp-$mode.img" \
        "EFI/BOOT/BOOTAA64.EFI=$WORK/BOOTAA64.EFI" \
        "EFI/BOOT/payload.bin=$WORK/aarch64-$mode.bin" \
        "EFI/BOOT/svcimg.bin=$SVC_IMG_SRC" \
        "EFI/BOOT/peerplan.bin=$PLAN_SRC" \
        || say_fail "$mode: ESP image build"
done
[ $FAIL -eq 0 ] && say_ok "stub, firmware, fixtures and ESPs built"

# ----------------------------------------------------------------
# runs
# ----------------------------------------------------------------

if [ $FAIL -eq 0 ]; then
    python3 "$TD/drive.py" stdio "$WORK" "$WORK/esp-stdio.img" \
        || FAIL=1
    python3 "$TD/drive.py" peer "$WORK" "$WORK/esp-peer.img" \
        || FAIL=1
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "peer: ALL PASS"
else
    echo "peer: FAILURES (see above)"
fi
exit $FAIL
