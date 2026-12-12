#!/bin/bash
# Regression suite for the cpu-only platform library
# (libtinycplat.a): the library a flat program links by default
# on the x86_64-none, aarch64-none and riscv64-none targets.
# The archive also carries the virtualization layer
# (tinycvirt.h, round 141); its tests are the virt* programs
# at the bottom of this script, behind per-test stubs.  The
# heap program tests the memory surface (tinycplat-heap.h,
# round 150) on all three architectures.  The wq program
# tests the queue surface (tinycplat-wq.h, round 156): the
# interrupt-safe push side against the timer and the serial
# receive interrupt, and the drain side / event loop.
#
# For every architecture the suite
#   1. stages a test sysroot (see "staging layout" below) and
#      builds the target's support files into it with a test
#      compiler built from this tree,
#   2. links each test program as a flat image against the
#      staged libtinycplat.a,
#   3. boots the image under qemu-system behind the arch's boot
#      stub (tests/tinycplat/stubs/) and asserts on the serial
#      output and on the exit path the stub reports.
#
# Staging layout: the flat link finds the start shim through
# the crt prefix "{R}/lib" and the support archives through
# the library paths, with {R} = CONFIG_SYSROOT.  The test
# compilers are built from vendor-tinycc/tcc.c with
# CONFIG_SYSROOT pointed at the per-architecture staging root
# and
#   CONFIG_TCC_CRTPREFIX       "{R}/lib"
#   CONFIG_TCC_LIBPATHS        "{R}/lib"
#   CONFIG_TCC_SYSINCLUDEPATHS "{R}/include:{R}/include-libc"
# so the staging root is laid out exactly as the paths say:
#   <stage>/lib/flatstart.o       the start shim (crt prefix)
#   <stage>/lib/libtinycplat.a    the platform library
#   <stage>/lib/libtcc1.a         the compiler runtime
#   <stage>/include/              TCC's own headers
#   <stage>/include-libc/         the freestanding header set
# This is the same correspondence the packaged target uses
# (round 139's build_none stages the same four pieces under
# lib/tcc/ with the crt prefix "{B}"); only the root differs.
#
# Exit paths per architecture (the stub reports the payload's
# own return value):
#   x86_64:  isa-debug-exit - qemu exits with (rc << 1) | 1
#   aarch64: semihosting SYS_EXIT - qemu exits with rc
#   riscv64: virt test finisher - qemu exits with rc
#
# The UEFI variant (round 148, bottom of this script) boots
# the uefi payload through the PE stub under OVMF / AAVMF
# instead: its success path spins after UEFI-OK, so the
# harness asserts on the serial markers plus a screendump of
# the GOP framebuffer and quits qemu through the monitor.
# riscv64 has no UEFI leg here: this environment carries no
# EDK2 build for riscv64 virt (named in round 148's CHECK).
#
# A missing qemu-system or cross assembler for an architecture
# is a named failure, never a silent skip: the architecture is
# then UNVERIFIED and the suite exits nonzero.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/tinycplat-tests
STAGE=$WORK/stage
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

# Payloads that reference one of the framework's deployment-
# unit surfaces (the service surface since round 154, the
# virtualization and secure-world surfaces since round 191)
# form a deployment unit at link time: the compiler requires
# the target architecture's service image in a library path
# and places it beside the output.  Each stage therefore
# carries its architecture's image in its library path, the
# way tests/svc stages its image.
SVCIMG_DIR=${SVCIMG_DIR:-$HOME/workspace/envs/linux-svc/out}

TESTS="smoke probe irq exc mix heap wq"
declare -A EXPECT_RC=([smoke]=42 [probe]=0 [irq]=0 [exc]=0 [mix]=0 [heap]=0 [wq]=0)
declare -A EXPECT_MARK=([smoke]="PLAT-SMOKE" [probe]="PROBE-OK" \
    [irq]="IRQ-OK" [exc]="EXC-OK" [mix]="MIX-OK" [heap]="HEAP-OK" \
    [wq]="WQ-OK")

# ----------------------------------------------------------------
# staging
# ----------------------------------------------------------------

# build_stage <name> <target-def> <cross-name> <asm-stems...>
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
    for f in tinycplat "tinycplat-$name" tinycplat-pci tinycvirt "tinycvirt-$name" \
             "tinycvirt-pt-$name" tinycplat-heap tinycplat-wq \
             tinycvirt-svc "tinycvirt-svc-peer-$name" "tinycsvc-peer-$name" \
             tinycplat-ev "tinycplat-ev-$name"; do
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
    if [ -f "$SVCIMG_DIR/service-$name-peer-none.img" ]; then
        cp "$SVCIMG_DIR/service-$name-peer-none.img" "$sroot/lib/" \
            || { say_fail "$name: service image stage"; return 1; }
    else
        say_named "$name: service-$name-peer-none.img not found in $SVCIMG_DIR - deployment-unit payloads cannot link without it; build the peer pair with service-image/build-peer-image-$name.sh (aarch64: build-peer-image.sh) first"
        return 1
    fi
    # The partition plan beside the image, under its staged
    # per-architecture name; the peer scripts' raw output
    # directory names the aarch64 plan peerplan.bin, the
    # staged layout (stage-images.sh) peerplan-<arch>.bin.
    if [ -f "$SVCIMG_DIR/peerplan-$name.bin" ]; then
        cp "$SVCIMG_DIR/peerplan-$name.bin" "$sroot/lib/" \
            || { say_fail "$name: peerplan stage"; return 1; }
    elif [ "$name" = aarch64 ] && [ -f "$SVCIMG_DIR/peerplan.bin" ]; then
        cp "$SVCIMG_DIR/peerplan.bin" "$sroot/lib/peerplan-aarch64.bin" \
            || { say_fail "$name: peerplan stage"; return 1; }
    else
        say_named "$name: peerplan-$name.bin not found in $SVCIMG_DIR - the peer image and its partition plan are one deployment pair; build them together with the build-peer-image scripts"
        return 1
    fi
    say_ok "$name: stage built (libtinycplat.a, flatstart.o, libtcc1.a)"
    return 0
}

# link_payload <name> <base> <test>
link_payload() {
    local name=$1 base=$2 t=$3
    "$STAGE/tcc-$name-none" "$TD/$t.c" -Wl,-Ttext=$base \
        -o "$WORK/$name-$t.bin" 2>"$WORK/$name-$t.linklog"
}

# ----------------------------------------------------------------
# x86_64: BIOS boot (stage1 + stage2 + payload disk image)
# ----------------------------------------------------------------

STAGE2_SECTORS=16
build_x86_image() { # <payload> <image>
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

run_x86() { # <test>
    local t=$1 img="$WORK/x86_64-$1.img" log="$WORK/x86_64-$1.serial"
    build_x86_image "$WORK/x86_64-$t.bin" "$img" \
        || { say_fail "x86_64/$t: disk image build"; return; }
    timeout 30 qemu-system-x86_64 -machine pc -m 32 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -serial file:"$log" -display none \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1
    local rc=$? want=$(( (EXPECT_RC[$t] << 1) | 1 ))
    if [ $rc -ne $want ]; then
        say_fail "x86_64/$t: qemu exit $rc, want $want (payload rc ${EXPECT_RC[$t]}); serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "${EXPECT_MARK[$t]}" "$log"; then
        say_fail "x86_64/$t: marker ${EXPECT_MARK[$t]} missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "x86_64/$t: booted, marker ${EXPECT_MARK[$t]}, payload rc ${EXPECT_RC[$t]}"
    fi
}

# ----------------------------------------------------------------
# aarch64 / riscv64: stub loaded by -kernel, payload by -device loader
# ----------------------------------------------------------------

run_aarch64() { # <test>
    local t=$1 log="$WORK/aarch64-$1.serial"
    timeout 30 qemu-system-aarch64 -machine virt,gic-version=2 -cpu cortex-a57 -m 128 \
        -kernel "$WORK/a64-stub.bin" \
        -device loader,file="$WORK/aarch64-$t.bin",addr=0x40100000 \
        -serial file:"$log" -display none \
        -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne ${EXPECT_RC[$t]} ]; then
        say_fail "aarch64/$t: qemu exit $rc, want ${EXPECT_RC[$t]}; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "${EXPECT_MARK[$t]}" "$log"; then
        say_fail "aarch64/$t: marker ${EXPECT_MARK[$t]} missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "aarch64/$t: booted, marker ${EXPECT_MARK[$t]}, payload rc ${EXPECT_RC[$t]}"
    fi
}

