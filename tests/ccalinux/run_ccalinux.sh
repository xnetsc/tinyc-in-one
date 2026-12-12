#!/bin/bash
# Rounds 188 + 194: boot a real Linux kernel as a CCA
# realm guest, through each of the library's three faces.
#
# The full CCA firmware chain of round 165 (TF-A with
# ENABLE_RME=1, TF-RMM resident).  Three host payloads run
# as BL33, one per face, each loading the same composed
# image (a mainline >= 6.14 kernel - a test fixture built
# in the envs tree; guest images are never in this repo -
# at IPA 0, a device tree at IPA 0x1800000 handed over in
# x0), emulating the PL011 and the GIC through the realm's
# MMIO exits, and running the guest until it powers itself
# off:
#
#   leg A (ccalinux.c, round 188): the realm is built and
#     torn down by hand through the layer-1 secure-world
#     face (tinycsec.h), its pages split between measured
#     creations (kernel and device tree) and unmeasured
#     ones; rim_model.py replays the steps the payload
#     prints.
#   leg B (ccalinuxsvc.c, round 194): the CCA assistant
#     face (tinyccca.h) launches the realm from the image
#     the service side holds (the ccasvc rig's double and
#     the shipped custody core), with the entry state
#     stated on the create call; the run is driven through
#     the realm object the face lends, and destroy is
#     followed by a second launch on the same pool.
#   leg C (ccalinuxcc.c, round 194): the convenience
#     layer (tinycplat-cc.h) loads the caller's own image
#     memory with the entry state stated on the image
#     record; the run is driven through the realm object
#     the loaded handle carries, and destroy is followed
#     by a second load on the same pool.
#
# The guest runs an ordinary static init which reports
# the kernel's RSI version line and an attestation token
# taken through the standard TSM interface; this script
# asserts on the serial evidence and on the offline
# models' check that the token's initial measurement is
# exactly what each payload loaded (rim_model_svc.py
# computes the upper faces' fixed launch sequence).

#
# Assets (all under ~/workspace/envs, overridable):
#   QEMU_RME     qemu-system-aarch64 with the x-rme CPU
#   TFA_DIR      TF-A source tree (v2.16.0)
#   RMM_IMG      TF-RMM qemu build product
#   ARM_GNU      aarch64-none-elf toolchain bin directory
#   GUEST_DIR    the guest fixture tree (kernel source,
#                build output, init) - see the round CHECK
#   DTC          device tree compiler
# A missing asset is a named UNVERIFIED, never a silent
# skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/ccalinux
WORK=$ROOT/build/ccalinux-tests
STAGE=$WORK/stage
FAIL=0

ENVS=${TINYC_ENVS:-$HOME/workspace/envs}
QEMU_RME=${QEMU_RME:-$ENVS/qemu-src-11.1.4/build-rme/qemu-system-aarch64}
TFA_DIR=${TFA_DIR:-$ENVS/trusted-firmware-a}
RMM_IMG=${RMM_IMG:-$ENVS/tf-rmm/build-qemu/Release/rmm.img}
ARM_GNU=${ARM_GNU:-$ENVS/arm-gnu-toolchain/bin}
GUEST_DIR=${GUEST_DIR:-$ENVS/linux-cca-guest}
KERNEL_IMG=${KERNEL_IMG:-$GUEST_DIR/build/arch/arm64/boot/Image}
DTC=${DTC:-dtc}
TFA_BUILD=${TFA_BUILD:-$ENVS/tfa-build-r188}

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

for a in "$QEMU_RME" "$RMM_IMG" "$TFA_DIR/Makefile" \
         "$ARM_GNU/aarch64-none-elf-gcc" "$KERNEL_IMG"; do
    [ -e "$a" ] || say_named "missing asset: $a"
done
command -v "$DTC" >/dev/null 2>&1 || say_named "missing asset: dtc"
[ $FAIL -eq 0 ] || exit 1

mkdir -p "$WORK" "$STAGE"

# ----------------------------------------------------------------
# Stage the aarch64 test compiler and the platform archive
# (the same staging run_cca_realm.sh performs).
# ----------------------------------------------------------------

