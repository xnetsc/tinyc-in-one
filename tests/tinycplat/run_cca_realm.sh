#!/bin/bash
# Round 165: the CCA leg with a real RMM resident.
#
# Boots the full CCA firmware chain on an RME-capable QEMU:
# TF-A (ENABLE_RME=1) as EL3 firmware, TF-RMM as the RMM,
# and this tree's host payload (ccarealm.c) as BL33 - the
# non-secure hypervisor-side client of the RMI, per the
# round-142 CHECK's CI design.  The payload runs the RMI
# client face and the callback framework against the
# resident RMM and prints its evidence to the serial log;
# this script asserts on the markers.
#
# Assets (all under ~/workspace/envs, overridable):
#   QEMU_RME   qemu-system-aarch64 with the x-rme CPU
#              property (QEMU >= 9.1; the system 8.2.2 has
#              no RME at all)
#   TFA_DIR    TF-A source tree (v2.16.0)
#   RMM_DIR    TF-RMM source tree; RMM_IMG its qemu_virt
#              build product
#   ARM_GNU    aarch64-none-elf toolchain bin directory
# A missing asset is a named UNVERIFIED, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/ccarealm-tests
STAGE=$WORK/stage
FAIL=0

ENVS=${TINYC_ENVS:-$HOME/workspace/envs}
QEMU_RME=${QEMU_RME:-$ENVS/qemu-src-11.1.4/build-rme/qemu-system-aarch64}
TFA_DIR=${TFA_DIR:-$ENVS/trusted-firmware-a}
RMM_DIR=${RMM_DIR:-$ENVS/tf-rmm}
RMM_IMG=${RMM_IMG:-$RMM_DIR/build-qemu/Release/rmm.img}
ARM_GNU=${ARM_GNU:-$ENVS/arm-gnu-toolchain/bin}

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

for a in "$QEMU_RME" "$RMM_IMG" "$TFA_DIR/Makefile" \
         "$ARM_GNU/aarch64-none-elf-gcc"; do
    [ -e "$a" ] || say_named "missing asset: $a"
done
[ $FAIL -eq 0 ] || exit 1

mkdir -p "$WORK" "$STAGE"

# ----------------------------------------------------------------
# Stage the aarch64 test compiler and the platform archive,
# the same staging run_tests.sh performs (build_stage).
# ----------------------------------------------------------------

build_stage_aarch64() {
    local sroot=$STAGE/aarch64
    local cc=$STAGE/tcc-aarch64-none
    mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
             "$WORK/obj-aarch64"
    # config.h and tccdefs_.h are generated files (not in
    # git); a fresh tree needs them generated once before
    # tcc.c compiles.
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
    (cd vendor-tinycc && make cross-arm64-none >/dev/null 2>&1) \
        || return 1
    cp vendor-tinycc/arm64-none-libtcc1.a "$sroot/lib/libtcc1.a" \
        || return 1
    local objs="" f
    for f in tinycplat tinycplat-aarch64 tinycvirt tinycvirt-aarch64; do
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
    return 0
}

build_stage_aarch64 \
    && say_ok "aarch64: stage built" \
    || { say_fail "aarch64: stage build"; exit 1; }

CC=$STAGE/tcc-aarch64-none

# ----------------------------------------------------------------
# The realm guest image: four granules, linked at IPA 0.
# ----------------------------------------------------------------

"$CC" -c "$TD/realmpay-entry.s" -o "$WORK/realmpay-entry.o" \
    || { say_fail "realmpay entry assemble"; exit 1; }
"$CC" -nostdlib "$WORK/realmpay-entry.o" "$TD/realmpay.c" \
    -ltcc1 -Wl,-Ttext=0 -o "$WORK/realmpay.bin" \
    2>"$WORK/realmpay.linklog" \
    || { say_fail "realmpay link: $(cat "$WORK/realmpay.linklog")"; exit 1; }
SZ=$(stat -c %s "$WORK/realmpay.bin")
[ "$SZ" -le 16384 ] \
    || { say_fail "realmpay image $SZ bytes exceeds four granules"; exit 1; }
truncate -s 16384 "$WORK/realmpay.bin"
say_ok "realmpay: image built ($SZ bytes, padded to 16384)"