run_aarch64_wq() { # wq: phase B's frame is fed in by wq_feed.py
    local t=wq log="$WORK/aarch64-wq.serial"
    timeout 30 python3 "$TD/wq_feed.py" "$WORK/a64-stub.bin" \
        "$WORK/aarch64-wq.bin" "$log" >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne ${EXPECT_RC[$t]} ]; then
        say_fail "aarch64/$t: feeder/qemu exit $rc, want ${EXPECT_RC[$t]}; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "${EXPECT_MARK[$t]}" "$log"; then
        say_fail "aarch64/$t: marker ${EXPECT_MARK[$t]} missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "aarch64/$t: booted, marker ${EXPECT_MARK[$t]}, payload rc ${EXPECT_RC[$t]}"
    fi
}

run_riscv64() { # <test>
    local t=$1 log="$WORK/riscv64-$1.serial"
    timeout 30 qemu-system-riscv64 -machine virt -cpu rv64 -m 128 \
        -bios none -kernel "$WORK/rv-stub.bin" \
        -device loader,file="$WORK/riscv64-$t.bin",addr=0x80200000 \
        -serial file:"$log" -display none \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne ${EXPECT_RC[$t]} ]; then
        say_fail "riscv64/$t: qemu exit $rc, want ${EXPECT_RC[$t]}; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "${EXPECT_MARK[$t]}" "$log"; then
        say_fail "riscv64/$t: marker ${EXPECT_MARK[$t]} missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "riscv64/$t: booted, marker ${EXPECT_MARK[$t]}, payload rc ${EXPECT_RC[$t]}"
    fi
}

# ----------------------------------------------------------------

mkdir -p "$WORK" "$STAGE"

build_stage x86_64   -DTCC_TARGET_X86_64   x86_64 \
    tinycplat-x86_64-ops tinycplat-x86_64-vectors tinycvirt-x86_64-ops \
    tinycplat-ev-x86_64-switch tinycvirt-sev-ops \
    tinycvirt-svm-x86_64-ops tinycvirt-tdx-ops \
    tinycsvc-peer-x86_64-ops || true

build_stage aarch64  -DTCC_TARGET_ARM64    arm64 \
    tinycplat-aarch64-ops tinycplat-aarch64-vectors \
    tinycvirt-aarch64-ops tinycvirt-aarch64-vectors \
    tinycplat-ev-aarch64-switch tinycsvc-peer-aarch64-ops || true
build_stage riscv64  -DTCC_TARGET_RISCV64  riscv64 \
    tinycplat-riscv64-ops tinycplat-riscv64-trap \
    tinycvirt-riscv64-ops tinycvirt-riscv64-trap \
    tinycplat-ev-riscv64-switch tinycsvc-peer-riscv64-ops || true

# The AMD SEV-SNP face (round 159) and the SEV assistant
# face on top of it (round 161) are x86_64-only: their
# sources join the x86_64 stage archive alongside the fixed
# list.  Round 176 adds the service-channel base and the TDX
# assistant face the same way (the base is round 154/161's,
# imported with this round): archive members only - no
# existing payload references them, so no existing leg's
# link changes.
if [ -x "$STAGE/tcc-x86_64-none" ]; then
    sev_objs=""
    for f in tinycvirt-plat-x86_64 tinycvirt-sev-x86_64 \
             tinycvirt-svm-x86_64 tinycvirt-tdx-x86_64 \
             tinycsnp-ld tinycsha384 \
             tinycplat-pci tinycplat-heap tinycplat-wq \
             tinycplat-display tinycplat-display-font \
             tinycplat-stdio tinycplat-stdio-fmt \
             tinycvirt-pt-x86_64 tinycvirt-svc \
             tinycvirt-sevsvc \
             tinycvirt-tdxsvc; do

        "$STAGE/tcc-x86_64-none" -c "vendor-tinycc/lib/$f.c" \
            -o "$WORK/obj-x86_64/$f.o" -Ivendor-tinycc/lib \
            || say_fail "x86_64: $f.c build"
        sev_objs="$sev_objs $WORK/obj-x86_64/$f.o"
    done
    ar rcs "$STAGE/x86_64/lib/libtinycplat.a" $sev_objs \
        || say_fail "x86_64: sev archive merge"
fi


# The secure-world face (rounds 142/143, in-position leg
# round 165) is aarch64-only: its sources join the aarch64
# stage archive here.
if [ -x "$STAGE/tcc-aarch64-none" ]; then
    sec_objs=""
    for f in tinycsec-aarch64 tinycsecfw-aarch64 \
             tinycsec-fwenv-aarch64; do
        "$STAGE/tcc-aarch64-none" -c "vendor-tinycc/lib/$f.c" \
            -o "$WORK/obj-aarch64/$f.o" -Ivendor-tinycc/lib \
            || say_fail "aarch64: $f.c build"
        sec_objs="$sec_objs $WORK/obj-aarch64/$f.o"
    done
    "$STAGE/tcc-aarch64-none" -c vendor-tinycc/lib/tinycsec-aarch64-ops.s \
        -o "$WORK/obj-aarch64/tinycsec-aarch64-ops.o" \
        || say_fail "aarch64: tinycsec-aarch64-ops.s build"
    sec_objs="$sec_objs $WORK/obj-aarch64/tinycsec-aarch64-ops.o"
    # The monitor composition's SMC stub (tests' own),
    # built with the system cross assembler as in the
    # round-165 suite.
    if command -v aarch64-linux-gnu-as >/dev/null; then
        aarch64-linux-gnu-as -o "$WORK/a64-sec-stub.o" \
            "$TD/stubs/aarch64-sec-stub.S" \
            && aarch64-linux-gnu-ld -Ttext 0x0 \
                 -o "$WORK/a64-sec-stub.elf" "$WORK/a64-sec-stub.o" \
            && aarch64-linux-gnu-objcopy -O binary \
                 "$WORK/a64-sec-stub.elf" "$WORK/a64-sec-stub.bin" \
            || say_fail "aarch64: sec stub build"
    fi
    ar rcs "$STAGE/aarch64/lib/libtinycplat.a" $sec_objs \
        || say_fail "aarch64: sec archive merge"
fi

# The confidential-computing convenience face (round 170):
# one neutral TU and one per-CPU TU join every stage
# archive - the same header and interface on all three.
for arch in x86_64 aarch64 riscv64; do
    if [ -x "$STAGE/tcc-$arch-none" ]; then
        "$STAGE/tcc-$arch-none" -c vendor-tinycc/lib/tinycplat-cc.c \
            -o "$WORK/obj-$arch/tinycplat-cc.o" -Ivendor-tinycc/lib \
            || say_fail "$arch: tinycplat-cc.c build"
        "$STAGE/tcc-$arch-none" -c "vendor-tinycc/lib/tinycplat-cc-$arch.c" \
            -o "$WORK/obj-$arch/tinycplat-cc-$arch.o" -Ivendor-tinycc/lib \
            || say_fail "$arch: tinycplat-cc-$arch.c build"
        ar rcs "$STAGE/$arch/lib/libtinycplat.a" \
            "$WORK/obj-$arch/tinycplat-cc.o" \
            "$WORK/obj-$arch/tinycplat-cc-$arch.o" \
            || say_fail "$arch: cc archive merge"
    fi
done