build_stage_aarch64() {
    local sroot=$STAGE/aarch64
    local cc=$STAGE/tcc-aarch64-none
    mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
             "$WORK/obj-aarch64"
    if [ ! -f vendor-tinycc/config.h ]; then
        (cd vendor-tinycc && ./configure >/dev/null 2>&1) \
            || return 1
    fi
    if [ ! -f vendor-tinycc/tccdefs_.h ]; then
        (cd vendor-tinycc && make tccdefs_.h >/dev/null 2>&1) \
            || return 1
    fi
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
    cp -r freestanding-include/sys "$sroot/include-libc/"

    (cd vendor-tinycc && make cross-arm64-none >/dev/null 2>&1) \
        || return 1
    cp vendor-tinycc/arm64-none-libtcc1.a "$sroot/lib/libtcc1.a" \
        || return 1
    local objs="" f
    for f in tinycplat tinycplat-aarch64 tinycplat-pci \
             tinycplat-heap tinycplat-wq tinycplat-display \
             tinycplat-display-font tinycplat-stdio \
             tinycplat-stdio-fmt tinycvirt tinycvirt-aarch64 \
             tinycvirt-svc tinycvirt-ccasvc \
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
    for f in tinycsec-aarch64 tinycsecfw-aarch64; do
        "$cc" -c "vendor-tinycc/lib/$f.c" \
            -o "$WORK/obj-aarch64/$f.o" -Ivendor-tinycc/lib \
            || return 1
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

    return 0
}

build_stage_aarch64 \
    && say_ok "aarch64: stage built" \
    || { say_fail "aarch64: stage build"; exit 1; }

CC=$STAGE/tcc-aarch64-none

# ----------------------------------------------------------------
# The device tree and the generated image-size header.
# ----------------------------------------------------------------

"$DTC" -I dts -O dtb -o "$WORK/realm.dtb" "$TD/realm.dts" \
    2>"$WORK/dtc.log" \
    || { say_fail "dtc: $(cat "$WORK/dtc.log")"; exit 1; }
say_ok "realm.dtb: compiled ($(stat -c %s "$WORK/realm.dtb") bytes)"

KSIZE=$(stat -c %s "$KERNEL_IMG")
DSIZE=$(stat -c %s "$WORK/realm.dtb")
{
    echo "/* generated by run_ccalinux.sh */"
    echo "static const unsigned long kernel_size = ${KSIZE}ul;"
    echo "static const unsigned long dtb_size = ${DSIZE}ul;"
} > "$WORK/ccalinux-image.h"
say_ok "guest kernel: $KSIZE bytes (fixture in envs, not in repo)"

# ----------------------------------------------------------------
# The host payload (BL33), linked at 0x60000000.
# ----------------------------------------------------------------

"$CC" -c "$TD/ccalinux-entry.s" -o "$WORK/ccalinux-entry.o" \
    || { say_fail "ccalinux entry assemble"; exit 1; }
"$CC" -nostdlib "$WORK/ccalinux-entry.o" "$TD/ccalinux.c" \
    -I"$WORK" -ltinycplat -ltcc1 -Wl,-Ttext=0x60000000 \
    -o "$WORK/ccalinux.bin" 2>"$WORK/ccalinux.linklog" \
    || { say_fail "ccalinux link: $(cat "$WORK/ccalinux.linklog")";
         exit 1; }
say_ok "ccalinux: BL33 payload linked"

# ----------------------------------------------------------------
# TF-A with RME, TF-RMM in the FIP, our payload as BL33.
# Private BUILD_BASE: the shared TF-A output tree is used
# by other rounds' legs and may be mid-rebuild.
# ----------------------------------------------------------------

export PATH=$ARM_GNU:$PATH
export TMPDIR=${TMPDIR:-$ENVS/qemu-tmp}
mkdir -p "$TMPDIR"
make -C "$TFA_DIR" PLAT=qemu ENABLE_RME=1 \
    BUILD_BASE="$TFA_BUILD" \
    QEMU_USE_GIC_DRIVER=QEMU_GICV3 \
    RMM="$RMM_IMG" BL33="$WORK/ccalinux.bin" \
    CROSS_COMPILE=aarch64-none-elf- all fip \
    >"$WORK/tfa-build.log" 2>&1 \
    || { say_fail "TF-A build (see $WORK/tfa-build.log)"; exit 1; }
