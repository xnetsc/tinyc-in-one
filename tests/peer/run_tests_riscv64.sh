#!/bin/bash
# Acceptance suite for the service component's peer seat on
# riscv64 (tinycsvc-peer.h): the M-mode entry stub partitions
# one machine between the flat program and the service
# Linux - equals, side by side, no hypervisor - and the two
# run the channel, the CPU and memory handovers, and the
# service's self-restart between them.  Same design, same
# interface shapes and same checks as the aarch64 suite
# (run_tests.sh); only the partitioner (the riscv64 stub in
# place of UEFI/AAVMF), the doorbell (CLINT MSIP in place of
# GIC SPI lines) and the payload addresses differ.
#
# Two riscv64 payloads boot through the stub (-bios none,
# the stub loaded as the kernel image, the plan, the
# service image and the payload placed by loader devices):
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
#     boots over one reserved-area disk - a fresh take,
#     the restore, the decided continue, the two tamper
#     refusals, the boot-time restore and the cross-image
#     refusal, and the unregistered-decision default.
#
# A missing tool is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/peer
WORK=$ROOT/build/peer-tests-riscv64
STAGE=$WORK/stage
SROOT=$STAGE/riscv64
CC=$STAGE/tcc-riscv64-none
SVC_IMG_SRC=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-riscv64-peer-none.img}
PLAN_SRC=${PEER_PLAN:-$HOME/workspace/envs/linux-svc/out/peerplan-riscv64.bin}
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

QEMU=${TINYC_QEMU_RISCV64:-$(command -v qemu-system-riscv64 || true)}
if [ -z "$QEMU" ] && [ -x "$HOME/workspace/envs/qemu-shim-bin/qemu-system-riscv64" ]; then
    QEMU="$HOME/workspace/envs/qemu-shim-bin/qemu-system-riscv64"
fi
[ -n "$QEMU" ] && [ -x "$QEMU" ] \
    || say_named "qemu-system-riscv64 missing - suite not run here; install qemu-system-misc or set TINYC_QEMU_RISCV64 and run this script"
for t in mkfs.vfat mcopy mdir mtype mkfs.ext4 debugfs \
         mkntfs ntfscat python3 riscv64-linux-gnu-gcc \
         riscv64-linux-gnu-objcopy; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here; install dosfstools, mtools, e2fsprogs, ntfs-3g, gcc-riscv64-linux-gnu and run this script"
done
[ $FAIL -eq 0 ] || { echo "peer-riscv64: FAILURES (see above)"; exit 1; }

if [ ! -f "$SVC_IMG_SRC" ] || [ ! -f "$PLAN_SRC" ]; then
    bash "$ROOT/service-image/build-peer-image-riscv64.sh" \
        || say_fail "peer service image build (riscv64)"
fi
[ -f "$SVC_IMG_SRC" ] || say_fail "peer service image $SVC_IMG_SRC missing"
[ -f "$PLAN_SRC" ] || say_fail "partition plan $PLAN_SRC missing"
[ $FAIL -eq 0 ] || { echo "peer-riscv64: FAILURES (see above)"; exit 1; }

# ----------------------------------------------------------------
# staging: the riscv64 test sysroot, with the peer service
# machine in the platform archive in place of the nested
# seat's machine (the client and the protocol are the same
# units in both seats)
# ----------------------------------------------------------------

mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc" \
         "$WORK/obj"
if [ ! -x "$CC" ]; then
    gcc -O2 -w -o "$CC" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_RISCV64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || say_fail "riscv64: test compiler build"
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
cp -r freestanding-include/sys "$SROOT/include-libc/"
(cd vendor-tinycc && make cross-riscv64-none >/dev/null 2>&1) \
    || say_fail "riscv64: libtcc1 build"
cp vendor-tinycc/riscv64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || say_fail "riscv64: libtcc1 stage"
"$CC" -c vendor-tinycc/lib/flatstart.c -o "$SROOT/lib/flatstart.o" \
    || say_fail "riscv64: flatstart build"
objs=""
for f in tinycplat tinycplat-riscv64 tinycplat-pci \
         tinycplat-display tinycplat-display-font \
         tinycplat-stdio tinycplat-stdio-fmt \
         tinycvirt tinycvirt-riscv64 tinycvirt-pt-riscv64 \
         tinycplat-heap tinycplat-wq \
         tinycvirt-svc tinycvirt-svc-peer-riscv64 \
         tinycsvc-peer-riscv64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib \
        || say_fail "riscv64: $f.c build"
    objs="$objs $WORK/obj/$f.o"
done
for f in tinycplat-riscv64-ops tinycplat-riscv64-trap \
         tinycvirt-riscv64-ops tinycvirt-riscv64-trap \
         tinycplat-pci-riscv64 \
         tinycsvc-peer-riscv64-ops; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || say_fail "riscv64: $f.s build"
    objs="$objs $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $objs \
    || say_fail "riscv64: libtinycplat archive"