for t in $TESTS; do
    link_payload x86_64   0x100000    $t || say_fail "x86_64/$t: flat link: $(cat "$WORK/x86_64-$t.linklog")"
    link_payload aarch64  0x40100000  $t || say_fail "aarch64/$t: flat link: $(cat "$WORK/aarch64-$t.linklog")"
    link_payload riscv64  0x80200000  $t || say_fail "riscv64/$t: flat link: $(cat "$WORK/riscv64-$t.linklog")"
done
[ $FAIL -eq 0 ] && say_ok "all payloads linked against libtinycplat.a"

# ----------------------------------------------------------------
# tinycvirt payloads (round 141): virtx86 on the BIOS path,
# virta64 / virtsmc behind their own aarch64 stubs, virtrv
# behind the HS stub (with the guest trap trampoline linked
# in), virtsbi directly under OpenSBI.
# ----------------------------------------------------------------

link_payload x86_64   0x100000    uefi || say_fail "x86_64/uefi: flat link: $(cat "$WORK/x86_64-uefi.linklog")"
link_payload aarch64  0x40100000  uefi || say_fail "aarch64/uefi: flat link: $(cat "$WORK/aarch64-uefi.linklog")"
link_payload x86_64   0x100000    virtx86 || say_fail "x86_64/virtx86: flat link: $(cat "$WORK/x86_64-virtx86.linklog")"
link_payload x86_64   0x100000    virtx86data || say_fail "x86_64/virtx86data: flat link: $(cat "$WORK/x86_64-virtx86data.linklog")"
link_payload x86_64   0x100000    virtsev || say_fail "x86_64/virtsev: flat link: $(cat "$WORK/x86_64-virtsev.linklog")"
link_payload x86_64   0x100000    virtsvm || say_fail "x86_64/virtsvm: flat link: $(cat "$WORK/x86_64-virtsvm.linklog")"
link_payload x86_64   0x100000    virttdx || say_fail "x86_64/virttdx: flat link: $(cat "$WORK/x86_64-virttdx.linklog")"
"$STAGE/tcc-x86_64-none" -DEXPECT_SVM "$TD/virtprobe.c" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-virtprobe-svm.bin" \
    2>"$WORK/x86_64-virtprobe-svm.linklog" \
    || say_fail "x86_64/virtprobe-svm: flat link: $(cat "$WORK/x86_64-virtprobe-svm.linklog")"
"$STAGE/tcc-x86_64-none" -DEXPECT_NODEV "$TD/virtprobe.c" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-virtprobe-none.bin" \
    2>"$WORK/x86_64-virtprobe-none.linklog" \
    || say_fail "x86_64/virtprobe-none: flat link: $(cat "$WORK/x86_64-virtprobe-none.linklog")"

"$STAGE/tcc-x86_64-none" -DCCPROBE_AMD "$TD/ccprobe.c" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-ccprobe-amd.bin" \
    2>"$WORK/x86_64-ccprobe-amd.linklog" \
    || say_fail "x86_64/ccprobe-amd: flat link: $(cat "$WORK/x86_64-ccprobe-amd.linklog")"
"$STAGE/tcc-x86_64-none" -DCCPROBE_INTEL "$TD/ccprobe.c" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-ccprobe-intel.bin" \
    2>"$WORK/x86_64-ccprobe-intel.linklog" \
    || say_fail "x86_64/ccprobe-intel: flat link: $(cat "$WORK/x86_64-ccprobe-intel.linklog")"

link_payload aarch64  0x40100000  virta64 || say_fail "aarch64/virta64: flat link: $(cat "$WORK/aarch64-virta64.linklog")"
link_payload aarch64  0x40100000  virtsmc || say_fail "aarch64/virtsmc: flat link: $(cat "$WORK/aarch64-virtsmc.linklog")"
link_payload aarch64  0x40100000  pta64   || say_fail "aarch64/pta64: flat link: $(cat "$WORK/aarch64-pta64.linklog")"
link_payload riscv64  0x80210000  virtsbi || say_fail "riscv64/virtsbi: flat link: $(cat "$WORK/riscv64-virtsbi.linklog")"

# tinycsec payloads (round 142): secmon / optee / cca behind
# the secure-monitor stub; secmon links its fake component in.
# Round 143 adds the framework payloads: secfw (in front of
# the real OP-TEE), secfwsa (framework alone), secfwcca (the
# framework's RMI class).
link_payload aarch64  0x40100000  optee || say_fail "aarch64/optee: flat link: $(cat "$WORK/aarch64-optee.linklog")"
link_payload aarch64  0x40100000  opteeta || say_fail "aarch64/opteeta: flat link: $(cat "$WORK/aarch64-opteeta.linklog")"
link_payload aarch64  0x40100000  cca || say_fail "aarch64/cca: flat link: $(cat "$WORK/aarch64-cca.linklog")"
link_payload aarch64  0x40100000  secfw || say_fail "aarch64/secfw: flat link: $(cat "$WORK/aarch64-secfw.linklog")"
link_payload aarch64  0x40100000  secfwsa || say_fail "aarch64/secfwsa: flat link: $(cat "$WORK/aarch64-secfwsa.linklog")"
link_payload aarch64  0x40100000  secfwcca || say_fail "aarch64/secfwcca: flat link: $(cat "$WORK/aarch64-secfwcca.linklog")"
if [ $FAIL -eq 0 ]; then
    "$STAGE/tcc-aarch64-none" -c "$TD/secmon-fake.s" \
        -o "$WORK/obj-aarch64/secmon-fake.o" \
        && "$STAGE/tcc-aarch64-none" "$TD/secmon.c" \
            "$WORK/obj-aarch64/secmon-fake.o" \
            -Wl,-Ttext=0x40100000 -o "$WORK/aarch64-secmon.bin" \
            2>"$WORK/aarch64-secmon.linklog" \
        || say_fail "aarch64/secmon: flat link: $(cat "$WORK/aarch64-secmon.linklog")"
fi
# Round 177: secfp (FP/SIMD world-switch proof) links its
# fake component in the same way.
if [ $FAIL -eq 0 ]; then
    "$STAGE/tcc-aarch64-none" -c "$TD/secfp-fake.s" \
        -o "$WORK/obj-aarch64/secfp-fake.o" \
        && "$STAGE/tcc-aarch64-none" "$TD/secfp.c" \
            "$WORK/obj-aarch64/secfp-fake.o" \
            -Wl,-Ttext=0x40100000 -o "$WORK/aarch64-secfp.bin" \
            2>"$WORK/aarch64-secfp.linklog" \
        || say_fail "aarch64/secfp: flat link: $(cat "$WORK/aarch64-secfp.linklog")"
fi
if [ $FAIL -eq 0 ]; then
    "$STAGE/tcc-riscv64-none" -c "$TD/riscv64-guest-trap.s" \
        -o "$WORK/obj-riscv64/guest-trap.o" \
        && "$STAGE/tcc-riscv64-none" "$TD/virtrv.c" \
            "$WORK/obj-riscv64/guest-trap.o" \
            -Wl,-Ttext=0x80200000 -o "$WORK/riscv64-virtrv.bin" \
            2>"$WORK/riscv64-virtrv.linklog" \
        || say_fail "riscv64/virtrv: flat link: $(cat "$WORK/riscv64-virtrv.linklog")"
fi

# ----------------------------------------------------------------
# tinycplat-ev payloads (round 163): ws (events, flows,
# doorbells, two CPUs) and wsvirt (the hat scenario and the
# run-budget acceptance on top of tinycvirt).  ws links its
# per-architecture SMP harness in; wsvirt on riscv64 links the
# stimecmp helper (wsvirt-rv-stimecmp.s) and the guest trap
# trampoline.
# ----------------------------------------------------------------