say_ok "TF-A: built with RME, RMM and BL33 in the FIP"

TFA_OUT=$TFA_BUILD/qemu/release
FLASH=$WORK/flash.bin
dd if="$TFA_OUT/bl1.bin" of="$FLASH" bs=4096 conv=notrunc \
    2>/dev/null
dd if="$TFA_OUT/fip.bin" of="$FLASH" bs=4096 seek=64 \
    conv=notrunc 2>/dev/null

# ----------------------------------------------------------------
# Boot the chain; the guest kernel and device tree are
# staged into host memory by loader devices, at the
# addresses ccalinux.c reads them from.
# ----------------------------------------------------------------

LOG=$WORK/ccalinux.serial
timeout 2400 "$QEMU_RME" \
    -machine virt,secure=on,gic-version=3,virtualization=on \
    -cpu max,x-rme=on -m 2048 -smp 1 \
    -bios "$FLASH" \
    -device loader,file="$KERNEL_IMG",addr=0x90000000 \
    -device loader,file="$WORK/realm.dtb",addr=0x91000000 \
    -serial file:"$LOG" -display none -semihosting -no-reboot \
    >/dev/null 2>&1
QRC=$?
say_ok "qemu exited rc=$QRC (log: $LOG)"

for m in "CCALINUX-BOOT" "CCALINUX RMM-ACTIVE" \
         "CCALINUX-SETUP-OK" "Linux version 6.14" \
         "CCALINUX-INIT entered" "CCALINUX-INIT-DONE" \
         "CCALINUX-RUN-OK" "CCALINUX-TEARDOWN-OK" "CCALINUX-OK"; do
    if grep -q "$m" "$LOG"; then
        say_ok "marker: $m"
    else
        say_fail "marker missing: $m"
    fi
done
grep -q "CCALINUX-UNAME sysname=Linux release=6.14" "$LOG" \
    && say_ok "guest uname: Linux 6.14 in the realm" \
    || say_fail "guest uname line missing"
grep -q "CCALINUX-RSI-LINE RME: Using RSI version" "$LOG" \
    && say_ok "guest RSI version line: $(grep -o 'CCALINUX-RSI-LINE.*' "$LOG" | head -1)" \
    || say_fail "guest RSI version line missing"
grep -q "CCALINUX-PROVIDER arm_cca_guest" "$LOG" \
    && say_ok "guest TSM provider: arm_cca_guest" \
    || say_fail "guest TSM provider line missing"
grep -q "CCALINUX-TOKEN len=" "$LOG" \
    && say_ok "guest token: $(grep -o 'CCALINUX-TOKEN len=[0-9]* fnv1a=[0-9a-f]*' "$LOG" | head -1)" \
    || say_fail "guest token line missing"
if grep -q "CCALINUX-FAIL" "$LOG"; then
    say_fail "payload reported failures:"
    grep "CCALINUX-FAIL" "$LOG" | sed 's/^/    /'
fi
if grep -q "Kernel panic" "$LOG"; then
    say_fail "guest kernel panicked:"
    grep -A2 "Kernel panic" "$LOG" | sed 's/^/    /'
fi

python3 "$TD/rim_model.py" "$LOG" "$KERNEL_IMG" "$WORK/realm.dtb" \
    && say_ok "rim model: token measurement matches the loaded image" \
    || say_fail "rim model check"

# ----------------------------------------------------------------
# Legs B and C (round 194): the same boot through the two
# upper faces.  Shared steps: rebuild TF-A with the leg's
# payload as BL33 (the same private BUILD_BASE, rebuilt
# per leg), compose the flash, boot with the same staged
# fixtures, and assert the guest-side evidence every leg
# must produce.
# ----------------------------------------------------------------

