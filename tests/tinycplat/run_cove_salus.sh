#!/bin/bash
# Round 169: CoVE in-place verification.
#
# Boots Salus (the RISC-V CoVE TSM, built from its own tree -
# see the round CHECK for how it was built in this
# environment) as the machine's TSM on the self-built QEMU
# 10.0.0, with this round's host payload (covehost.c) loaded
# as the host kernel through the guest-loader device - the
# exact placement Salus's own run_tellus.sh uses, since Salus
# finds its host kernel through the FDT multiboot module node
# the guest-loader writes.  The host payload drives the real
# TSM through the library's CoVE operation layer
# (tinycvirt-cove.h, round 173), builds a TVM around
# the measured guest payload (coveguest.c), and runs it; the
# guest proves execution inside the TVM through the library's
# standard channel (a fresh page, then a populated page),
# then shuts down through SBI reset.
#
# Prerequisites (both live outside the repo, in the persistent
# envs directory):
#   SALUS_BIN  the bazel-built Salus image
#              (default ~/workspace/envs/cove/salus/bazel-bin/salus)
#   QEMU10     the self-built QEMU 10.0.0 riscv64 binary
#              (default ~/workspace/envs/qemu-src-10.0.0/build/
#               qemu-system-riscv64)
# Missing prerequisites fail by name: the run is UNVERIFIED
# without them, never silently skipped.
#
# Exit status: 0 only when qemu exits 0 and the harness
# observed every stage of the round trip in order.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/cove-salus
STAGE=$WORK/stage
SOCK=$WORK/serial.sock
LOG=$WORK/serial.log
SALUS_BIN=${SALUS_BIN:-$HOME/workspace/envs/cove/salus/bazel-bin/salus}
QEMU10=${QEMU10:-$HOME/workspace/envs/qemu-src-10.0.0/build/qemu-system-riscv64}

fail() { echo "FAIL: $*"; exit 1; }

[ -x "$QEMU10" ] \
    || fail "QEMU 10.0.0 missing at $QEMU10 - the run is UNVERIFIED here"
[ -f "$SALUS_BIN" ] \
    || fail "Salus image missing at $SALUS_BIN - build it per the round CHECK; the run is UNVERIFIED here"
command -v python3 >/dev/null || fail "python3 missing"

# ---- stage the riscv64 test sysroot (run_tests.sh layout) ----
SROOT=$STAGE/riscv64
CC=$STAGE/tcc-riscv64-none
mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc" "$WORK/obj"
# the test compiler's sources include two generated files
# (git-ignored, so a fresh checkout does not have them):
# config.h from configure, tccdefs_.h from the Makefile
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
# The CRT object for both payloads is the library's CoVE
# entry stub: Salus enters host and TVM vCPU alike with
# SP = 0, which the stock flatstart's loader-provided-stack
# contract cannot serve, and the stub additionally records
# the execution address for the library's placement check.
"$CC" -c "vendor-tinycc/lib/tinycvirt-cove-entry.s" \
    -o "$SROOT/lib/flatstart.o" \
    || fail "entry shim build"
OBJS=""
for f in tinycplat tinycplat-riscv64 tinycvirt tinycvirt-riscv64 \
         tinycvirt-cove; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib || fail "$f.c build"
    OBJS="$OBJS $WORK/obj/$f.o"
done
for f in tinycvirt-riscv64-ops tinycvirt-riscv64-trap \
         tinycvirt-cove-ops \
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

# ---- the TVM guest payload, then its image as a C header ----
"$CC" "$TD/coveguest.c" -Wl,-Ttext=0x80200000 \
    -o "$WORK/coveguest.bin" 2>"$WORK/guest.linklog" \
    || { cat "$WORK/guest.linklog"; fail "guest link"; }
python3 - "$WORK/coveguest.bin" "$WORK/coveguest_image.h" <<'PYEOF' \
    || fail "guest image header"
import sys
data = open(sys.argv[1], "rb").read()
pages = (len(data) + 4095) // 4096
if pages > 512:
    sys.exit("guest image too large: %d pages" % pages)
padded = data + b"\0" * (pages * 4096 - len(data))
out = open(sys.argv[2], "w")
out.write("/* generated by run_cove_salus.sh from coveguest.bin */\n")
out.write("#define COVE_GUEST_PAGES %d\n" % pages)
out.write("#define COVE_GUEST_LEN %d\n" % (pages * 4096))
out.write("static const unsigned char coveguest_image[%d] = {\n"
          % (pages * 4096))
for i in range(0, len(padded), 16):
    out.write(",".join("0x%02x" % b for b in padded[i:i + 16]))
    out.write(",\n")
out.write("};\n")
out.close()
PYEOF

# ---- the host payload ----
# Link base is the address the payload executes at *inside* the
# host VM: Salus copies the guest-loader image (loaded at physical
# 0xC0200000) into the host VM's RAM at guest_ram_base +
# KERNEL_OFFSET and enters it there -- 0x80200000 on the QEMU virt
# machine, the same address Tellus is linked at.  Linking at the
# physical load address instead would leave every absolute (GOT)
# reference pointing 1 GiB too high.
"$CC" -I"$WORK" "$TD/covehost.c" -Wl,-Ttext=0x80200000 \
    -o "$WORK/covehost.bin" 2>"$WORK/host.linklog" \
    || { cat "$WORK/host.linklog"; fail "host link"; }

# ---- run: Salus as TSM, host payload via guest-loader ----
rm -f "$SOCK" "$LOG"
timeout 300 "$QEMU10" \
    -M virt,aia=aplic-imsic,aia-guests=5 \
    -cpu rv64,v=on,vlen=256,elen=64,smaia=true,ssaia=true,sscofpmf=true,smstateen=true \
    -smp 1 -m 2048 \
    -kernel "$SALUS_BIN" \
    -device guest-loader,kernel="$WORK/covehost.bin",addr=0xc0200000 \
    -device riscv-iommu-pci,vendor-id=0x1efd,device-id=0xedf1 \
    -chardev socket,id=ser0,path="$SOCK",server=on,wait=on \
    -serial chardev:ser0 \
    -display none -monitor none -no-reboot &
QPID=$!
python3 "$TD/cove-harness.py" "$SOCK" "$LOG"
HRC=$?
wait $QPID
QRC=$?
if [ $HRC -ne 0 ]; then
    echo "FAIL: harness rc=$HRC qemu rc=$QRC; serial log tail:"
    tail -30 "$LOG" 2>/dev/null
    exit 1
fi
if [ $QRC -ne 0 ]; then
    echo "FAIL: qemu rc=$QRC (want 0); serial log tail:"
    tail -30 "$LOG" 2>/dev/null
    exit 1
fi
echo "cove-salus: PASS"
