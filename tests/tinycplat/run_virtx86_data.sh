#!/bin/bash
# Leg (a) of the VT-x verification split: the x86_64
# virtualization layer's data level, run unconditionally.
#
# Two payloads, both flat images booted on the BIOS stub
# path exactly as the suite runs them, neither executing a
# single VMX instruction:
#
#   virtx86      (round 141) - probe and vm_create refusal,
#                  the page pool, the EPT builder, the pure
#                  control adjustments, the VMCS field
#                  encodings against the SDM literals;
#   virtx86data  - the basic-exit-reason decode table, the
#                  injection staging encodings, and the
#                  interception chain's branching semantics
#                  with the standard disposition for every
#                  reason that does not advance guest RIP.
#
# The launch loop itself (VMXON -> VMCS setup -> VMLAUNCH
# -> exit circulation) is the other leg: routes A/B of the
# ladder (run_kvm_virtx86.sh is the qemu-carried backup).
# Nothing here substitutes for it, and it substitutes for
# nothing here: the split is why a machine without VMX can
# still fail this leg, and why this leg passing says
# nothing about the loop.
#
# A missing qemu-system-x86_64 is a named failure, never a
# silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/tinycplat-data
STAGE=$WORK/stage
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }

command -v qemu-system-x86_64 >/dev/null \
    || { echo "UNVERIFIED: qemu-system-x86_64 missing - the data leg cannot run"; exit 1; }

# ----------------------------------------------------------------
# staging (the x86_64 half of run_tests.sh's build_stage, as
# in run_kvm_virtx86.sh)
# ----------------------------------------------------------------

mkdir -p "$WORK" "$STAGE"
sroot=$STAGE/x86_64
cc=$STAGE/tcc-x86_64-none
mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
         "$WORK/obj-x86_64"
# config.h and tccdefs_.h are generated in this tree
# (configure, and the Makefile's c2str rule - build.sh
# drives the same machinery); a fresh checkout has neither
if [ ! -f vendor-tinycc/config.h ] || [ ! -f vendor-tinycc/tccdefs_.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null \
        && make tccdefs_.h >/dev/null 2>&1) \
        || { say_fail "x86_64: vendor generated headers"; exit 1; }
