#!/bin/bash
# Acceptance suite for the service component's peer seat
# on x86_64 (tinycsvc-peer.h): the entry stub partitions
# one machine between the flat program and the service
# Linux - equals, side by side, no hypervisor - and the
# two run the channel, the CPU and memory handovers, and
# the service's self-restart between them.
#
# The x86_64 twin of run_tests.sh (which is the aarch64
# seat's): two x86_64 payloads boot through the UEFI stub
# under OVMF on a 4-vCPU q35 machine:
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
#     only through the state sequence;
#   snap - the snapshot suite (tests/svc/snap.c and
#     snapdef.c, the aarch64 svc suite's payloads): six
#     boots over one reserved-area disk - the take, the
#     restore at the boot decision, the decided full boot,
#     the header and image tamper refusals, the
#     cross-image refusal, and the unregistered-callback
#     default - each boot ending in the payload's own
#     exit out of the machine.
#
# A missing tool is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/peer
WORK=$ROOT/build/peer-tests-x86
STAGE=$WORK/stage
SROOT=$STAGE/x86_64
CC=$STAGE/tcc-x86_64-none
SVC_IMG_SRC=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-x86_64-peer-none.img}
PLAN_SRC=${PEER_PLAN:-$HOME/workspace/envs/linux-svc/out/peerplan-x86_64.bin}
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

for t in qemu-system-x86_64 \
         mkfs.vfat mcopy mdir mtype mkfs.ext4 debugfs \
         mkntfs ntfscat python3; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here; install qemu-system-x86, dosfstools, mtools, e2fsprogs, ntfs-3g and run this script"
done
UEFI_CLANG=$(command -v clang || true)
UEFI_LLD=$(command -v lld-link || true)
if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/wasi-sdk-25/bin/lld-link" ]; then
    UEFI_LLD="$HOME/workspace/envs/wasi-sdk-25/bin/lld-link"
fi
if [ -z "$UEFI_CLANG" ] && [ -x "$HOME/workspace/envs/tool-shims/clang" ]; then
    UEFI_CLANG="$HOME/workspace/envs/tool-shims/clang"
fi
if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/tool-shims/lld-link" ]; then
    UEFI_LLD="$HOME/workspace/envs/tool-shims/lld-link"
fi
if [ -z "$UEFI_CLANG" ] || [ -z "$UEFI_LLD" ]; then
    say_named "clang or lld-link missing - UEFI stub not built here; install clang + lld and run this script"
fi
if [ ! -f /usr/share/OVMF/OVMF_CODE_4M.fd ] \
    || [ ! -f /usr/share/OVMF/OVMF_VARS_4M.fd ]; then
    say_named "OVMF firmware missing - suite not run here; install ovmf and run this script"
fi
[ $FAIL -eq 0 ] || { echo "peer-x86: FAILURES (see above)"; exit 1; }

if [ ! -f "$SVC_IMG_SRC" ] || [ ! -f "$PLAN_SRC" ]; then
    PATH="$HOME/workspace/envs/host-tools/usr/bin:$PATH" \
        bash "$ROOT/service-image/build-peer-image-x86_64.sh" \
        || say_fail "peer service image build"
fi
[ -f "$SVC_IMG_SRC" ] || say_fail "peer service image $SVC_IMG_SRC missing"
[ -f "$PLAN_SRC" ] || say_fail "partition plan $PLAN_SRC missing"
[ $FAIL -eq 0 ] || { echo "peer-x86: FAILURES (see above)"; exit 1; }

# ----------------------------------------------------------------
# staging: the x86_64 test sysroot, with the peer service
# machine in the platform archive in place of the nested
# seat's machine (the client and the protocol are the same
# units in both seats)
# ----------------------------------------------------------------

mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc" \
         "$WORK/obj"
if [ ! -x "$CC" ]; then
    gcc -O2 -w -o "$CC" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_X86_64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || say_fail "x86_64: test compiler build"
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
cp -r freestanding-include/sys "$SROOT/include-libc/"
(cd vendor-tinycc && make cross-x86_64-none >/dev/null 2>&1) \
    || say_fail "x86_64: libtcc1 build"