link_payload riscv64  0x80200000  ws || say_fail "riscv64/ws: flat link: $(cat "$WORK/riscv64-ws.linklog")"
link_payload aarch64  0x40100000  ws || say_fail "aarch64/ws: flat link: $(cat "$WORK/aarch64-ws.linklog")"
link_payload aarch64  0x40100000  wsvirt || say_fail "aarch64/wsvirt: flat link: $(cat "$WORK/aarch64-wsvirt.linklog")"
link_payload x86_64   0x100000    wsvirt || say_fail "x86_64/wsvirt: flat link: $(cat "$WORK/x86_64-wsvirt.linklog")"
if [ $FAIL -eq 0 ]; then
    if as --32 -o "$WORK/ws-tramp.o" "$TD/ws-x86-tramp.S" \
        && ld -m elf_i386 -Ttext 0x6000 -o "$WORK/ws-tramp.elf" \
            "$WORK/ws-tramp.o" \
        && objcopy -O binary "$WORK/ws-tramp.elf" "$WORK/ws-tramp.bin"; then
        python3 - "$WORK/ws-tramp.bin" "$WORK/ws_tramp.h" <<'EOF'
import sys
data = open(sys.argv[1], "rb").read()
with open(sys.argv[2], "w") as f:
    f.write("static const unsigned char ws_tramp[] = {")
    f.write(",".join(str(b) for b in data))
    f.write("};\nstatic const unsigned ws_tramp_len = %d;\n" % len(data))
EOF
        "$STAGE/tcc-x86_64-none" "$TD/ws.c" -I"$WORK" \
            -Wl,-Ttext=0x100000 -o "$WORK/x86_64-ws.bin" \
            2>"$WORK/x86_64-ws.linklog" \
        || say_fail "x86_64/ws: flat link: $(cat "$WORK/x86_64-ws.linklog")"
    else
        say_fail "x86_64/ws: AP trampoline build"
    fi
fi
if [ $FAIL -eq 0 ]; then
    "$STAGE/tcc-riscv64-none" -c "$TD/wsvirt-rv-stimecmp.s" \
        -o "$WORK/obj-riscv64/wsvirt-stimecmp.o" \
        && "$STAGE/tcc-riscv64-none" "$TD/wsvirt.c" \
            "$WORK/obj-riscv64/wsvirt-stimecmp.o" \
            "$WORK/obj-riscv64/guest-trap.o" \
            -Wl,-Ttext=0x80200000 -o "$WORK/riscv64-wsvirt.bin" \
            2>"$WORK/riscv64-wsvirt.linklog" \
        || say_fail "riscv64/wsvirt: flat link: $(cat "$WORK/riscv64-wsvirt.linklog")"
fi

run_x86_sev() { # virtsev: payload rc 0 behind isa-debug-exit
    # The payload's premise is a CPU without SVM.  qemu64's
    # default model advertises SVM (and 16 ASIDs) in CPUID
    # even though TCG cannot execute SVM, so the model is
    # pinned with SVM removed to make the premise true.
    local img="$WORK/x86_64-virtsev.img" log="$WORK/x86_64-virtsev.serial"
    build_x86_image "$WORK/x86_64-virtsev.bin" "$img" \
        || { say_fail "x86_64/virtsev: disk image build"; return; }
    timeout 30 qemu-system-x86_64 -machine pc -cpu qemu64,-svm -m 32 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -serial file:"$log" -display none \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 1 ]; then
        say_fail "x86_64/virtsev: qemu exit $rc, want 1 (payload rc 0); serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "VIRTSEV-OK" "$log"; then
        say_fail "x86_64/virtsev: marker VIRTSEV-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "x86_64/virtsev: marker VIRTSEV-OK, payload rc 0"
    fi
}

run_x86_model() { # <bin> <marker> <cpu>: payload rc 0 behind isa-debug-exit
    local bin=$1 mark=$2 cpu=$3 img="$WORK/x86_64-$1.img" log="$WORK/x86_64-$1.serial"
    build_x86_image "$WORK/x86_64-$bin.bin" "$img" \
        || { say_fail "x86_64/$bin: disk image build"; return; }
    timeout 30 qemu-system-x86_64 -machine pc -cpu "$cpu" -m 32 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -serial file:"$log" -display none \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 1 ]; then
        say_fail "x86_64/$bin: qemu exit $rc, want 1 (payload rc 0); serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "$mark" "$log"; then
        say_fail "x86_64/$bin: marker $mark missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "x86_64/$bin: marker $mark, payload rc 0"
    fi
}

