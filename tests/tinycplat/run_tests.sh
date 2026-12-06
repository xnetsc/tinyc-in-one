#!/bin/bash
# Regression suite for the cpu-only platform library
# (libtinycplat.a): the library a flat program links by default
# on the x86_64-none, aarch64-none and riscv64-none targets.
# The archive also carries the virtualization layer
# (tinycvirt.h, round 141); its tests are the virt* programs
# at the bottom of this script, behind per-test stubs.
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

TESTS="smoke probe irq exc mix"
declare -A EXPECT_RC=([smoke]=42 [probe]=0 [irq]=0 [exc]=0 [mix]=0)
declare -A EXPECT_MARK=([smoke]="PLAT-SMOKE" [probe]="PROBE-OK" \
    [irq]="IRQ-OK" [exc]="EXC-OK" [mix]="MIX-OK")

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
    (cd vendor-tinycc && make "cross-$ct-none" >/dev/null 2>&1) \
        || { say_fail "$name: libtcc1 build"; return 1; }
    cp "vendor-tinycc/$ct-none-libtcc1.a" "$sroot/lib/libtcc1.a" \
        || { say_fail "$name: libtcc1 stage"; return 1; }
    "$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
        || { say_fail "$name: flatstart build"; return 1; }
    local objs="" f
    for f in tinycplat "tinycplat-$name" tinycvirt "tinycvirt-$name"; do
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
    tinycplat-x86_64-ops tinycplat-x86_64-vectors tinycvirt-x86_64-ops || true
build_stage aarch64  -DTCC_TARGET_ARM64    arm64 \
    tinycplat-aarch64-ops tinycplat-aarch64-vectors \
    tinycvirt-aarch64-ops tinycvirt-aarch64-vectors || true
build_stage riscv64  -DTCC_TARGET_RISCV64  riscv64 \
    tinycplat-riscv64-ops tinycplat-riscv64-trap \
    tinycvirt-riscv64-ops tinycvirt-riscv64-trap || true

# tinycsec (round 142) and the callback framework on top of
# it (round 143) are aarch64-only: their objects join the
# aarch64 stage archive after the stage is built.
if [ -x "$STAGE/tcc-aarch64-none" ]; then
    "$STAGE/tcc-aarch64-none" -c vendor-tinycc/lib/tinycsec-aarch64.c \
            -o "$WORK/obj-aarch64/tinycsec-aarch64.o" \
            -Ivendor-tinycc/lib \
        && "$STAGE/tcc-aarch64-none" -c \
            vendor-tinycc/lib/tinycsec-aarch64-ops.s \
            -o "$WORK/obj-aarch64/tinycsec-aarch64-ops.o" \
        && "$STAGE/tcc-aarch64-none" -c \
            vendor-tinycc/lib/tinycsecfw-aarch64.c \
            -o "$WORK/obj-aarch64/tinycsecfw-aarch64.o" \
            -Ivendor-tinycc/lib \
        && ar r "$STAGE/aarch64/lib/libtinycplat.a" \
            "$WORK/obj-aarch64/tinycsec-aarch64.o" \
            "$WORK/obj-aarch64/tinycsec-aarch64-ops.o" \
            "$WORK/obj-aarch64/tinycsecfw-aarch64.o" \
        && say_ok "aarch64: tinycsec + tinycsecfw objects added to libtinycplat.a" \
        || say_fail "aarch64: tinycsec build"
fi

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

link_payload x86_64   0x100000    virtx86 || say_fail "x86_64/virtx86: flat link: $(cat "$WORK/x86_64-virtx86.linklog")"
link_payload x86_64   0x100000    virtx86data || say_fail "x86_64/virtx86data: flat link: $(cat "$WORK/x86_64-virtx86data.linklog")"
link_payload aarch64  0x40100000  virta64 || say_fail "aarch64/virta64: flat link: $(cat "$WORK/aarch64-virta64.linklog")"
link_payload aarch64  0x40100000  virtsmc || say_fail "aarch64/virtsmc: flat link: $(cat "$WORK/aarch64-virtsmc.linklog")"
link_payload riscv64  0x80210000  virtsbi || say_fail "riscv64/virtsbi: flat link: $(cat "$WORK/riscv64-virtsbi.linklog")"

# tinycsec payloads (round 142): secmon / optee / cca behind
# the secure-monitor stub; secmon links its fake component in.
# Round 143 adds the framework payloads: secfw (in front of
# the real OP-TEE), secfwsa (framework alone), secfwcca (the
# framework's RMI class).
link_payload aarch64  0x40100000  optee || say_fail "aarch64/optee: flat link: $(cat "$WORK/aarch64-optee.linklog")"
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
if [ $FAIL -eq 0 ]; then
    "$STAGE/tcc-riscv64-none" -c "$TD/riscv64-guest-trap.s" \
        -o "$WORK/obj-riscv64/guest-trap.o" \
        && "$STAGE/tcc-riscv64-none" "$TD/virtrv.c" \
            "$WORK/obj-riscv64/guest-trap.o" \
            -Wl,-Ttext=0x80200000 -o "$WORK/riscv64-virtrv.bin" \
            2>"$WORK/riscv64-virtrv.linklog" \
        || say_fail "riscv64/virtrv: flat link: $(cat "$WORK/riscv64-virtrv.linklog")"
fi

run_x86_virt() { # <test> <marker>: payload rc 0 behind isa-debug-exit
    local t=${1:-virtx86} mark=${2:-VIRTX86-OK}
    local img="$WORK/x86_64-$t.img" log="$WORK/x86_64-$t.serial"
    build_x86_image "$WORK/x86_64-$t.bin" "$img" \
        || { say_fail "x86_64/$t: disk image build"; return; }
    timeout 30 qemu-system-x86_64 -machine pc -m 32 \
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
else
    say_named "riscv64: qemu-system-riscv64 or riscv64-linux-gnu binutils missing - architecture not run here; CI leg: install qemu-system-misc + gcc-riscv64-linux-gnu and run this script"
fi
if ! command -v qemu-system-x86_64 >/dev/null; then
    say_named "x86_64: qemu-system-x86_64 missing - architecture not run here; CI leg: install qemu-system-x86 and run this script"
fi

if [ $FAIL -eq 0 ]; then
    for t in $TESTS; do run_x86 $t; done
    for t in $TESTS; do run_aarch64 $t; done
    for t in $TESTS; do run_riscv64 $t; done
    run_x86_virt
    run_x86_virt virtx86data VIRTX86DATA-OK
    run_aarch64_virt virta64 "$WORK/a64-virt-stub.bin" VIRTA64-OK "virt,gic-version=2,virtualization=on"
    run_aarch64_smc
    run_aarch64_sec secmon SECMON-OK
    run_aarch64_sec cca CCA-OK
    run_aarch64_sec secfwsa SECFWSA-OK
    run_aarch64_sec secfwcca SECFWCCA-OK
    run_aarch64_optee
    run_aarch64_optee_for secfw SECFW-OK
    run_riscv64_virt
    run_riscv64_sbi
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "tinycplat: ALL PASS"
else
    echo "tinycplat: FAILURES (see above)"
fi
exit $FAIL