cp vendor-tinycc/x86_64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || say_fail "x86_64: libtcc1 stage"
"$CC" -c vendor-tinycc/lib/flatstart.c -o "$SROOT/lib/flatstart.o" \
    || say_fail "x86_64: flatstart build"
objs=""
for f in tinycplat tinycplat-x86_64 tinycplat-pci \
         tinycplat-display tinycplat-display-font \
         tinycplat-stdio tinycplat-stdio-fmt \
         tinycvirt tinycvirt-x86_64 tinycvirt-pt-x86_64 \
         tinycplat-heap tinycplat-wq \
         tinycvirt-svc tinycvirt-svc-peer-x86_64 \
         tinycsvc-peer-x86_64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib \
        || say_fail "x86_64: $f.c build"
    objs="$objs $WORK/obj/$f.o"
done
for f in tinycplat-x86_64-ops tinycplat-x86_64-vectors \
         tinycvirt-x86_64-ops tinycsvc-peer-x86_64-ops; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || say_fail "x86_64: $f.s build"
    objs="$objs $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $objs \
    || say_fail "x86_64: libtinycplat archive"
cp "$SVC_IMG_SRC" "$SROOT/lib/service-x86_64-peer-none.img" \
    || say_fail "x86_64: service image stage"
cp "$PLAN_SRC" "$SROOT/lib/peerplan-x86_64.bin" \
    || say_fail "x86_64: peerplan stage"
[ $FAIL -eq 0 ] && say_ok "x86_64: stage built (libtinycplat.a with the peer service machine, peer image in the library path)"

# ----------------------------------------------------------------
# payloads (linked at the plan's flat payload base)
# ----------------------------------------------------------------

"$CC" "$ROOT/tests/stdio/stdio.c" "$ROOT/tests/svc/svc_shim.c" \
    -I"$ROOT/tests/stdio" -I"$ROOT/tests/svc" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-stdio.bin" \
    2>"$WORK/stdio.linklog" \
    || say_fail "stdio payload link: $(cat "$WORK/stdio.linklog")"
"$CC" "$TD/peer.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-peer.bin" \
    2>"$WORK/peer.linklog" \
    || say_fail "peer payload link: $(cat "$WORK/peer.linklog")"
"$CC" "$ROOT/tests/svc/snap.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-snap.bin" \
    2>"$WORK/snap.linklog" \
    || say_fail "snap payload link: $(cat "$WORK/snap.linklog")"
"$CC" "$ROOT/tests/svc/snapdef.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-snapdef.bin" \
    2>"$WORK/snapdef.linklog" \
    || say_fail "snapdef payload link: $(cat "$WORK/snapdef.linklog")"
[ $FAIL -eq 0 ] && say_ok "payloads linked"

# ----------------------------------------------------------------
# the entry stub, the firmware, the fixtures, the ESPs
# ----------------------------------------------------------------

"$UEFI_CLANG" --target=x86_64-windows-msvc -ffreestanding \
    -fno-stack-protector -fno-builtin -nostdlib -O2 \
    -c "$ROOT/tests/tinycplat/stubs/uefi-stub.c" \
    -o "$WORK/uefi-stub.o" \
    || say_fail "uefi stub build (clang)"
"$UEFI_CLANG" --target=x86_64-windows-msvc -ffreestanding \
    -nostdlib \
    -c "$ROOT/tests/tinycplat/stubs/uefi-trampoline-x86_64.S" \
    -o "$WORK/uefi-tramp.o" \
    || say_fail "uefi trampoline build (clang)"
"$UEFI_LLD" /subsystem:efi_application /entry:efi_main \
    /out:"$WORK/BOOTX64.EFI" "$WORK/uefi-stub.o" \
    "$WORK/uefi-tramp.o" \
    || say_fail "uefi stub link (lld)"
cp /usr/share/OVMF/OVMF_VARS_4M.fd "$WORK/ovmf-vars.fd" \
    || say_fail "OVMF vars copy"

python3 "$ROOT/tests/svc/gen_fixtures.py" "$WORK/fx" \
    || say_fail "fixture build"