run_x86_virt() { # <test> <marker> [cpu]: payload rc 0 behind isa-debug-exit
    local t=${1:-virtx86} mark=${2:-VIRTX86-OK} cpu=${3:-}
    local img="$WORK/x86_64-$t.img" log="$WORK/x86_64-$t.serial"
    build_x86_image "$WORK/x86_64-$t.bin" "$img" \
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

run_aarch64_virt() { # <test> <stub-bin> <marker> <machine>
    local t=$1 stub=$2 mark=$3 mach=$4 log="$WORK/aarch64-$1.serial"
    timeout 30 qemu-system-aarch64 -machine "$mach" -cpu cortex-a57 -m 128 \
        -kernel "$stub" \
        -device loader,file="$WORK/aarch64-$t.bin",addr=0x40100000 \
        -serial file:"$log" -display none -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "aarch64/$t: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "$mark" "$log"; then
        say_fail "aarch64/$t: marker $mark missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "aarch64/$t: marker $mark, payload rc 0"
    fi
}

run_aarch64_smc() { # virtsmc: the stub is the firmware (-bios)
    local log="$WORK/aarch64-virtsmc.serial"
    timeout 30 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2" -cpu cortex-a57 -m 128 \
        -bios "$WORK/a64-smc-stub.bin" \
        -device loader,file="$WORK/aarch64-virtsmc.bin",addr=0x40100000 \
        -serial file:"$log" -display none -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "aarch64/virtsmc: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "VIRTSMC-OK" "$log"; then
        say_fail "aarch64/virtsmc: marker VIRTSMC-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "aarch64/virtsmc: marker VIRTSMC-OK, payload rc 0"
    fi
}

run_aarch64_sec() { # <test> <marker>: the sec stub is the firmware
    local t=$1 mark=$2 log="$WORK/aarch64-$1.serial"
    timeout 30 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2" -cpu cortex-a57 -m 128 \
        -bios "$WORK/a64-sec-stub.bin" \
        -device loader,file="$WORK/aarch64-$t.bin",addr=0x40100000 \
        -serial file:"$log" -display none -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "aarch64/$t: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "$mark" "$log"; then
        say_fail "aarch64/$t: marker $mark missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "aarch64/$t: marker $mark, payload rc 0"
    fi
}

run_aarch64_optee_for() { # <test> <marker>: the real OP-TEE core as the component
    local t=$1 mark=$2 log="$WORK/aarch64-$1.serial"
    # OP-TEE's console on this platform flavor is the second
    # PL011 (UART1 at 0x09040000), the payload's is UART0: the
    # second -serial below is OP-TEE's own boot log.
    local slog="$WORK/aarch64-$1.secure-serial"
    local dir=${TINYC_OPTEE_DIR:-$HOME/workspace/envs/optee_os/out/arm-plat-vexpress/core}
    local blob="$WORK/tee-v2.bin"
    if [ ! -f "$dir/tee-header_v2.bin" ] || [ ! -f "$dir/tee-pager_v2.bin" ]; then
        say_named "aarch64/$t: OP-TEE v2 image parts not found in $dir - build OP-TEE for vexpress-qemu_armv8a in the persistent env or set TINYC_OPTEE_DIR; component not run here"
        return
    fi
    # the version-2 image the monitor's loader parses: header,
    # pager part, pageable part, concatenated in image order
    cat "$dir/tee-header_v2.bin" "$dir/tee-pager_v2.bin" \
        "$dir/tee-pageable_v2.bin" > "$blob" 2>/dev/null \
        || { say_fail "aarch64/$t: v2 image assembly"; return; }
    # the system DTB for this exact machine, handed to OP-TEE
    # the way a firmware chain hands it over (x2 at the entry)
    timeout 10 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2,dumpdtb=$WORK/qemu-virt.dtb" \
        -cpu cortex-a57 -m 1024 -display none -serial none \
        >/dev/null 2>&1
    if [ ! -f "$WORK/qemu-virt.dtb" ]; then
        say_fail "aarch64/$t: DTB dump failed"
        return
    fi
    timeout 60 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2" -cpu cortex-a57 -m 1024 \
        -bios "$WORK/a64-sec-stub.bin" \
        -device loader,file="$WORK/aarch64-$t.bin",addr=0x40100000 \
        -device loader,file="$blob",addr=0x44000000 \
        -device loader,file="$WORK/qemu-virt.dtb",addr=0x46000000 \
        -serial file:"$log" -serial file:"$slog" -display none \
        -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "aarch64/$t: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -30
    elif ! grep -q "$mark" "$log"; then
        say_fail "aarch64/$t: marker $mark missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -30
    elif ! grep -q "OP-TEE version" "$log" "$slog"; then
        say_fail "aarch64/$t: OP-TEE boot banner missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -30; sed 's/^/    S: /' "$slog" 2>/dev/null | head -10
    else
        say_ok "aarch64/$t: marker $mark, payload rc 0, OP-TEE boot banner present"
    fi
}

run_aarch64_optee() { run_aarch64_optee_for optee OPTEE-OK; }

# Round 177: the FP proof TA, built with the OP-TEE core's own
# TA dev kit in a scratch copy (the kit builds in place; the
# source tree stays clean).  Sets FP_TA_BLOB / FP_TA_SIZE on
# success; returns non-zero when the kit or the cross compiler
# is not available here.
FP_TA_UUID=17701770-2abc-4e5f-9a11-223344556677
build_fp_ta() {
    local kit=${TINYC_TA_DEV_KIT_DIR:-$HOME/workspace/envs/optee_os/out/arm-plat-vexpress/export-ta_arm64}
    local cross=${TINYC_TA_CROSS_COMPILE:-$HOME/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-}
    FP_TA_BLOB="$WORK/fp_ta.ta"
    FP_TA_SIZE="$WORK/fp_ta.size"
    if [ ! -f "$kit/mk/ta_dev_kit.mk" ] || [ ! -x "${cross}gcc" ]; then
        return 1
    fi
    rm -rf "$WORK/fp_ta_src"
    cp -r "$TD/ta" "$WORK/fp_ta_src" \
        && (cd "$WORK/fp_ta_src" && TA_DEV_KIT_DIR="$kit" \
            TA_CROSS_COMPILE="$cross" make >"$WORK/fp_ta.buildlog" 2>&1) \
        && cp "$WORK/fp_ta_src/$FP_TA_UUID.ta" "$FP_TA_BLOB" \
        && python3 -c 'import struct,sys; open(sys.argv[2],"wb").write(struct.pack("<Q", __import__("os").path.getsize(sys.argv[1])))' \
            "$FP_TA_BLOB" "$FP_TA_SIZE"
}

run_aarch64_opteeta() { # the real OP-TEE core + a real TA session
    local t=opteeta mark=OPTEETA-OK log="$WORK/aarch64-opteeta.serial"
    local slog="$WORK/aarch64-opteeta.secure-serial"
    local dir=${TINYC_OPTEE_DIR:-$HOME/workspace/envs/optee_os/out/arm-plat-vexpress/core}
    local blob="$WORK/tee-v2.bin"
    if [ ! -f "$dir/tee-header_v2.bin" ] || [ ! -f "$dir/tee-pager_v2.bin" ]; then
        say_named "aarch64/$t: OP-TEE v2 image parts not found in $dir - build OP-TEE for vexpress-qemu_armv8a in the persistent env or set TINYC_OPTEE_DIR; component not run here"
        return
    fi
    if ! build_fp_ta; then
        say_named "aarch64/$t: TA dev kit or aarch64-none-elf compiler not found - build OP-TEE for vexpress-qemu_armv8a in the persistent env (export-ta_arm64) or set TINYC_TA_DEV_KIT_DIR / TINYC_TA_CROSS_COMPILE; TA session not run here"
        return
    fi
    cat "$dir/tee-header_v2.bin" "$dir/tee-pager_v2.bin" \
        "$dir/tee-pageable_v2.bin" > "$blob" 2>/dev/null \
        || { say_fail "aarch64/$t: v2 image assembly"; return; }
    timeout 10 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2,dumpdtb=$WORK/qemu-virt.dtb" \
        -cpu cortex-a57 -m 1024 -display none -serial none \
        >/dev/null 2>&1
    if [ ! -f "$WORK/qemu-virt.dtb" ]; then
        say_fail "aarch64/$t: DTB dump failed"
        return
    fi
    timeout 60 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2" -cpu cortex-a57 -m 1024 \
        -bios "$WORK/a64-sec-stub.bin" \
        -device loader,file="$WORK/aarch64-$t.bin",addr=0x40100000 \
        -device loader,file="$blob",addr=0x44000000 \
        -device loader,file="$WORK/qemu-virt.dtb",addr=0x46000000 \
        -device loader,file="$FP_TA_SIZE",addr=0x47000000 \
        -device loader,file="$FP_TA_BLOB",addr=0x48000000 \
        -serial file:"$log" -serial file:"$slog" -display none \
        -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "aarch64/$t: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -30
    elif ! grep -q "$mark" "$log"; then
        say_fail "aarch64/$t: marker $mark missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -30
    elif ! grep -q "OP-TEE version" "$log" "$slog"; then
        say_fail "aarch64/$t: OP-TEE boot banner missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -30; sed 's/^/    S: /' "$slog" 2>/dev/null | head -10
    else
        say_ok "aarch64/$t: marker $mark, payload rc 0, OP-TEE boot banner present"
    fi
}

run_riscv64_virt() { # virtrv behind the HS stub
    local log="$WORK/riscv64-virtrv.serial"
    timeout 30 qemu-system-riscv64 -machine virt -cpu rv64,h=true -m 128 \
        -bios none -kernel "$WORK/rv-virt-stub.bin" \
        -device loader,file="$WORK/riscv64-virtrv.bin",addr=0x80200000 \
        -serial file:"$log" -display none \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "riscv64/virtrv: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "VIRTRV-OK" "$log"; then
        say_fail "riscv64/virtrv: marker VIRTRV-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "riscv64/virtrv: marker VIRTRV-OK, payload rc 0"
    fi
}

run_aarch64_pt() { # pta64: passthrough acceptance - SMMUv3 machine,
    # the virt stub as loader, the e1000 on a socket netdev whose
    # host peer is pt-peer.py, plus an edu device
    local log="$WORK/aarch64-pta64.serial" peer_log="$WORK/pt-peer.log"
    local port=12399 pid rc
    rm -f "$log" "$peer_log"
    python3 "$TD/pt-peer.py" $port >"$peer_log" 2>&1 &
    pid=$!
    sleep 1
    timeout 90 qemu-system-aarch64 \
        -machine "virt,gic-version=2,virtualization=on,iommu=smmuv3,highmem=off" \
        -cpu cortex-a57 -m 128 \
        -kernel "$WORK/a64-virt-stub.bin" \
        -device loader,file="$WORK/aarch64-pta64.bin",addr=0x40100000 \
        -global arm-smmuv3.stage=2 \
        -device e1000,netdev=ptn0 \
        -netdev "socket,id=ptn0,connect=127.0.0.1:$port" \
        -device edu \
        -serial file:"$log" -display none -semihosting \
        -no-reboot >/dev/null 2>&1
    rc=$?
    wait "$pid" 2>/dev/null
    if [ $rc -ne 0 ]; then
        say_fail "aarch64/pta64: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "PTA64-OK" "$log"; then
        say_fail "aarch64/pta64: marker PTA64-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "PEER-OK" "$peer_log"; then
        say_fail "aarch64/pta64: peer did not verify the probe; peer log:"; sed 's/^/    /' "$peer_log" 2>/dev/null | head -5
    else
        say_ok "aarch64/pta64: marker PTA64-OK, payload rc 0, peer verified"
    fi
}

# ----------------------------------------------------------------
# UEFI variant (round 148): the stub is a PE32+ EFI application
# built once with the host clang/lld from stubs/uefi-stub.c and
# the per-architecture trampoline; the payload is the flat
# uefi.c image, carried beside the stub on a FAT16 ESP image
# (make_esp.py).  The payload prints UEFI-OK and spins; the
# harness then takes a screendump through the monitor and
# asserts the framebuffer pattern the payload wrote through
# the handoff fields, so "the stub ran" is never the evidence:
# the evidence is the payload's own checks plus the frame.
# ----------------------------------------------------------------

UEFI_CLANG=$(command -v clang || true)
UEFI_LLD=$(command -v lld-link || true)
if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/wasi-sdk-25/bin/lld-link" ]; then
    UEFI_LLD="$HOME/workspace/envs/wasi-sdk-25/bin/lld-link"
fi
UEFI_TOOLS=1
if [ -z "$UEFI_CLANG" ] || [ -z "$UEFI_LLD" ]; then
    say_named "uefi: clang or lld-link missing - UEFI stub not built here; CI leg: install clang + lld and run this script"
    UEFI_TOOLS=0
fi

# The stub loads a service image named svcimg.bin beside the
# payload when one is present and fills the bootinfo service
# fields from it (round 154); the UEFI payload asserts those
# fields, so both ESPs carry a dummy image: the real header
# magic over a zero body is all the payload checks.
uefi_make_svcimg_dummy() {
    python3 - "$WORK/svcimg-dummy.bin" <<'EOF'
import struct, sys
img = bytearray(8192)
struct.pack_into("<II", img, 0, 0x49565354, 1)
with open(sys.argv[1], "wb") as f:
    f.write(img)
EOF
}

build_uefi_stub() { # <name> <target> <bootname>
    local name=$1 target=$2
    "$UEFI_CLANG" --target=$target -ffreestanding -fno-stack-protector \
        -fno-builtin -nostdlib -O2 \
        -c "$TD/stubs/uefi-stub.c" -o "$WORK/uefi-stub-$name.o" \
        || return 1
    "$UEFI_CLANG" --target=$target -ffreestanding -nostdlib \
        -c "$TD/stubs/uefi-trampoline-$name.S" \
        -o "$WORK/uefi-tramp-$name.o" \
        || return 1
    "$UEFI_LLD" /subsystem:efi_application /entry:efi_main \
        /out:"$WORK/$3" "$WORK/uefi-stub-$name.o" \
        "$WORK/uefi-tramp-$name.o" \
        || return 1
}

uefi_mon_cmd() { # <socket> <command>
    python3 - "$1" "$2" <<'EOF'
import socket, sys, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
s.recv(4096)
s.sendall((sys.argv[2] + "\n").encode())
time.sleep(0.3)
try:
    s.recv(4096)
except Exception:
    pass
s.close()
EOF
}

uefi_wait_marker() { # <log> <pid>: 0 when UEFI-OK shows up
    # EDK2's front-page timeout plus a loaded host makes the
    # boot itself take well over a minute; be patient.
    local i
    for i in $(seq 1 400); do
        grep -q "UEFI-OK" "$1" 2>/dev/null && return 0
        grep -q "UEFI-FAIL" "$1" 2>/dev/null && return 1
        kill -0 "$2" 2>/dev/null || return 1
        sleep 0.5
    done
    return 1
}

check_uefi_ppm() { # <ppm> <serial-log>
    python3 - "$1" "$2" <<'EOF'
import re, sys
ppm_path, log_path = sys.argv[1], sys.argv[2]
log = open(log_path, "rb").read().decode("utf-8", "replace")
m = re.search(r"UEFI-FB w=(\d+) h=(\d+)", log)
if not m:
    print("UEFI-PPM-BAD no UEFI-FB line in the serial log")
    sys.exit(1)
w, h = int(m.group(1)), int(m.group(2))
data = open(ppm_path, "rb").read()
parts = data.split(b"\n", 3)
if len(parts) < 4 or parts[0].strip() != b"P6":
    print("UEFI-PPM-BAD not a P6 ppm")
    sys.exit(1)
dims = parts[1].split()
pw, ph = int(dims[0]), int(dims[1])
px = parts[3]
if (pw, ph) != (w, h):
    print(f"UEFI-PPM-BAD geometry {pw}x{ph}, payload said {w}x{h}")
    sys.exit(1)
if len(px) < pw * ph * 3:
    print("UEFI-PPM-BAD short frame")
    sys.exit(1)
def pixel(x, y):
    o = (y * pw + x) * 3
    return tuple(px[o:o + 3])
if pixel(20, 20) != (255, 0, 0):
    print(f"UEFI-PPM-BAD red block pixel (20,20) = {pixel(20, 20)}")
    sys.exit(1)
if pixel(pw // 2, ph // 2) != (255, 255, 255):
    print(f"UEFI-PPM-BAD centre pixel = {pixel(pw // 2, ph // 2)}")
    sys.exit(1)
print(f"UEFI-PPM-OK {pw}x{ph}")
EOF
}

finish_uefi_run() { # <name> <log> <mon> <ppm> <pid>
    local name=$1 log=$2 mon=$3 ppm=$4 pid=$5
    local ok=0
    if uefi_wait_marker "$log" $pid \
        && uefi_mon_cmd "$mon" "screendump $ppm" \
        && check_uefi_ppm "$ppm" "$log" >"$WORK/$name-uefi.ppm.log" 2>&1; then
        ok=1
    fi
    uefi_mon_cmd "$mon" "quit" 2>/dev/null
    kill $pid 2>/dev/null
    wait $pid 2>/dev/null
    if [ $ok -eq 1 ]; then
        say_ok "$name/uefi: booted through the UEFI stub, marker UEFI-OK, $(cat "$WORK/$name-uefi.ppm.log")"
    else
        say_fail "$name/uefi: no UEFI-OK + frame proof; ppm: $(cat "$WORK/$name-uefi.ppm.log" 2>/dev/null); serial:"
        sed 's/^/    /' "$log" 2>/dev/null | tail -20
    fi
}

run_x86_uefi() {
    local log="$WORK/x86_64-uefi.serial" mon="$WORK/x86_64-uefi.mon" \
          ppm="$WORK/x86_64-uefi.ppm"
    if [ ! -f /usr/share/OVMF/OVMF_CODE_4M.fd ] \
        || [ ! -f /usr/share/OVMF/OVMF_VARS_4M.fd ]; then
        say_named "x86_64/uefi: OVMF firmware missing - variant not run here; CI leg: install ovmf and run this script"
        return
    fi
    build_uefi_stub x86_64 x86_64-windows-msvc BOOTX64.EFI \
        || { say_fail "x86_64/uefi: stub build"; return; }
    cp /usr/share/OVMF/OVMF_VARS_4M.fd "$WORK/ovmf-vars.fd" \
        || { say_fail "x86_64/uefi: OVMF vars copy"; return; }
    uefi_make_svcimg_dummy
    python3 "$TD/make_esp.py" "$WORK/esp-x86_64.img" \
        "EFI/BOOT/BOOTX64.EFI=$WORK/BOOTX64.EFI" \
        "EFI/BOOT/payload.bin=$WORK/x86_64-uefi.bin" \
        "EFI/BOOT/svcimg.bin=$WORK/svcimg-dummy.bin" \
        || { say_fail "x86_64/uefi: ESP image build"; return; }
    rm -f "$log" "$mon" "$ppm"
    qemu-system-x86_64 -machine q35 -m 128 \
        -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
        -drive if=pflash,format=raw,file="$WORK/ovmf-vars.fd" \
        -drive file="$WORK/esp-x86_64.img",format=raw,if=virtio \
        -vga std -display none \
        -serial file:"$log" -monitor unix:"$mon",server,nowait \
        -no-reboot >/dev/null 2>&1 &
    finish_uefi_run x86_64 "$log" "$mon" "$ppm" $!
}

run_aarch64_uefi() {
    local log="$WORK/aarch64-uefi.serial" mon="$WORK/aarch64-uefi.mon" \
          ppm="$WORK/aarch64-uefi.ppm"
    if [ ! -f /usr/share/AAVMF/AAVMF_CODE.fd ] \
        || [ ! -f /usr/share/AAVMF/AAVMF_VARS.fd ]; then
        say_named "aarch64/uefi: AAVMF firmware missing - variant not run here; CI leg: install qemu-efi-aarch64 and run this script"
        return
    fi
    build_uefi_stub aarch64 aarch64-windows-msvc BOOTAA64.EFI \
        || { say_fail "aarch64/uefi: stub build"; return; }
    cp /usr/share/AAVMF/AAVMF_CODE.fd "$WORK/aavmf-code.fd" \
        && cp /usr/share/AAVMF/AAVMF_VARS.fd "$WORK/aavmf-vars.fd" \
        && truncate -s 64M "$WORK/aavmf-code.fd" "$WORK/aavmf-vars.fd" \
        || { say_fail "aarch64/uefi: AAVMF flash copy"; return; }
    uefi_make_svcimg_dummy
    python3 "$TD/make_esp.py" "$WORK/esp-aarch64.img" \
        "EFI/BOOT/BOOTAA64.EFI=$WORK/BOOTAA64.EFI" \
        "EFI/BOOT/payload.bin=$WORK/aarch64-uefi.bin" \
        "EFI/BOOT/svcimg.bin=$WORK/svcimg-dummy.bin" \
        || { say_fail "aarch64/uefi: ESP image build"; return; }
    rm -f "$log" "$mon" "$ppm"
    # ramfb is the display that gives AAVMF a linear-framebuffer
    # GOP on this machine: the Bochs VGA gets no GOP bound under
    # AAVMF here, and the virtio-gpu GOP is Blt-only (no linear
    # framebuffer exists to hand over).
    qemu-system-aarch64 -machine virt -cpu cortex-a57 -m 128 \
        -drive if=pflash,format=raw,readonly=on,file="$WORK/aavmf-code.fd",unit=0 \
        -drive if=pflash,format=raw,file="$WORK/aavmf-vars.fd",unit=1 \
        -drive file="$WORK/esp-aarch64.img",format=raw,if=virtio \
        -device ramfb -display none \
        -serial file:"$log" -monitor unix:"$mon",server,nowait \
        -no-reboot >/dev/null 2>&1 &
    finish_uefi_run aarch64 "$log" "$mon" "$ppm" $!
}

run_riscv64_sbi() { # virtsbi under OpenSBI, behind the stack stub
    local log="$WORK/riscv64-virtsbi.serial"
    timeout 30 qemu-system-riscv64 -machine virt -cpu rv64,h=true -m 128 \
        -bios default -kernel "$WORK/rv-sbi-stub.bin" \
        -device loader,file="$WORK/riscv64-virtsbi.bin",addr=0x80210000 \
        -serial file:"$log" -display none \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "riscv64/virtsbi: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "VIRTSBI-OK" "$log"; then
        say_fail "riscv64/virtsbi: marker VIRTSBI-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "riscv64/virtsbi: marker VIRTSBI-OK, shutdown exit 0"
    fi
}

run_x86_ws() { # ws: the BIOS image, two CPUs
    local img="$WORK/x86_64-ws.img" log="$WORK/x86_64-ws.serial"
    build_x86_image "$WORK/x86_64-ws.bin" "$img" \
        || { say_fail "x86_64/ws: disk image build"; return; }
    timeout 60 qemu-system-x86_64 -machine pc -m 32 -smp 2 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -serial file:"$log" -display none \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 1 ]; then
        say_fail "x86_64/ws: qemu exit $rc, want 1 (payload rc 0); serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "WS-OK" "$log"; then
        say_fail "x86_64/ws: marker WS-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "x86_64/ws: marker WS-OK, payload rc 0"
    fi
}

run_x86_wsvirt() { # wsvirt under TCG: VMX is absent, the payload
                   # must report the named refusal (the real run
                   # is run_kvm_wsvirt.sh on a KVM host)
    local img="$WORK/x86_64-wsvirt.img" log="$WORK/x86_64-wsvirt.serial"
    build_x86_image "$WORK/x86_64-wsvirt.bin" "$img" \
        || { say_fail "x86_64/wsvirt: disk image build"; return; }
    timeout 30 qemu-system-x86_64 -machine pc -m 32 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -serial file:"$log" -display none \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 1 ]; then
        say_fail "x86_64/wsvirt: qemu exit $rc, want 1 (payload rc 0); serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "WSVIRT-NOVMX" "$log"; then
        say_fail "x86_64/wsvirt: marker WSVIRT-NOVMX missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "x86_64/wsvirt: TCG has no VMX, named refusal WSVIRT-NOVMX (real run: run_kvm_wsvirt.sh)"
    fi
}

