#!/bin/bash
# Round 170: the confidential-computing convenience face
# (tinycplat-cc.h), one interface on every CPU.
#
# Legs:
#   host    - the detection conclusion on this machine
#             itself (an AMD CPU without SEV-SNP): NONE,
#             with the reason named.  Hosted build.
#   headers - the one header compiles, unchanged, for all
#             three targets (x86_64 / aarch64 / riscv64):
#             the interface does not fork per CPU.
#   cca     - the round-165 chain (TF-A with RME, TF-RMM,
#             QEMU with the RME property): one detect call
#             concludes CCA with every field true; one load
#             call builds the realm; one run call runs it
#             and lands its measurement in the handle; the
#             same image built by hand through the lower
#             face reports the same measurement, byte for
#             byte.
#   tz      - the round-142/143 monitor composition with
#             the real OP-TEE core: detection concludes
#             TrustZone with the partial fields named as
#             partial (no measurement on this face), and
#             load adopts the resident component.
#
# Assets (all under ~/workspace/envs, overridable): the
# CCA leg's are run_cca_realm.sh's; the TZ leg wants the
# OP-TEE vexpress-qemu_armv8a build products.  A missing
# asset is a named UNVERIFIED, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/cceasy-tests
STAGE=$WORK/stage
FAIL=0

ENVS=${TINYC_ENVS:-$HOME/workspace/envs}
QEMU_RME=${QEMU_RME:-$ENVS/qemu-src-11.1.4/build-rme/qemu-system-aarch64}
TFA_DIR=${TFA_DIR:-$ENVS/trusted-firmware-a}
RMM_DIR=${RMM_DIR:-$ENVS/tf-rmm}
RMM_IMG=${RMM_IMG:-$RMM_DIR/build-qemu/Release/rmm.img}
ARM_GNU=${ARM_GNU:-$ENVS/arm-gnu-toolchain/bin}
OPTEE_DIR=${TINYC_OPTEE_DIR:-$ENVS/optee_os/out/arm-plat-vexpress/core}

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

mkdir -p "$WORK" "$STAGE"

# config.h and tccdefs_.h are generated files (not in git);
# a fresh tree needs them generated once.
if [ ! -f vendor-tinycc/config.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null 2>&1) \
        || say_fail "vendor-tinycc configure"
fi
if [ ! -f vendor-tinycc/tccdefs_.h ]; then
    (cd vendor-tinycc && make tccdefs_.h >/dev/null 2>&1) \
        || say_fail "vendor-tinycc tccdefs"
fi

# ----------------------------------------------------------------
# Host leg: the detection conclusion on this very machine.
# ----------------------------------------------------------------

gcc -O2 -w -o "$WORK/cchost" "$TD/cchost.c" \
    vendor-tinycc/lib/tinycplat-cc.c \
    vendor-tinycc/lib/tinycplat-cc-x86_64.c \
    vendor-tinycc/lib/tinycvirt-plat-x86_64.c \
    vendor-tinycc/lib/tinycvirt-sev-x86_64.c \
    vendor-tinycc/lib/tinycvirt.c \
    vendor-tinycc/lib/tinycsnp-ld.c \
    vendor-tinycc/lib/tinycsha384.c \
    vendor-tinycc/lib/tinycvirt-sev-ops.s \
    -Ivendor-tinycc/lib -Ifreestanding-include \
    2>"$WORK/cchost.buildlog" \
    || say_fail "host: build: $(cat "$WORK/cchost.buildlog")"
if [ -x "$WORK/cchost" ]; then
    "$WORK/cchost" >"$WORK/cchost.out" 2>&1 \
        && grep -q "CCHOST-OK" "$WORK/cchost.out" \
        && say_ok "host: $(head -1 "$WORK/cchost.out")" \
        || { say_fail "host: conclusion:"; sed 's/^/    /' "$WORK/cchost.out"; }
fi

# ----------------------------------------------------------------
# Header leg: the one header, compiled for every target.
# ----------------------------------------------------------------

cat > "$WORK/ccprobe-header.c" <<'EOF'
#include "tinycplat-cc.h"
unsigned long cc_header_probe(void)
{
    return (unsigned long)sizeof(struct tinycplat_cc) +
           (unsigned long)sizeof(struct tinycplat_cc_status) +
           (unsigned long)sizeof(struct tinycplat_cc_options);
}
EOF

