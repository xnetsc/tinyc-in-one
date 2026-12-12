#!/bin/bash
# Round 179 (surface aligned in round 187): constructing the
# TrustZone firmware environment through the library surface
# (tinycsec-fwenv.h).
#
# Legs (both behind the round-142 monitor composition's SMC
# stub, with the real OP-TEE 4.7.0 core as the component):
#   mem  - the component image is handed to the one-call
#          construction as a memory image.  The parameter
#          discipline is probed first (a field set for the
#          unselected source, and an unknown flag bit, are
#          refused by name), a zeroed image is refused next
#          (the loader's magic verdict, named in the info),
#          then the real construction runs: the round-142
#          five fastcalls answer with OP-TEE's own values
#          and the round-143 three-way decisions are
#          exercised over the framework station the
#          construction installed.
#   chan - the image starts in the service side's storage
#          area and nowhere else; the construction enters a
#          service-side agent that pushes it over the
#          delivery channel into the monitor's staging area.
#          The same discipline probes run first, an oversize
#          declaration is refused next (the staging verdict,
#          with the expected/actual pair), then the real
#          transfer constructs the same environment and the
#          same client checks run.
#
# Assets (under ~/workspace/envs, overridable): the OP-TEE
# vexpress-qemu_armv8a build products.  A missing asset is a
# named UNVERIFIED, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/secfwenv-tests
STAGE=$WORK/stage
FAIL=0

ENVS=${TINYC_ENVS:-$HOME/workspace/envs}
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
# The aarch64 stage (the round-165/170 staging, with the
# round-179 construction TU added to the archive).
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
             tinycsec-fwenv-aarch64; do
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
# Shared assets: the OP-TEE v2 blob and the machine DTB.
# ----------------------------------------------------------------

assets_ready=1
if [ ! -f "$WORK/a64-sec-stub.bin" ]; then
    say_named "aarch64-linux-gnu binutils missing - sec stub not built, legs not run here"
    assets_ready=0
fi
if [ ! -f "$OPTEE_DIR/tee-header_v2.bin" ] || \
   [ ! -f "$OPTEE_DIR/tee-pager_v2.bin" ]; then
    say_named "OP-TEE v2 image parts not found in $OPTEE_DIR - component not run here"
    assets_ready=0
fi
if ! command -v qemu-system-aarch64 >/dev/null; then
    say_named "qemu-system-aarch64 missing - legs not run here"
    assets_ready=0
fi

if [ $assets_ready -eq 1 ]; then
    cat "$OPTEE_DIR/tee-header_v2.bin" "$OPTEE_DIR/tee-pager_v2.bin" \
        "$OPTEE_DIR/tee-pageable_v2.bin" > "$WORK/tee-v2.bin" \
        2>/dev/null || say_fail "v2 image assembly"
    timeout 10 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2,dumpdtb=$WORK/qemu-virt.dtb" \
        -cpu cortex-a57 -m 1024 -display none -serial none \
        >/dev/null 2>&1
    [ -f "$WORK/qemu-virt.dtb" ] || say_fail "DTB dump failed"
fi

# run_leg <name> <define> <blob-addr> <ok-marker>
run_leg() {
    local name=$1 def=$2 blobaddr=$3 mark=$4
    [ $assets_ready -eq 1 ] || return
    "$CC" $def "$TD/secfwenv.c" -Wl,-Ttext=0x40100000 \
        -o "$WORK/aarch64-secfw-$name.bin" \
        2>"$WORK/secfw-$name.linklog" \
        || { say_fail "$name: payload link: $(cat "$WORK/secfw-$name.linklog")"; return; }
    local log=$WORK/secfw-$name.serial slog=$WORK/secfw-$name.secure-serial
    timeout 120 qemu-system-aarch64 \
        -machine "virt,secure=on,gic-version=2" -cpu cortex-a57 \
        -m 1024 \
        -bios "$WORK/a64-sec-stub.bin" \
        -device loader,file="$WORK/aarch64-secfw-$name.bin",addr=0x40100000 \
        -device loader,file="$WORK/tee-v2.bin",addr=$blobaddr \
        -device loader,file="$WORK/qemu-virt.dtb",addr=0x46000000 \
        -serial file:"$log" -serial file:"$slog" -display none \
        -semihosting \
        -no-reboot >/dev/null 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
        say_fail "$name: qemu exit $rc, want 0; serial:"
        sed 's/^/    /' "$log" 2>/dev/null | head -30
        return
    fi
    if ! grep -q "SECFW-DISC-OK" "$log"; then
        say_fail "$name: marker SECFW-DISC-OK missing; serial:"
        sed 's/^/    /' "$log" 2>/dev/null | head -30
    elif ! grep -q "SECFW-NEG-OK" "$log"; then
        say_fail "$name: marker SECFW-NEG-OK missing; serial:"
        sed 's/^/    /' "$log" 2>/dev/null | head -30
    elif ! grep -q "$mark" "$log"; then
        say_fail "$name: marker $mark missing; serial:"
        sed 's/^/    /' "$log" 2>/dev/null | head -30
    else
        say_ok "$name: markers SECFW-DISC-OK + SECFW-NEG-OK + $mark, payload rc 0"
    fi
    if grep -q "SECFW-FAIL" "$log" 2>/dev/null; then
        say_fail "$name payload reported failures:"
        grep "SECFW-FAIL" "$log" | sed 's/^/    /'
    fi
    if grep -q "OP-TEE" "$slog" 2>/dev/null; then
        say_ok "$name: OP-TEE banner on the secure console"
    else
        say_fail "$name: OP-TEE banner missing on the secure console"
    fi
}

run_leg mem  -DSECFW_MEMORY  0x44000000 SECFW-MEM-OK
run_leg chan -DSECFW_CHANNEL 0x48000000 SECFW-CHAN-OK

echo
[ $FAIL -eq 0 ] && echo "secfwenv: ALL PASS" || echo "secfwenv: FAILURES"
exit $FAIL