# the deployment pair is staged under the names the linker
# looks up, exactly as the aarch64 peer suite stages its pair
cp "$SVC_IMG_SRC" "$SROOT/lib/service-riscv64-peer-none.img" \
    || say_fail "riscv64: service image stage"
cp "$PLAN_SRC" "$SROOT/lib/peerplan-riscv64.bin" \
    || say_fail "riscv64: peerplan stage"
[ $FAIL -eq 0 ] && say_ok "riscv64: stage built (libtinycplat.a with the peer service machine, peer image in the library path)"

# ----------------------------------------------------------------
# payloads (linked at the plan's flat payload base)
# ----------------------------------------------------------------

"$CC" "$ROOT/tests/stdio/stdio.c" "$ROOT/tests/svc/svc_shim.c" \
    -I"$ROOT/tests/stdio" -I"$ROOT/tests/svc" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0xA0100000 -o "$WORK/riscv64-stdio.bin" \
    2>"$WORK/stdio.linklog" \
    || say_fail "stdio payload link: $(cat "$WORK/stdio.linklog")"
"$CC" "$TD/peer_riscv.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0xA0100000 -o "$WORK/riscv64-peer.bin" \
    2>"$WORK/peer.linklog" \
    || say_fail "peer payload link: $(cat "$WORK/peer.linklog")"
"$CC" "$ROOT/tests/svc/snap.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0xA0100000 -o "$WORK/riscv64-snap.bin" \
    2>"$WORK/snap.linklog" \
    || say_fail "snap payload link: $(cat "$WORK/snap.linklog")"
"$CC" "$ROOT/tests/svc/snapdef.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0xA0100000 -o "$WORK/riscv64-snapdef.bin" \
    2>"$WORK/snapdef.linklog" \
    || say_fail "snapdef payload link: $(cat "$WORK/snapdef.linklog")"
[ $FAIL -eq 0 ] && say_ok "payloads linked"

# ----------------------------------------------------------------
# the entry stub and the fixtures
# ----------------------------------------------------------------

# The stub is built with the system cross compiler, not the
# staged TCC: it is the partitioner, written against raw
# CSR encodings the TCC assembler does not take, and it must
# not be PIE (a bare image has no GOT loader).
# -fno-stack-protector is spelled out: some cross gcc
# builds default the protector on, and a bare image has
# no __stack_chk_guard provider.
riscv64-linux-gnu-gcc -march=rv64imac_zicsr_zifencei -mabi=lp64 \
    -mcmodel=medany -fno-pic -fno-pie -nostdlib -nostartfiles \
    -ffreestanding -fno-builtin -fno-stack-protector \
    -I"$ROOT/vendor-tinycc/lib" -I"$ROOT/vendor-tinycc/include" \
    -I"$ROOT/freestanding-include" \
    -T "$TD/stubs/riscv64-peer-stub.ld" \
    "$TD/stubs/riscv64-peer-stub.S" "$TD/stubs/riscv64-peer-stub.c" \
    -o "$WORK/stub-riscv64.elf" \
    || say_fail "riscv64 peer stub build"
riscv64-linux-gnu-objcopy -O binary "$WORK/stub-riscv64.elf" \
    "$WORK/stub-riscv64.bin" \
    || say_fail "riscv64 peer stub objcopy"
cp "$SVC_IMG_SRC" "$WORK/service-riscv64-peer.img" \
    || say_fail "riscv64: service image stage"
cp "$PLAN_SRC" "$WORK/peerplan-riscv64.bin" \
    || say_fail "riscv64: partition plan stage"

python3 "$ROOT/tests/svc/gen_fixtures.py" "$WORK/fx" \
    || say_fail "fixture build"

# the snapshot suite's cross-image leg needs a second
# service image whose identity differs from the shipped
# one: the same build with a different peer marker (the
# marker is part of the full stage's core, so the identity
# the build stamps differs), into its own output directory
mkdir -p "$WORK/variant-out"
PEER_MARKER_TEXT="tinyc service image, peer seat (snapshot suite variant)" \
SVC_OUT="$WORK/variant-out" \
    bash "$ROOT/service-image/build-peer-image-riscv64.sh" \
    > "$WORK/variant-build.log" 2>&1 \
    || { say_fail "variant peer image build (see variant-build.log)";
         echo "--- variant-build.log ---";
         cat "$WORK/variant-build.log"; }
[ $FAIL -eq 0 ] && say_ok "stub, fixtures and variant image built"

# ----------------------------------------------------------------
# runs
# ----------------------------------------------------------------

if [ $FAIL -eq 0 ]; then
    TINYC_QEMU_RISCV64="$QEMU" \
        python3 "$TD/drive_riscv64.py" stdio "$WORK" \
        || FAIL=1
    TINYC_QEMU_RISCV64="$QEMU" \
        python3 "$TD/drive_riscv64.py" peer "$WORK" \
        || FAIL=1
    TINYC_QEMU_RISCV64="$QEMU" \
        python3 "$TD/drive_riscv64.py" snap "$WORK" \
        || FAIL=1
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "peer-riscv64: ALL PASS"
else
    echo "peer-riscv64: FAILURES (see above)"
fi
exit $FAIL