build_probe_cc() { # <name> <target-def>
    local cc=$STAGE/tcc-$1-none
    if [ ! -x "$cc" ]; then
        gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
            $2 -DTARGETOS_NONE=1 \
            -DCONFIG_SYSROOT="\"$STAGE/$1\"" \
            -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
            -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
            -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
            -ldl -lm -lpthread || return 1
    fi
    mkdir -p "$STAGE/$1/include" "$STAGE/$1/include-libc" "$STAGE/$1/lib"
    cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h \
        "$STAGE/$1/include/" 2>/dev/null
    cp freestanding-include/*.h "$STAGE/$1/include-libc/"
    return 0
}

for spec in "x86_64 -DTCC_TARGET_X86_64" \
            "aarch64 -DTCC_TARGET_ARM64" \
            "riscv64 -DTCC_TARGET_RISCV64"; do
    set -- $spec
    if build_probe_cc "$1" "$2"; then
        if "$STAGE/tcc-$1-none" -c "$WORK/ccprobe-header.c" \
                -o "$WORK/ccprobe-header-$1.o" \
                -Ivendor-tinycc/lib 2>"$WORK/ccprobe-header-$1.log"; then
            say_ok "headers: tinycplat-cc.h compiles for $1"
        else
            say_fail "headers: $1: $(cat "$WORK/ccprobe-header-$1.log")"
        fi
    else
        say_fail "headers: $1 test compiler build"
    fi
done

# ----------------------------------------------------------------
# The aarch64 stage (the round-165 staging, plus the
# convenience face's objects and the flat start shim).
# ----------------------------------------------------------------

build_stage_aarch64() {
    local sroot=$STAGE/aarch64
    local cc=$STAGE/tcc-aarch64-none
    mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
             "$WORK/obj-aarch64"
    if [ ! -x "$cc" ]; then
        gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
            -DTCC_TARGET_ARM64 -DTARGETOS_NONE=1 \
            -DCONFIG_SYSROOT="\"$sroot\"" \
            -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
            -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
            -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
            -ldl -lm -lpthread || return 1
    fi
    cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h \
        "$sroot/include/"
    cp freestanding-include/*.h "$sroot/include-libc/"
    (cd vendor-tinycc && make cross-arm64-none >/dev/null 2>&1) \
        || return 1
    cp vendor-tinycc/arm64-none-libtcc1.a "$sroot/lib/libtcc1.a" \
        || return 1
    "$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
        || return 1
    local objs="" f
    for f in tinycplat tinycplat-aarch64 tinycvirt tinycvirt-aarch64 \
             tinycsec-aarch64 tinycsecfw-aarch64 \
             tinycplat-cc tinycplat-cc-aarch64; do
        "$cc" -c "vendor-tinycc/lib/$f.c" \
            -o "$WORK/obj-aarch64/$f.o" -Ivendor-tinycc/lib \
            || return 1
        objs="$objs $WORK/obj-aarch64/$f.o"
    done
    for f in tinycplat-aarch64-ops tinycplat-aarch64-vectors \
             tinycvirt-aarch64-ops tinycvirt-aarch64-vectors \
             tinycsec-aarch64-ops; do
        "$cc" -c "vendor-tinycc/lib/$f.s" \
            -o "$WORK/obj-aarch64/$f.o" || return 1
        objs="$objs $WORK/obj-aarch64/$f.o"
    done
    ar rcs "$sroot/lib/libtinycplat.a" $objs || return 1
    # The deployment-unit gate: payloads that reference the
    # service surface link only with the target's service
    # pair in a library path (they are placed beside the
    # output).  Build the tree's real peer pair from source
    # and stage it with the archive.
    SVC_OUT="$WORK/svcimg" \
        bash service-image/build-peer-image.sh >/dev/null 2>&1 \
        || return 1
    cp "$WORK/svcimg/service-aarch64-peer-none.img" "$sroot/lib/" \
        || return 1
    cp "$WORK/svcimg/peerplan.bin" "$sroot/lib/peerplan-aarch64.bin" \
        || return 1
    # The monitor composition's SMC stub (the TZ leg's
    # firmware), built with the system cross assembler as
    # in the round-165 suite - TCC's assembler does not
    # take its system-register operands.
    if command -v aarch64-linux-gnu-as >/dev/null; then
        aarch64-linux-gnu-as -o "$WORK/a64-sec-stub.o" \
            "$TD/stubs/aarch64-sec-stub.S" || return 1
        aarch64-linux-gnu-ld -Ttext 0x0 \
            -o "$WORK/a64-sec-stub.elf" "$WORK/a64-sec-stub.o" \
            || return 1
        aarch64-linux-gnu-objcopy -O binary \
            "$WORK/a64-sec-stub.elf" "$WORK/a64-sec-stub.bin" \
            || return 1
    fi
    return 0
}

build_stage_aarch64 \
    && say_ok "aarch64: stage built" \
    || { say_fail "aarch64: stage build"; exit 1; }

CC=$STAGE/tcc-aarch64-none

# ----------------------------------------------------------------
# CCA leg.
# ----------------------------------------------------------------

cca_leg() {
    for a in "$QEMU_RME" "$RMM_IMG" "$TFA_DIR/Makefile" \
             "$ARM_GNU/aarch64-none-elf-gcc"; do
        [ -e "$a" ] || { say_named "cca: missing asset: $a"; return; }
    done

    "$CC" -c "$TD/realmpay-entry.s" -o "$WORK/cceasypay-entry.o" \
        || { say_fail "cca: guest entry assemble"; return; }
    "$CC" -nostdlib "$WORK/cceasypay-entry.o" "$TD/cceasypay.c" \
        -ltcc1 -Wl,-Ttext=0 -o "$WORK/cceasypay.bin" \
        2>"$WORK/cceasypay.linklog" \
        || { say_fail "cca: guest link: $(cat "$WORK/cceasypay.linklog")"; return; }
    local sz
    sz=$(stat -c %s "$WORK/cceasypay.bin")
    [ "$sz" -le 16384 ] \
        || { say_fail "cca: guest image $sz bytes exceeds four granules"; return; }
    truncate -s 16384 "$WORK/cceasypay.bin"
    say_ok "cca: guest image built ($sz bytes, padded to 16384)"

    python3 - "$WORK/cceasypay.bin" "$WORK/cceasy-image.h" <<'EOF'
import sys
data = open(sys.argv[1], 'rb').read()
with open(sys.argv[2], 'w') as f:
    f.write("/* generated by run_cc_easy.sh from cceasypay.bin */\n")
    f.write("static const unsigned char realm_image[] = {\n")
    for i in range(0, len(data), 12):
        f.write("    " + ",".join(str(b) for b in data[i:i+12]) + ",\n")
    f.write("};\n")
    f.write("static const unsigned long realm_image_size = %d;\n" % len(data))
EOF

    "$CC" -c "$TD/ccarealm-entry.s" -o "$WORK/cceasy-entry.o" \
        || { say_fail "cca: host entry assemble"; return; }
    "$CC" -nostdlib "$WORK/cceasy-entry.o" "$TD/cceasy.c" \
        -I"$WORK" -ltinycplat -ltcc1 -Wl,-Ttext=0x60000000 \
        -o "$WORK/cceasy.bin" 2>"$WORK/cceasy.linklog" \
        || { say_fail "cca: host link: $(cat "$WORK/cceasy.linklog")"; return; }
    say_ok "cca: BL33 payload linked"

    export PATH=$ARM_GNU:$PATH
    export TMPDIR=${TMPDIR:-$ENVS/qemu-tmp}
    mkdir -p "$TMPDIR"
    local tfa_out=$TFA_DIR/build/qemu/release
    make -C "$TFA_DIR" PLAT=qemu ENABLE_RME=1 \
        QEMU_USE_GIC_DRIVER=QEMU_GICV3 \
        RMM="$RMM_IMG" BL33="$WORK/cceasy.bin" \
        CROSS_COMPILE=aarch64-none-elf- all fip \
        >"$WORK/tfa-build.log" 2>&1 \
        || { say_fail "cca: TF-A build (see $WORK/tfa-build.log)"; return; }
    say_ok "cca: TF-A built with RME, RMM and BL33 in the FIP"

    local flash=$WORK/flash.bin
    dd if="$tfa_out/bl1.bin" of="$flash" bs=4096 conv=notrunc \
        2>/dev/null
    dd if="$tfa_out/fip.bin" of="$flash" bs=4096 seek=64 \
        conv=notrunc 2>/dev/null

    local log=$WORK/cceasy.serial
    timeout 240 "$QEMU_RME" \
        -machine virt,secure=on,gic-version=3,virtualization=on \
        -cpu max,x-rme=on -m 2048 -smp 1 \
        -bios "$flash" \
        -serial file:"$log" -display none -semihosting -no-reboot \
        >/dev/null 2>&1
    say_ok "cca: qemu exited rc=$? (log: $log)"

    local m
    for m in "CCEASY-BOOT" "CCEASY-DETECT-OK" "CCEASY-LOAD-OK" \
             "CCEASY-RUN-OK" "CCEASY-DESTROY-OK" \
             "CCEASY-MEASURE-MATCH" "CCEASY-DIRECT-OK" "CCEASY-OK"; do
        if grep -q "$m" "$log"; then
            say_ok "cca marker: $m"
        else
            say_fail "cca marker missing: $m"
        fi
    done
    if grep -q "CCEASY-FAIL" "$log"; then
        say_fail "cca payload reported failures:"
        grep "CCEASY-FAIL" "$log" | sed 's/^/    /'
    fi
}