check_guest() {  # $1 = serial log, $2 = leg label
    local log=$1 label=$2 m
    for m in "Linux version 6.14" "CCALINUX-INIT entered" \
             "CCALINUX-INIT-DONE"; do
        if grep -q "$m" "$log"; then
            say_ok "$label guest marker: $m"
        else
            say_fail "$label guest marker missing: $m"
        fi
    done
    grep -q "CCALINUX-UNAME sysname=Linux release=6.14" "$log" \
        && say_ok "$label guest uname: Linux 6.14 in the realm" \
        || say_fail "$label guest uname line missing"
    grep -q "CCALINUX-RSI-LINE RME: Using RSI version" "$log" \
        && say_ok "$label guest RSI version line: $(grep -o 'CCALINUX-RSI-LINE.*' "$log" | head -1)" \
        || say_fail "$label guest RSI version line missing"
    grep -q "CCALINUX-PROVIDER arm_cca_guest" "$log" \
        && say_ok "$label guest TSM provider: arm_cca_guest" \
        || say_fail "$label guest TSM provider line missing"
    grep -q "CCALINUX-TOKEN len=" "$log" \
        && say_ok "$label guest token: $(grep -o 'CCALINUX-TOKEN len=[0-9]* fnv1a=[0-9a-f]*' "$log" | head -1)" \
        || say_fail "$label guest token line missing"
    if grep -q "Kernel panic" "$log"; then
        say_fail "$label guest kernel panicked:"
        grep -A2 "Kernel panic" "$log" | sed 's/^/    /'
    fi
}

run_leg() {  # $1 = payload bin, $2 = serial log, $3 = tag
    make -C "$TFA_DIR" PLAT=qemu ENABLE_RME=1 \
        BUILD_BASE="$TFA_BUILD" \
        QEMU_USE_GIC_DRIVER=QEMU_GICV3 \
        RMM="$RMM_IMG" BL33="$1" \
        CROSS_COMPILE=aarch64-none-elf- all fip \
        >"$WORK/tfa-build-$3.log" 2>&1 \
        || { say_fail "$3: TF-A build (see $WORK/tfa-build-$3.log)";
             return 1; }
    say_ok "$3: TF-A built with the leg's payload as BL33"
    local out=$TFA_BUILD/qemu/release
    rm -f "$WORK/flash-$3.bin"
    dd if="$out/bl1.bin" of="$WORK/flash-$3.bin" bs=4096 \
        conv=notrunc 2>/dev/null
    dd if="$out/fip.bin" of="$WORK/flash-$3.bin" bs=4096 \
        seek=64 conv=notrunc 2>/dev/null
    timeout 2400 "$QEMU_RME" \
        -machine virt,secure=on,gic-version=3,virtualization=on \
        -cpu max,x-rme=on -m 2048 -smp 1 \
        -bios "$WORK/flash-$3.bin" \
        -device loader,file="$KERNEL_IMG",addr=0x90000000 \
        -device loader,file="$WORK/realm.dtb",addr=0x91000000 \
        -serial file:"$2" -display none -semihosting \
        -no-reboot >/dev/null 2>&1
    say_ok "$3: qemu exited rc=$? (log: $2)"
}

# ----------------------------------------------------------------
# Leg B: the assistant face (ccalinuxsvc.c + the ccasvc
# rig and the shipped custody core).
# ----------------------------------------------------------------

"$CC" -c "$ROOT/tests/ccasvc/rig.c" -o "$WORK/rig.o" \
    -I"$ROOT/tests/ccasvc" -I"$ROOT/service-image/src" \
    -Ivendor-tinycc/lib \
    || { say_fail "leg B rig compile"; exit 1; }
"$CC" -c "$ROOT/service-image/src/ccacd-core.c" \
    -o "$WORK/ccacd-core.o" \
    -I"$ROOT/tests/ccasvc" -I"$ROOT/service-image/src" \
    || { say_fail "leg B custody core compile"; exit 1; }