for mode in stdio peer; do
    python3 "$TD/make_esp.py" "$WORK/esp-$mode.img" \
        "EFI/BOOT/BOOTX64.EFI=$WORK/BOOTX64.EFI" \
        "EFI/BOOT/payload.bin=$WORK/x86_64-$mode.bin" \
        "EFI/BOOT/svcimg.bin=$SVC_IMG_SRC" \
        "EFI/BOOT/peerplan.bin=$PLAN_SRC" \
        || say_fail "$mode: ESP image build"
done

# the snapshot suite's cross-image leg needs a second
# service image whose identity differs from the shipped
# one: the same build with a different peer marker (the
# marker is part of the full stage's core, so the identity
# the build stamps differs), into its own output directory
mkdir -p "$WORK/variant-out"
PEER_MARKER_TEXT="tinyc service image, peer seat (snapshot suite variant)" \
SVC_OUT="$WORK/variant-out" \
    bash "$ROOT/service-image/build-peer-image-x86_64.sh" \
    > "$WORK/variant-build.log" 2>&1 \
    || { say_fail "variant peer image build (see variant-build.log)";
         echo "--- variant-build.log ---";
         cat "$WORK/variant-build.log"; }
python3 "$TD/make_esp.py" "$WORK/esp-snap.img" \
    "EFI/BOOT/BOOTX64.EFI=$WORK/BOOTX64.EFI" \
    "EFI/BOOT/payload.bin=$WORK/x86_64-snap.bin" \
    "EFI/BOOT/svcimg.bin=$SVC_IMG_SRC" \
    "EFI/BOOT/peerplan.bin=$PLAN_SRC" \
    || say_fail "snap: ESP image build"
python3 "$TD/make_esp.py" "$WORK/esp-snapx.img" \
    "EFI/BOOT/BOOTX64.EFI=$WORK/BOOTX64.EFI" \
    "EFI/BOOT/payload.bin=$WORK/x86_64-snap.bin" \
    "EFI/BOOT/svcimg.bin=$WORK/variant-out/service-x86_64-peer-none.img" \
    "EFI/BOOT/peerplan.bin=$WORK/variant-out/peerplan-x86_64.bin" \
    || say_fail "snapx: ESP image build"
python3 "$TD/make_esp.py" "$WORK/esp-snapdef.img" \
    "EFI/BOOT/BOOTX64.EFI=$WORK/BOOTX64.EFI" \
    "EFI/BOOT/payload.bin=$WORK/x86_64-snapdef.bin" \
    "EFI/BOOT/svcimg.bin=$SVC_IMG_SRC" \
    "EFI/BOOT/peerplan.bin=$PLAN_SRC" \
    || say_fail "snapdef: ESP image build"
[ $FAIL -eq 0 ] && say_ok "stub, firmware, fixtures and ESPs built"

# ----------------------------------------------------------------
# runs
# ----------------------------------------------------------------

if [ $FAIL -eq 0 ]; then
    python3 "$TD/drive_x86.py" stdio "$WORK" "$WORK/esp-stdio.img" \
        || FAIL=1
    python3 "$TD/drive_x86.py" peer "$WORK" "$WORK/esp-peer.img" \
        || FAIL=1
    # the snapshot boots carry one more NVMe than the
    # legs above, which moves the ESP to another PCI
    # slot; the variables the earlier legs wrote only
    # name boot entries for their own topology, and the
    # firmware, finding none of them, falls through to
    # the shell instead of enumerating the new one (the
    # aarch64 svc suite's drive carries the same
    # re-copy for the same reason, round 248).  Start
    # the snapshot suite from the pristine variables so
    # the firmware enumerates this topology itself.
    cp /usr/share/OVMF/OVMF_VARS_4M.fd "$WORK/ovmf-vars.fd" \
        || say_fail "OVMF vars re-copy for the snapshot suite"
    python3 "$TD/drive_x86.py" snap "$WORK" - \
        || FAIL=1
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "peer-x86: ALL PASS"
else
    echo "peer-x86: FAILURES (see above)"
fi
exit $FAIL
