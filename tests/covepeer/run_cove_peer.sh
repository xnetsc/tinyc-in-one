#!/bin/bash
# Round 186: CoVE assistant in-place verification on the
# peer seat.
#
# The machine is partitioned by the boot chain, not by any
# program in it: QEMU's -kernel is the round's boot agent,
# which draws the partition in S-mode before either side
# starts - the service kernel (placed by loaders in its
# own partition) is started on hart 1 through SBI HSM with
# its own device tree, and hart 0 is handed to Salus with a
# device tree describing the flat partition alone.  Salus
# boots its host VM with this round's host payload
# (covesvc.c) as the host kernel; the payload enables the
# service switch with no image selected and drives the
# assistant face (tinycove.h) - create / load / init / run
# through the borrowed vCPU / destroy - with the TVM image
# served from the peer service beside it, over the channel
# the two share.  The guest markers are the direct drive's,
# at the direct drive's strength.
#
# Prerequisites (both live outside the repo, in the
# persistent envs directory):
#   SALUS_BIN  the bazel-built Salus ELF (default
#              ~/workspace/envs/cove/salus/bazel-bin/salus);
#              the run uses its flat image
#   QEMU10     the self-built QEMU 10.0.0 riscv64 binary
#              (default ~/workspace/envs/qemu-src-10.0.0/build/
#               qemu-system-riscv64)
# The peer service kernel is built and cached by
# build_peer_image.sh (~/workspace/envs/linux-covepeer).
# Missing prerequisites fail by name: the run is UNVERIFIED
# without them, never silently skipped.
#
# Exit status: 0 only when qemu exits 0 and the harness
# observed every stage of the round trip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
SD=$ROOT/tests/covesvc
PD=$ROOT/tests/covepeer
WORK=$ROOT/build/cove-peer
STAGE=$WORK/stage
SOCK=$WORK/serial.sock
LOG=$WORK/serial.log
SALUS_BIN=${SALUS_BIN:-$HOME/workspace/envs/cove/salus/bazel-bin/salus}
QEMU10=${QEMU10:-$HOME/workspace/envs/qemu-src-10.0.0/build/qemu-system-riscv64}
KERNEL_TREE=${KERNEL_TREE:-$HOME/workspace/envs/linux-covepeer/linux-6.6.58}
XGCC=riscv64-linux-gnu-gcc
XOBJCOPY=riscv64-linux-gnu-objcopy

fail() { echo "FAIL: $*"; exit 1; }

[ -x "$QEMU10" ] \
    || fail "QEMU 10.0.0 missing at $QEMU10 - the run is UNVERIFIED here"
[ -f "$SALUS_BIN" ] \
    || fail "Salus image missing at $SALUS_BIN - build it per the round CHECK; the run is UNVERIFIED here"
command -v python3 >/dev/null || fail "python3 missing"
command -v "$XGCC" >/dev/null || fail "$XGCC missing"

mkdir -p "$WORK"

# ---- Salus as a flat image for the generic loader ----
"$XOBJCOPY" -O binary "$SALUS_BIN" "$WORK/salus.bin" \
    || fail "salus objcopy"

# ---- the boot agent ----
"$XGCC" -O2 -ffreestanding -nostdlib -static -fno-stack-protector \
    -mcmodel=medany \
    -Wl,-T,"$PD/bootagent.ld" -Wl,-e,_start \
    "$PD/bootagent-entry.s" "$PD/bootagent.c" -lgcc \
    -o "$WORK/bootagent.elf" || fail "boot agent build"

# ---- stage the riscv64 test sysroot (run_tests.sh layout) ----
SROOT=$STAGE/riscv64
CC=$STAGE/tcc-riscv64-none
mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc" "$WORK/obj"
if [ ! -f vendor-tinycc/config.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null) \
        || fail "vendor-tinycc configure"
fi
if [ ! -f vendor-tinycc/tccdefs_.h ]; then
    make -C vendor-tinycc tccdefs_.h >/dev/null \
        || fail "vendor-tinycc tccdefs_.h"
fi
if [ ! -x "$CC" ]; then
    gcc -O2 -w -o "$CC" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_RISCV64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread || fail "test compiler build"
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
(cd vendor-tinycc && make cross-riscv64-none >/dev/null 2>&1) \
    || fail "libtcc1 build"