cca_leg

# ----------------------------------------------------------------
# TZ leg: the monitor composition with the real OP-TEE core.
# ----------------------------------------------------------------

tz_leg() {
    if [ ! -f "$WORK/a64-sec-stub.bin" ]; then
        say_named "tz: aarch64-linux-gnu binutils missing - sec stub not built, leg not run here"
        return
    fi
    if [ ! -f "$OPTEE_DIR/tee-header_v2.bin" ] || \
       [ ! -f "$OPTEE_DIR/tee-pager_v2.bin" ]; then
        say_named "tz: OP-TEE v2 image parts not found in $OPTEE_DIR - component not run here"
        return
    fi
    if ! command -v qemu-system-aarch64 >/dev/null; then
        say_named "tz: qemu-system-aarch64 missing - leg not run here"
        return
    fi
    cat "$OPTEE_DIR/tee-header_v2.bin" "$OPTEE_DIR/tee-pager_v2.bin" \
        "$OPTEE_DIR/tee-pageable_v2.bin" > "$WORK/tee-v2.bin" 2>/dev/null \
        || { say_fail "tz: v2 image assembly"; return; }

    "$CC" "$TD/cctz.c" -Wl,-Ttext=0x40100000 \
        -o "$WORK/aarch64-cctz.bin" 2>"$WORK/cctz.linklog" \
        || { say_fail "tz: payload link: $(cat "$WORK/cctz.linklog")"; return; }

    timeout 10 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2,dumpdtb=$WORK/qemu-virt.dtb" \
        -cpu cortex-a57 -m 1024 -display none -serial none \
        >/dev/null 2>&1
    [ -f "$WORK/qemu-virt.dtb" ] \
        || { say_fail "tz: DTB dump failed"; return; }

    local log=$WORK/cctz.serial slog=$WORK/cctz.secure-serial
    timeout 60 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2" -cpu cortex-a57 -m 1024 \
        -bios "$WORK/a64-sec-stub.bin" \
        -device loader,file="$WORK/aarch64-cctz.bin",addr=0x40100000 \
        -device loader,file="$WORK/tee-v2.bin",addr=0x44000000 \
        -device loader,file="$WORK/qemu-virt.dtb",addr=0x46000000 \
        -serial file:"$log" -serial file:"$slog" -display none \
        -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "tz: qemu exit $rc, want 0; serial:"
        sed 's/^/    /' "$log" 2>/dev/null | head -30
    elif ! grep -q "CCTZ-OK" "$log"; then
        say_fail "tz: marker CCTZ-OK missing; serial:"
        sed 's/^/    /' "$log" 2>/dev/null | head -30
    else
        say_ok "tz: marker CCTZ-OK, payload rc 0"
    fi
    if grep -q "CCTZ-FAIL" "$log" 2>/dev/null; then
        say_fail "tz payload reported failures:"
        grep "CCTZ-FAIL" "$log" | sed 's/^/    /'
    fi
}

tz_leg

echo
[ $FAIL -eq 0 ] && echo "cceasy: ALL PASS" || echo "cceasy: FAILURES"
exit $FAIL