run_aarch64_ws() { # ws: EL1 payload, CPU 1 parked in the ws stub
    local log="$WORK/aarch64-ws.serial"
    timeout 60 qemu-system-aarch64 \
        -machine "virt,gic-version=2,virtualization=on" \
        -cpu cortex-a57 -m 128 -smp 2 \
        -kernel "$WORK/a64-ws-stub.bin" \
        -device loader,file="$WORK/aarch64-ws.bin",addr=0x40100000 \
        -serial file:"$log" -display none -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "aarch64/ws: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "WS-OK" "$log"; then
        say_fail "aarch64/ws: marker WS-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "aarch64/ws: marker WS-OK, payload rc 0"
    fi
}

run_aarch64_wsvirt() { # wsvirt behind the EL2 stub
    run_aarch64_virt wsvirt "$WORK/a64-virt-stub.bin" WSVIRT-OK \
        "virt,gic-version=2,virtualization=on"
}

run_riscv64_ws() { # ws behind the parking stub, two harts
    local log="$WORK/riscv64-ws.serial"
    timeout 60 qemu-system-riscv64 -machine virt -cpu rv64 -m 128 -smp 2 \
        -bios none -kernel "$WORK/rv-ws-stub.bin" \
        -device loader,file="$WORK/riscv64-ws.bin",addr=0x80200000 \
        -serial file:"$log" -display none \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "riscv64/ws: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "WS-OK" "$log"; then
        say_fail "riscv64/ws: marker WS-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "riscv64/ws: marker WS-OK, payload rc 0"
    fi
}