cp vendor-tinycc/riscv64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || fail "libtcc1 stage"
# The CRT object is the library's CoVE entry stub, as in the
# direct drive: Salus enters the host payload with SP = 0.
"$CC" -c "vendor-tinycc/lib/tinycvirt-cove-entry.s" \
    -o "$SROOT/lib/flatstart.o" \
    || fail "entry shim build"
OBJS=""
for f in tinycplat tinycplat-riscv64 tinycvirt tinycvirt-riscv64 \
         tinycvirt-cove tinycvirt-covesvc tinycvirt-svc-peer-riscv64 \
         tinycsvc-peer-riscv64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib || fail "$f.c build"
    OBJS="$OBJS $WORK/obj/$f.o"
done
for f in tinycvirt-riscv64-ops tinycvirt-riscv64-trap \
         tinycvirt-cove-ops tinycsvc-peer-riscv64-ops \
         tinycplat-riscv64-ops tinycplat-riscv64-trap; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || fail "$f.s build"
    OBJS="$OBJS $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $OBJS || fail "libtinycplat archive"

# The deployment-unit gate: the guest references the service
# surface (the CoVE seat's client core), so its link requires
# the target's service pair in a library path.  Build the
# tree's real peer pair from source and stage it with the
# archive.
SVC_OUT="$WORK/svcimg" \
    bash service-image/build-peer-image-riscv64.sh >/dev/null 2>&1 \
    || fail "riscv64 peer pair build"
cp "$WORK/svcimg/service-riscv64-peer-none.img" "$SROOT/lib/" \
    || fail "riscv64 peer image stage"
cp "$WORK/svcimg/peerplan-riscv64.bin" "$SROOT/lib/" \
    || fail "riscv64 peerplan stage"

# ---- the TVM guest payload (the direct drive's own) ----
"$CC" "$TD/coveguest.c" -Wl,-Ttext=0x80200000 \
    -o "$WORK/coveguest.bin" 2>"$WORK/guest.linklog" \
    || { cat "$WORK/guest.linklog"; fail "guest link"; }

# ---- the peer service pieces and the TVM images ----
WORK="$WORK" GUEST_BIN="$WORK/coveguest.bin" KERNEL_TREE="$KERNEL_TREE" \
    bash "$PD/build_peer_image.sh" || fail "peer service build"

# ---- the host payload (link base as in the direct drive:
# the address the payload executes at inside the host VM) ----
"$CC" "$SD/covesvc.c" -Wl,-Ttext=0x80200000 \
    -o "$WORK/covesvc.bin" 2>"$WORK/host.linklog" \
    || { cat "$WORK/host.linklog"; fail "host link"; }

# ---- run: the agent partitions, Salus hosts the flat
# payload, the service kernel runs beside it on its own
# harts (the partition map is bootagent.c's) ----
rm -f "$SOCK" "$LOG"
timeout 1200 "$QEMU10" \
    -M virt,aia=aplic-imsic,aia-guests=5 \
    -cpu rv64,v=on,vlen=256,elen=64,smaia=true,ssaia=true,sscofpmf=true,smstateen=true \
    -smp 3 -m 2048 \
    -kernel "$WORK/bootagent.elf" \
    -device loader,file="$WORK/salus.bin",addr=0x80200000 \
    -device guest-loader,kernel="$WORK/covesvc.bin",addr=0xc0200000 \
    -device loader,file="$KERNEL_TREE/arch/riscv/boot/Image",addr=0xe4200000 \
    -device loader,file="$WORK/svcimg/initramfs.cpio",addr=0xe8000000 \
    -device loader,file="$WORK/svcimg/svc.dtb",addr=0xe4000000 \
    -device riscv-iommu-pci,vendor-id=0x1efd,device-id=0xedf1 \
    -chardev socket,id=ser0,path="$SOCK",server=on,wait=on \
    -serial chardev:ser0 \
    -display none -monitor none -no-reboot &
QPID=$!
python3 "$PD/cove-peer-harness.py" "$SOCK" "$LOG" 900
HRC=$?
wait $QPID
QRC=$?
if [ $HRC -ne 0 ]; then
    echo "FAIL: harness rc=$HRC qemu rc=$QRC; serial log tail:"
    tail -40 "$LOG" 2>/dev/null
    exit 1
fi
if [ $QRC -ne 0 ]; then
    echo "FAIL: qemu rc=$QRC (want 0); serial log tail:"
    tail -40 "$LOG" 2>/dev/null
    exit 1
fi
echo "cove-peer: PASS"