python3 - "$WORK/realmpay.bin" "$WORK/ccarealm-image.h" <<'EOF'
import sys
data = open(sys.argv[1], 'rb').read()
with open(sys.argv[2], 'w') as f:
    f.write("/* generated by run_cca_realm.sh from realmpay.bin */\n")
    f.write("static const unsigned char realm_image[] = {\n")
    for i in range(0, len(data), 12):
        f.write("    " + ",".join(str(b) for b in data[i:i+12]) + ",\n")
    f.write("};\n")
    f.write("static const unsigned long realm_image_size = %d;\n" % len(data))
EOF

# ----------------------------------------------------------------
# The host payload (BL33), linked at the TF-A qemu NS image
# base 0x60000000.
# ----------------------------------------------------------------

"$CC" -c "$TD/ccarealm-entry.s" -o "$WORK/ccarealm-entry.o" \
    || { say_fail "ccarealm entry assemble"; exit 1; }
"$CC" -nostdlib "$WORK/ccarealm-entry.o" "$TD/ccarealm.c" \
    -I"$WORK" -ltinycplat -ltcc1 -Wl,-Ttext=0x60000000 \
    -o "$WORK/ccarealm.bin" 2>"$WORK/ccarealm.linklog" \
    || { say_fail "ccarealm link: $(cat "$WORK/ccarealm.linklog")"; exit 1; }
say_ok "ccarealm: BL33 payload linked"

# ----------------------------------------------------------------
# TF-A with RME, TF-RMM in the FIP, our payload as BL33.
# ----------------------------------------------------------------

export PATH=$ARM_GNU:$PATH
# The firmware build wants scratch space; keep it in the
# persistent envs tree, not the small shared /tmp.
export TMPDIR=${TMPDIR:-$ENVS/qemu-tmp}
mkdir -p "$TMPDIR"
TFA_OUT=$TFA_DIR/build/qemu/release
# TF-A's qemu platform defaults to its GICv2 driver; the RMM
# and this script's QEMU invocation both use GICv3, so the
# firmware must be built for it explicitly.
make -C "$TFA_DIR" PLAT=qemu ENABLE_RME=1 \
    QEMU_USE_GIC_DRIVER=QEMU_GICV3 \
    RMM="$RMM_IMG" BL33="$WORK/ccarealm.bin" \
    CROSS_COMPILE=aarch64-none-elf- all fip \
    >"$WORK/tfa-build.log" 2>&1 \
    || { say_fail "TF-A build (see $WORK/tfa-build.log)"; exit 1; }
say_ok "TF-A: built with RME, RMM and BL33 in the FIP"

FLASH=$WORK/flash.bin
dd if="$TFA_OUT/bl1.bin" of="$FLASH" bs=4096 conv=notrunc \
    2>/dev/null
dd if="$TFA_OUT/fip.bin" of="$FLASH" bs=4096 seek=64 \
    conv=notrunc 2>/dev/null

# ----------------------------------------------------------------
# Boot the chain and assert on the evidence.
# ----------------------------------------------------------------

LOG=$WORK/ccarealm.serial
# virtualization=on: QEMU's vGIC only implements the ICH_*
# system registers (TF-A's EL2 context restore writes them)
# when the machine exposes virtualization.
timeout 240 "$QEMU_RME" -machine virt,secure=on,gic-version=3,virtualization=on \
    -cpu max,x-rme=on -m 2048 -smp 1 \
    -bios "$FLASH" \
    -serial file:"$LOG" -display none -semihosting -no-reboot \
    >/dev/null 2>&1
QRC=$?
say_ok "qemu exited rc=$QRC (log: $LOG)"

for m in "CCAREALM-BOOT" "RMM-ACTIVE" "RMI-VERSION-OK" "RMI-FEATURES-OK" \
         "REALM1-SETUP-OK" "REALM1-RUN-OK" "FW-VERSION-FWD" \
         "FW-DELEGATE-FIXED" "REALM2-SETUP-OK" "REALM2-RUN-OK" \
         "FW-REC-EXITS-OK" "FW-VERSION-LOCAL" "FW-LEDGER-OK" \
         "TEARDOWN-OK" "CCAREALM-OK"; do
    if grep -q "$m" "$LOG"; then
        say_ok "marker: $m"
    else
        say_fail "marker missing: $m"
    fi
done
if grep -q "CCAREALM-FAIL" "$LOG"; then
    say_fail "payload reported failures:"
    grep "CCAREALM-FAIL" "$LOG" | sed 's/^/    /'
fi

[ $FAIL -eq 0 ] && echo "ccarealm: ALL PASS" || echo "ccarealm: FAILURES"
exit $FAIL