run_riscv64_wsvirt() { # wsvirt behind the forwarding stub
    local log="$WORK/riscv64-wsvirt.serial"
    timeout 60 qemu-system-riscv64 -machine virt -cpu rv64,h=true -m 128 \
        -bios none -kernel "$WORK/rv-wsvirt-stub.bin" \
        -device loader,file="$WORK/riscv64-wsvirt.bin",addr=0x80200000 \
        -serial file:"$log" -display none \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "riscv64/wsvirt: qemu exit $rc, want 0; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    elif ! grep -q "WSVIRT-OK" "$log"; then
        say_fail "riscv64/wsvirt: marker WSVIRT-OK missing; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -20
    else
        say_ok "riscv64/wsvirt: marker WSVIRT-OK, payload rc 0"
    fi
}

# stubs for the loader-loaded architectures
if command -v aarch64-linux-gnu-as >/dev/null && command -v qemu-system-aarch64 >/dev/null; then
    aarch64-linux-gnu-as -o "$WORK/a64-stub.o" "$TD/stubs/aarch64-stub.S" \
        && aarch64-linux-gnu-ld -Ttext 0x40080000 \
             -o "$WORK/a64-stub.elf" "$WORK/a64-stub.o" \
        && aarch64-linux-gnu-objcopy -O binary \
             "$WORK/a64-stub.elf" "$WORK/a64-stub.bin" \
        || say_fail "aarch64: stub build"
    aarch64-linux-gnu-as -o "$WORK/a64-virt-stub.o" "$TD/stubs/aarch64-virt-stub.S" \
        && aarch64-linux-gnu-ld -Ttext 0x40080000 \
             -o "$WORK/a64-virt-stub.elf" "$WORK/a64-virt-stub.o" \
        && aarch64-linux-gnu-objcopy -O binary \
             "$WORK/a64-virt-stub.elf" "$WORK/a64-virt-stub.bin" \
        || say_fail "aarch64: virt stub build"
    aarch64-linux-gnu-as -o "$WORK/a64-ws-stub.o" "$TD/stubs/aarch64-ws-stub.S" \
        && aarch64-linux-gnu-ld -Ttext 0x40080000 \
             -o "$WORK/a64-ws-stub.elf" "$WORK/a64-ws-stub.o" \
        && aarch64-linux-gnu-objcopy -O binary \
             "$WORK/a64-ws-stub.elf" "$WORK/a64-ws-stub.bin" \
        || say_fail "aarch64: ws stub build"
    aarch64-linux-gnu-as -o "$WORK/a64-smc-stub.o" "$TD/stubs/aarch64-smc-stub.S" \
        && aarch64-linux-gnu-ld -Ttext 0x0 \
             -o "$WORK/a64-smc-stub.elf" "$WORK/a64-smc-stub.o" \
        && aarch64-linux-gnu-objcopy -O binary \
             "$WORK/a64-smc-stub.elf" "$WORK/a64-smc-stub.bin" \
        || say_fail "aarch64: smc stub build"
    aarch64-linux-gnu-as -o "$WORK/a64-sec-stub.o" "$TD/stubs/aarch64-sec-stub.S" \
        && aarch64-linux-gnu-ld -Ttext 0x0 \
             -o "$WORK/a64-sec-stub.elf" "$WORK/a64-sec-stub.o" \
        && aarch64-linux-gnu-objcopy -O binary \
             "$WORK/a64-sec-stub.elf" "$WORK/a64-sec-stub.bin" \
        || say_fail "aarch64: sec stub build"
