#!/bin/bash
# The KVM leg for the x86_64 VT-x layer (round 141's
# evidence gap): stages an x86_64-none test compiler exactly
# as run_tests.sh does, links the virtx86kvm payload against
# libtinycplat.a, and boots it under qemu-system-x86_64 with
# KVM acceleration and the host CPU model, so the payload's
# hypervisor runs on real VMX - VMXON, VMLAUNCH, VM-exits,
# interrupt/exception injection and an EPT fault are all
# exercised on hardware virtualization.
#
# The accelerator is a hard requirement, never a fallback:
# qemu is given "-accel kvm" alone (it refuses to start when
# KVM cannot be initialised), this script first proves
# /dev/kvm is accessible and the vmx flag is exposed, and
# the payload prints the hypervisor vendor it observes on
# its own CPU - "hv=KVMKVMKVM" under KVM.  The serial log is
# grepped for that string: a TCG run cannot produce it (TCG
# reports "TCGTCGTCGTCG").  Any of these checks failing
# fails the leg; nothing here degrades to emulation.
#
# Local debugging on a machine without KVM may override the
# accelerator: VIRTX86_ACCEL=tcg VIRTX86_CPU=qemu64,+vmx
# runs the same payload under TCG's VMX emulation, and the
# vendor expectation follows the accelerator.  The CI leg
# sets neither variable.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/tinycplat-kvm
STAGE=$WORK/stage
ACCEL=${VIRTX86_ACCEL:-kvm}
CPU=${VIRTX86_CPU:-host}
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }

echo "virtx86-kvm leg: accel=$ACCEL cpu=$CPU"

# ----------------------------------------------------------------
# preconditions: KVM must be really there (see header)
# ----------------------------------------------------------------

if [ "$ACCEL" = kvm ]; then
    EXPECT_HV="hv=KVMKVMKVM"
    # the evidence, printed before any verdict: what CPU this
    # is, which virtualization flags it exposes, whether the
    # device node is real (the udev rule's static_node can
    # create the node even with no KVM module behind it, so
    # existence proves nothing - opening it and asking for
    # the API version does)
    grep -m1 "model name" /proc/cpuinfo || true
    echo "cpuinfo virt flags: $(grep -m1 '^flags' /proc/cpuinfo \
        | tr ' ' '\n' | grep -E '^(vmx|svm|hypervisor)$' | sort -u \
        | tr '\n' ' ')"
    if [ ! -e /dev/kvm ]; then
        say_fail "/dev/kvm does not exist - KVM is unavailable on this machine"
    elif [ ! -r /dev/kvm ] || [ ! -w /dev/kvm ]; then
        say_fail "/dev/kvm is not readable+writable by $(id -un): $(ls -l /dev/kvm)"
    else
        say_ok "/dev/kvm node present: $(ls -l /dev/kvm)"
        python3 - <<'PYEOF' || say_fail "/dev/kvm does not answer KVM_GET_API_VERSION - no working KVM behind the node"
import fcntl, os, sys
fd = os.open("/dev/kvm", os.O_RDWR)
ver = fcntl.ioctl(fd, 0xAE00, 0)   # KVM_GET_API_VERSION
print("kvm-open: /dev/kvm opened, KVM API version %d" % ver)
PYEOF
    fi
    if grep -qw vmx /proc/cpuinfo; then
        say_ok "cpuinfo exposes the vmx flag"
    else
        say_fail "cpuinfo has no vmx flag - VMX is not exposed on this machine"
    fi
else
    EXPECT_HV="hv=TCGTCGTCGTCG"
fi
command -v qemu-system-x86_64 >/dev/null \
    || say_fail "qemu-system-x86_64 missing"
if [ $FAIL -ne 0 ]; then
    echo "virtx86-kvm: REFUSED (preconditions unmet)"
    exit 1
fi

# ----------------------------------------------------------------
# staging (the x86_64 half of run_tests.sh's build_stage)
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
# The payload uses the virtualization face, a deployment-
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

"$cc" "$TD/virtx86kvm.c" -Wl,-Ttext=0x100000 \
    -o "$WORK/x86_64-virtx86kvm.bin" 2>"$WORK/link.log" \
    || { say_fail "virtx86kvm: flat link: $(cat "$WORK/link.log")"; exit 1; }
say_ok "virtx86kvm: payload linked"

# ----------------------------------------------------------------
# disk image (run_tests.sh's build_x86_image, verbatim logic)
# ----------------------------------------------------------------

STAGE2_SECTORS=16
img="$WORK/x86_64-virtx86kvm.img"
log="$WORK/x86_64-virtx86kvm.serial"
payload="$WORK/x86_64-virtx86kvm.bin"
as --32 --defsym STAGE2_SECTORS=$STAGE2_SECTORS \
    -o "$WORK/stage1.o" "$TD/stubs/x86-stage1.S" || exit 1
ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/stage1.elf" "$WORK/stage1.o" \
    && objcopy -O binary "$WORK/stage1.elf" "$WORK/stage1.bin" || exit 1
[ "$(stat -c %s "$WORK/stage1.bin")" = 512 ] || exit 1
as --32 -o "$WORK/stage2.o" "$TD/stubs/x86-stage2.S" || exit 1
ld -m elf_i386 -Ttext 0x7E00 -o "$WORK/stage2.elf" "$WORK/stage2.o" \
    && objcopy -O binary "$WORK/stage2.elf" "$WORK/stage2.bin" || exit 1
s2sz=$(stat -c %s "$WORK/stage2.bin")
[ "$s2sz" -le $((STAGE2_SECTORS * 512)) ] || exit 1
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
say_ok "virtx86kvm: disk image built"

# ----------------------------------------------------------------
# the run: -accel names exactly one accelerator; with kvm,
# qemu exits at startup when KVM cannot be initialised
# ----------------------------------------------------------------

timeout 60 qemu-system-x86_64 -machine pc -accel "$ACCEL" -cpu "$CPU" -m 32 \
    -drive file="$img",format=raw,if=ide -boot order=c \
    -serial file:"$log" -display none \
    -device isa-debug-exit,iobase=0x501,iosize=0x04 \
    -no-reboot >"$WORK/qemu.out" 2>"$WORK/qemu.err"
rc=$?
echo "--- serial ---"
cat "$log" 2>/dev/null
echo "--- qemu stderr ---"
cat "$WORK/qemu.err" 2>/dev/null
echo "---"
if [ $rc -ne 1 ]; then
    say_fail "virtx86kvm: qemu exit $rc, want 1 (payload rc 0)"
elif ! grep -q "VIRTX86KVM-OK" "$log"; then
    say_fail "virtx86kvm: marker VIRTX86KVM-OK missing"
elif ! grep -q "$EXPECT_HV" "$log"; then
    say_fail "virtx86kvm: hypervisor vendor proof '$EXPECT_HV' missing (accel=$ACCEL)"
else
    say_ok "virtx86kvm: marker VIRTX86KVM-OK, payload rc 0, $EXPECT_HV"
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "virtx86-kvm: PASS"
else
    echo "virtx86-kvm: FAILURES (see above)"
fi
exit $FAIL