fi
if [ ! -x "$cc" ]; then
    gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_X86_64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$sroot\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || { say_fail "x86_64: test compiler build"; exit 1; }
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$sroot/include/"
cp freestanding-include/*.h "$sroot/include-libc/"
(cd vendor-tinycc && make "cross-x86_64-none" >/dev/null 2>&1) \
    || { say_fail "x86_64: libtcc1 build"; exit 1; }
cp "vendor-tinycc/x86_64-none-libtcc1.a" "$sroot/lib/libtcc1.a" \
    || { say_fail "x86_64: libtcc1 stage"; exit 1; }
"$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
    || { say_fail "x86_64: flatstart build"; exit 1; }
objs=""
# The archive carries the whole x86_64 virtualization face:
# the dispatch unit (tinycvirt-x86_64) names both backends
# unconditionally - the backend is chosen by CPUID at run
# time, never at build time - so the platform-probe unit,
# both backend units, the shared AMD groundwork they sit
# on (the SEV unit, the SNP layout unit, the SHA-384 unit)
# and the backends' assembly halves are all staged, as in
# run_tests.sh and svm_stage.sh.  A stage carrying only the
# dispatch unit links no payload that uses the face.
for f in tinycplat tinycplat-x86_64 tinycvirt tinycvirt-x86_64 \
         tinycvirt-plat-x86_64 tinycvirt-sev-x86_64 \
         tinycvirt-svm-x86_64 tinycsnp-ld tinycsha384; do
    "$cc" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj-x86_64/$f.o" \
        -Ivendor-tinycc/lib \
        || { say_fail "x86_64: $f.c build"; exit 1; }
    objs="$objs $WORK/obj-x86_64/$f.o"
done
for f in tinycplat-x86_64-ops tinycplat-x86_64-vectors tinycvirt-x86_64-ops \
         tinycvirt-sev-ops tinycvirt-svm-x86_64-ops; do
    "$cc" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj-x86_64/$f.o" \
        || { say_fail "x86_64: $f.s build"; exit 1; }
    objs="$objs $WORK/obj-x86_64/$f.o"
done
ar rcs "$sroot/lib/libtinycplat.a" $objs \
    || { say_fail "x86_64: libtinycplat archive"; exit 1; }
# The payloads use the virtualization face, a deployment-
# unit surface: the link requires this architecture's
# service pair in a library path and places it beside the
# output (run_tests.sh stages it the same way).  A missing
# file is a named failure, never a silent skip.
SVCIMG_DIR=${SVCIMG_DIR:-$HOME/workspace/envs/linux-svc/out}
if [ -f "$SVCIMG_DIR/service-x86_64-peer-none.img" ]; then
    cp "$SVCIMG_DIR/service-x86_64-peer-none.img" "$sroot/lib/" \
        || { say_fail "x86_64: service image stage"; exit 1; }
else
    say_fail "x86_64: service-x86_64-peer-none.img not found in $SVCIMG_DIR - deployment-unit payloads cannot link without it; build service-image/build-peer-image-x86_64.sh first"
    exit 1
fi
if [ -f "$SVCIMG_DIR/peerplan-x86_64.bin" ]; then
    cp "$SVCIMG_DIR/peerplan-x86_64.bin" "$sroot/lib/" \
        || { say_fail "x86_64: peerplan stage"; exit 1; }
else
    say_fail "x86_64: peerplan-x86_64.bin not found in $SVCIMG_DIR - the peer image and its partition plan are one deployment pair; build them together with service-image/build-peer-image-x86_64.sh"
    exit 1
fi
say_ok "x86_64: stage built (libtinycplat.a, flatstart.o, libtcc1.a)"

# ----------------------------------------------------------------
# disk images (run_tests.sh's build_x86_image, verbatim logic)
# ----------------------------------------------------------------

STAGE2_SECTORS=16
build_image() { # <payload> <image>
    local payload=$1 img=$2
    as --32 --defsym STAGE2_SECTORS=$STAGE2_SECTORS \
        -o "$WORK/stage1.o" "$TD/stubs/x86-stage1.S" || return 1
    ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/stage1.elf" "$WORK/stage1.o" \
        && objcopy -O binary "$WORK/stage1.elf" "$WORK/stage1.bin" || return 1
    [ "$(stat -c %s "$WORK/stage1.bin")" = 512 ] || return 1
    as --32 -o "$WORK/stage2.o" "$TD/stubs/x86-stage2.S" || return 1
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
}

run_payload() { # <test> <marker> [cpu]
    local t=$1 mark=$2 cpu=${3:-}
    local img="$WORK/x86_64-$t.img" log="$WORK/x86_64-$t.serial"
    "$cc" "$TD/$t.c" -Wl,-Ttext=0x100000 \
        -o "$WORK/x86_64-$t.bin" 2>"$WORK/$t.linklog" \
        || { say_fail "x86_64/$t: flat link: $(cat "$WORK/$t.linklog")"; return; }
    build_image "$WORK/x86_64-$t.bin" "$img" \
        || { say_fail "x86_64/$t: disk image build"; return; }
    timeout 30 qemu-system-x86_64 -machine pc ${cpu:+-cpu "$cpu"} -m 32 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -serial file:"$log" -display none \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 1 ]; then
        say_fail "x86_64/$t: qemu exit $rc, want 1 (payload rc 0); serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "$mark" "$log"; then
        say_fail "x86_64/$t: marker $mark missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "x86_64/$t: marker $mark, payload rc 0"
    fi
}

# virtx86's premise is an Intel-vendor CPU without VMX, as
# in run_tests.sh: the model is pinned to the Intel vendor
# string (TCG has no VMX under any model) with SVM removed,
# so the unified face's refusal is the Intel-side E_NODEV
# and the AMD substrate probe refuses by vendor.  An
# unpinned model defaults to the AMD vendor string, under
# which that premise does not hold.
run_payload virtx86     VIRTX86-OK     "qemu64,vendor=GenuineIntel,-svm"
run_payload virtx86data VIRTX86DATA-OK

echo
if [ $FAIL -eq 0 ]; then
    echo "virtx86-data: PASS (leg (a) - the data level, no VMX involved)"
else
    echo "virtx86-data: FAILURES (see above)"
fi
exit $FAIL