else
    say_named "aarch64: qemu-system-aarch64 or aarch64-linux-gnu binutils missing - architecture not run here; CI leg: install qemu-system-arm + gcc-aarch64-linux-gnu and run this script"
fi
if command -v riscv64-linux-gnu-as >/dev/null && command -v qemu-system-riscv64 >/dev/null; then
    riscv64-linux-gnu-as -o "$WORK/rv-stub.o" "$TD/stubs/riscv64-stub.S" \
        && riscv64-linux-gnu-ld -Ttext 0x80000000 \
             -o "$WORK/rv-stub.elf" "$WORK/rv-stub.o" \
        && riscv64-linux-gnu-objcopy -O binary \
             "$WORK/rv-stub.elf" "$WORK/rv-stub.bin" \
        || say_fail "riscv64: stub build"
    riscv64-linux-gnu-as -o "$WORK/rv-virt-stub.o" "$TD/stubs/riscv64-virt-stub.S" \
        && riscv64-linux-gnu-ld -Ttext 0x80000000 \
             -o "$WORK/rv-virt-stub.elf" "$WORK/rv-virt-stub.o" \
        && riscv64-linux-gnu-objcopy -O binary \
             "$WORK/rv-virt-stub.elf" "$WORK/rv-virt-stub.bin" \
        || say_fail "riscv64: virt stub build"
    riscv64-linux-gnu-as -o "$WORK/rv-sbi-stub.o" "$TD/stubs/riscv64-sbi-stub.S" \
        && riscv64-linux-gnu-ld -Ttext 0x80200000 \
             -o "$WORK/rv-sbi-stub.elf" "$WORK/rv-sbi-stub.o" \
        && riscv64-linux-gnu-objcopy -O binary \
             "$WORK/rv-sbi-stub.elf" "$WORK/rv-sbi-stub.bin" \
        || say_fail "riscv64: sbi stub build"
    riscv64-linux-gnu-as -o "$WORK/rv-ws-stub.o" "$TD/stubs/riscv64-ws-stub.S" \
        && riscv64-linux-gnu-ld -Ttext 0x80000000 \
             -o "$WORK/rv-ws-stub.elf" "$WORK/rv-ws-stub.o" \
        && riscv64-linux-gnu-objcopy -O binary \
             "$WORK/rv-ws-stub.elf" "$WORK/rv-ws-stub.bin" \
        || say_fail "riscv64: ws stub build"
    riscv64-linux-gnu-as -o "$WORK/rv-wsvirt-stub.o" "$TD/stubs/riscv64-wsvirt-stub.S" \
        && riscv64-linux-gnu-ld -Ttext 0x80000000 \
             -o "$WORK/rv-wsvirt-stub.elf" "$WORK/rv-wsvirt-stub.o" \
        && riscv64-linux-gnu-objcopy -O binary \
             "$WORK/rv-wsvirt-stub.elf" "$WORK/rv-wsvirt-stub.bin" \
        || say_fail "riscv64: wsvirt stub build"
else
    say_named "riscv64: qemu-system-riscv64 or riscv64-linux-gnu binutils missing - architecture not run here; CI leg: install qemu-system-misc + gcc-riscv64-linux-gnu and run this script"
fi
if ! command -v qemu-system-x86_64 >/dev/null; then
    say_named "x86_64: qemu-system-x86_64 missing - architecture not run here; CI leg: install qemu-system-x86 and run this script"
fi

if [ $FAIL -eq 0 ]; then
    for t in $TESTS; do run_x86 $t; done
    for t in $TESTS; do
        if [ "$t" = wq ]; then run_aarch64_wq; else run_aarch64 $t; fi
    done
    for t in $TESTS; do run_riscv64 $t; done
    # virtx86's premise is an Intel-vendor CPU without VMX:
    # the model is pinned to the Intel vendor string (TCG has
    # no VMX under any model) with SVM removed, so the unified
    # face's refusal is the Intel-side E_NODEV and the AMD
    # substrate probe refuses by vendor.
    run_x86_virt virtx86 VIRTX86-OK "qemu64,vendor=GenuineIntel,-svm"
    run_x86_virt virtx86data VIRTX86DATA-OK
    run_x86_sev
    run_x86_model virtsvm VIRTSVM-OK qemu64,+npt
    run_x86_model virttdx VIRTTDX-OK qemu64,-svm
    run_x86_model virtprobe-svm VPROBE-OK qemu64,+npt
    run_x86_model virtprobe-none VPROBE-OK qemu64,-svm

    run_x86_model ccprobe-amd CCPROBE-OK qemu64,-svm
    run_x86_model ccprobe-intel CCPROBE-OK qemu64,vendor=GenuineIntel,-svm

    run_aarch64_virt virta64 "$WORK/a64-virt-stub.bin" VIRTA64-OK "virt,gic-version=2,virtualization=on"
    run_aarch64_smc
    run_aarch64_pt
    run_aarch64_sec secmon SECMON-OK
    run_aarch64_sec secfp SECFP-OK
    run_aarch64_sec cca CCA-OK
    run_aarch64_sec secfwsa SECFWSA-OK
    run_aarch64_sec secfwcca SECFWCCA-OK
    run_aarch64_optee
    run_aarch64_opteeta
    run_aarch64_optee_for secfw SECFW-OK
    run_riscv64_virt
    run_riscv64_sbi
    run_x86_ws
    run_aarch64_ws
    run_riscv64_ws
    run_x86_wsvirt
    run_aarch64_wsvirt
    run_riscv64_wsvirt
    if [ $UEFI_TOOLS -eq 1 ]; then
        run_x86_uefi
        run_aarch64_uefi
    fi
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "tinycplat: ALL PASS"
else
    echo "tinycplat: FAILURES (see above)"
fi
exit $FAIL