"$CC" -nostdlib "$WORK/ccalinux-entry.o" "$TD/ccalinuxsvc.c" \
    "$WORK/rig.o" "$WORK/ccacd-core.o" \
    -I"$WORK" -I"$ROOT/tests/ccasvc" \
    -I"$ROOT/service-image/src" -Ivendor-tinycc/lib \
    -ltinycplat -ltcc1 -Wl,-Ttext=0x60000000 \
    -o "$WORK/ccalinuxsvc.bin" 2>"$WORK/ccalinuxsvc.linklog" \
    || { say_fail "leg B link: $(cat "$WORK/ccalinuxsvc.linklog")";
         exit 1; }
say_ok "leg B: BL33 payload linked"

LOG=$WORK/ccalinuxsvc.serial
run_leg "$WORK/ccalinuxsvc.bin" "$LOG" legB
for m in "CCALINUXSVC-BOOT" "CCALINUXSVC-CREATE-OK" \
         "CCALINUXSVC-LOAD-OK" "CCALINUXSVC-INIT-OK" \
         "CCALINUXSVC-RUN-OK" "CCALINUXSVC-DESTROY-OK" \
         "CCALINUXSVC-RECLAIM-OK" "CCALINUXSVC-OK"; do
    if grep -q "$m" "$LOG"; then
        say_ok "leg B marker: $m"
    else
        say_fail "leg B marker missing: $m"
    fi
done
grep -q "CCALINUXSVC-S2-AUDIT anomalies=0x0" "$LOG" \
    && say_ok "leg B stage-2 audit: no anomalies" \
    || say_fail "leg B stage-2 audit line missing or nonzero"
if grep -q "CCALINUXSVC-FAIL" "$LOG"; then
    say_fail "leg B payload reported failures:"
    grep "CCALINUXSVC-FAIL" "$LOG" | sed 's/^/    /'
fi
check_guest "$LOG" "leg B"
python3 "$TD/rim_model_svc.py" "$LOG" "$KERNEL_IMG" \
    "$WORK/realm.dtb" \
    && say_ok "leg B rim model: token measurement matches the loaded image" \
    || say_fail "leg B rim model check"

# ----------------------------------------------------------------
# Leg C: the convenience layer (ccalinuxcc.c).
# ----------------------------------------------------------------

"$CC" -nostdlib "$WORK/ccalinux-entry.o" "$TD/ccalinuxcc.c" \
    -I"$WORK" \
    -ltinycplat -ltcc1 -Wl,-Ttext=0x60000000 \
    -o "$WORK/ccalinuxcc.bin" 2>"$WORK/ccalinuxcc.linklog" \
    || { say_fail "leg C link: $(cat "$WORK/ccalinuxcc.linklog")";
         exit 1; }
say_ok "leg C: BL33 payload linked"

LOG=$WORK/ccalinuxcc.serial
run_leg "$WORK/ccalinuxcc.bin" "$LOG" legC
for m in "CCALINUXCC-BOOT" "CCALINUXCC-DETECT-OK" \
         "CCALINUXCC-LOAD-OK" "CCALINUXCC-RUN-OK" \
         "CCALINUXCC-DESTROY-OK" "CCALINUXCC-RECLAIM-OK" \
         "CCALINUXCC-OK"; do
    if grep -q "$m" "$LOG"; then
        say_ok "leg C marker: $m"
    else
        say_fail "leg C marker missing: $m"
    fi
done
grep -q "CCALINUXCC-S2-AUDIT anomalies=0x0" "$LOG" \
    && say_ok "leg C stage-2 audit: no anomalies" \
    || say_fail "leg C stage-2 audit line missing or nonzero"
if grep -q "CCALINUXCC-FAIL" "$LOG"; then
    say_fail "leg C payload reported failures:"
    grep "CCALINUXCC-FAIL" "$LOG" | sed 's/^/    /'
fi
check_guest "$LOG" "leg C"
python3 "$TD/rim_model_svc.py" "$LOG" "$KERNEL_IMG" \
    "$WORK/realm.dtb" \
    && say_ok "leg C rim model: token measurement matches the loaded image" \
    || say_fail "leg C rim model check"

[ $FAIL -eq 0 ] && echo "ccalinux: ALL PASS (legs A+B+C)" || echo "ccalinux: FAILURES"

exit $FAIL
