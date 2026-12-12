#!/usr/bin/env bash
# run_ccflow_cca.sh - the CCA leg of the unified
# confidential-computing flow's acceptance run (round 192).
#
# The whole 165/174 chain (QEMU 11.1.4 + TF-A with RME +
# TF-RMM) hosts this tree's CCA host driver
# (tests/ccflow/ccflowcca.c) as BL33.  The driver builds
# one realm whose initial image is the flow's fixed boot
# item - the guest kernel, the ramfs carrying the unified
# checker, the manifest and the seam module, and the
# device tree - and measures it page by page into the RIM.
# The root filesystem rides outside the realm's RAM: the
# driver maps it into the realm's IPA space as unprotected
# shared memory, and the checker's manifest verification
# is what makes it trustworthy.
#
# Two cases, judged on the realm's serial log:
#
#   happy:    the checker verifies the manifest end to end,
#             loads the modules in order, hands over to the
#             agent; the agent reads its measurement
#             context through the seam (/dev/ccflow, behind
#             it the RSI measurement read) and prints it.
#   tampered: one byte of the rootfs image is flipped after
#             the manifest was generated; the checker must
#             fail-stop (CCCHK: FAIL hash-mismatch) and the
#             agent must never start.
#
# The guest kernel is the 6.14 CCA-aware build (see
# cc-boot/kernel-cca614.fragment for why): the realm's
# protected IPA space refuses device access until the
# guest itself asks for shared mappings, which only a
# CCA-aware guest does.  Kernel trees and toolchain come
# from the environment (defaults under ~/workspace/envs).
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/ccflow
ENVS=${ENVS:-$HOME/workspace/envs}
WORK=${WORK:-$ROOT/build/ccflow-cca}
STAGE=$WORK/stage
FAIL=0

QEMU_RME=${QEMU_RME:-$ENVS/qemu-src-11.1.4/build-rme/qemu-system-aarch64}
TFA_DIR=${TFA_DIR:-$ENVS/trusted-firmware-a}
RMM_IMG=${RMM_IMG:-$ENVS/tf-rmm/build-qemu/Release/rmm.img}
ARM_GNU=${ARM_GNU:-$ENVS/arm-gnu-toolchain/bin}
CCA_KBUILD=${CCA_KBUILD:-$ENVS/linux-ccflow/linux-6.14}
CROSSBIN=${CROSSBIN:-$ENVS/cross-shim-bin}
HOSTTOOLS=${HOSTTOOLS:-$ENVS/host-tools/usr/bin}

say_ok()   { echo "ok - $1"; }
say_fail() { echo "FAIL - $1"; FAIL=1; }

for f in "$QEMU_RME" "$RMM_IMG" "$CCA_KBUILD/arch/arm64/boot/Image"; do
    [ -f "$f" ] || { echo "FAIL: missing $f"; exit 1; }
done
mkdir -p "$WORK" "$STAGE" "$WORK/obj-aarch64"
export PATH=$CROSSBIN:$HOSTTOOLS:$PATH
export BISON_PKGDATADIR=${BISON_PKGDATADIR:-$ENVS/host-tools/usr/share/bison}

# ----------------------------------------------------------------
# stage build (the aarch64 leg of run_cca_realm.sh's, verbatim
# in shape): the package compiler for aarch64-none plus the
# library archive the host driver links.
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
    # The deployment-unit gate: the driver references the
    # service surface, so its link requires the target's
    # service pair in a library path.  Build the tree's real
    # peer pair from source and stage it with the archive.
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
# the fixed boot item (cc-boot), CCA flavour: the seam is
# the RSI measurement module, the agent reads /dev/ccflow.
# ----------------------------------------------------------------
BOOTW=$WORK/boot
mkdir -p "$BOOTW"
ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- \
KERNEL_BUILD=$CCA_KBUILD \
KERNEL_IMAGE=$CCA_KBUILD/arch/arm64/boot/Image \
GUEST_CC="/usr/bin/aarch64-linux-gnu-gcc -static" \
AGENT_CLIENT=$ROOT/cc-boot/ccflow-client-dev.c \
SEAM_SRC=$ROOT/cc-boot/ccflow-rsi.c SEAM_NAME=ccflow-rsi.ko \
ROOTFS_SIZE=8192 WORK=$BOOTW \
    sh $ROOT/cc-boot/build-boot.sh >"$WORK/build-boot.log" 2>&1 \
    || { say_fail "build-boot (see $WORK/build-boot.log)"; exit 1; }
say_ok "boot item assembled (kernel + checker ramfs + rootfs)"
echo "sizes: kernel=$(stat -c %s "$BOOTW/kernel")" \
     "rootfs=$(stat -c %s "$BOOTW/root.img")" \
     "checker=$(stat -c %s "$BOOTW/checker")" \
     "ccrun=$(stat -c %s "$BOOTW/ccrun")" \
     "bizimg=$(stat -c %s "$BOOTW/rootfs/biz.ccimg")"

# the manifest tool, run by the tree's own compiler (the
# 159 acceptance's way)
TCC_DIR=$ROOT/vendor-tinycc
if [ ! -x "$TCC_DIR/tcc" ]; then
    (cd "$TCC_DIR" && ./configure >/dev/null 2>&1 \
        && make -j3 >/dev/null 2>&1) \
        || { say_fail "tree compiler build"; exit 1; }
fi
"$TCC_DIR/tcc" -B"$TCC_DIR" -I"$ROOT/freestanding-include" \
    -c "$TCC_DIR/lib/tinycsha384.c" -o "$WORK/tinycsha384.o" \
    || { say_fail "support object build (sha384)"; exit 1; }
"$TCC_DIR/tcc" -B"$TCC_DIR" -I"$ROOT/freestanding-include" \
    -c "$TCC_DIR/lib/tinycsnp-ld.c" -o "$WORK/tinycsnp-ld.o" \
    || { say_fail "support object build (ld)"; exit 1; }
# the tool's -I carries only the two headers it includes by
# quote: the whole freestanding-include directory would shadow
# the hosted <stdint.h>/<stdio.h> for the tree compiler too,
# which glibc >= 2.36 headers no longer tolerate
mkdir -p "$WORK/toolinc"
cp "$ROOT/freestanding-include/tinycsha384.h" \
   "$ROOT/freestanding-include/tinycsnp-ld.h" "$WORK/toolinc/"
TCC_RUN() {
    "$TCC_DIR/tcc" -B"$TCC_DIR" -I"$WORK/toolinc" \
        "$WORK/tinycsha384.o" "$WORK/tinycsnp-ld.o" \
        -run "$ROOT/tools/sevramfs.c" "$@"
}

KSIZE=$(stat -c %s "$BOOTW/kernel")
RAMFS_IPA=$(python3 -c "print((($KSIZE + 0x1FFFFF) // 0x200000) * 0x200000)")
DTB_IPA=0x1800000

run_case() {
    # $1 = case name, $2 = rootfs image to hand the realm
    local name=$1 rootfs=$2
    local casew=$WORK/$name
    mkdir -p "$casew"

    TCC_RUN gen --root "$BOOTW/rootfs" --out "$casew/manifest" \
        --agent /agent --root-dev /dev/mtdblock0 \
        --data-dev /dev/mtdblock1 \
        --module /modules/ccflow-rsi.ko \
        --module root:/modules/hello.ko \
        --container /biz.ccimg >/dev/null \
        || { say_fail "$name: manifest gen"; return; }
    TCC_RUN inject --ramfs "$BOOTW/ramfs-base.cpio" \
        --manifest "$casew/manifest" --out "$casew/ramfs.cpio" \
        >/dev/null \
        || { say_fail "$name: manifest inject"; return; }

    # the realm device tree, with this case's initrd span
    local ramfs_size initrd_end
    ramfs_size=$(stat -c %s "$casew/ramfs.cpio")
    initrd_end=$(python3 -c "print(hex($RAMFS_IPA + $ramfs_size))")
    sed -e "s|RAMFS_START|$RAMFS_IPA|" \
        -e "s|RAMFS_END|$initrd_end|" \
        "$TD/realm.dts" > "$casew/realm.dts"
    dtc -I dts -O dtb -o "$casew/realm.dtb" "$casew/realm.dts" \
        2>"$casew/dtc.log" \
        || { say_fail "$name: dtc (see $casew/dtc.log)"; return; }

    python3 - "$BOOTW/kernel" "$casew/ramfs.cpio" \
        "$casew/realm.dtb" "$rootfs" "$casew/ccflowcca-image.h" \
        "$RAMFS_IPA" <<'EOF'
import sys
def emit(f, name, path):
    data = open(path, 'rb').read()
    f.write("static const unsigned char %s[] = {\n" % name)
    for i in range(0, len(data), 12):
        f.write("    " + ",".join(str(b) for b in data[i:i+12]) + ",\n")
    f.write("};\n")
    f.write("static const unsigned long %s_size = %d;\n"
            % (name, len(data)))
    return len(data)
with open(sys.argv[5], 'w') as f:
    f.write("/* generated by run_ccflow_cca.sh */\n")
    f.write("#define CCFLOW_RAMFS_IPA %s\n" % sys.argv[6])
    f.write("#define CCFLOW_ROOTFS_MAX 8388608\n")
    emit(f, "ccflow_kernel", sys.argv[1])
    emit(f, "ccflow_ramfs", sys.argv[2])
    emit(f, "ccflow_dtb", sys.argv[3])
    emit(f, "ccflow_rootfs", sys.argv[4])
EOF

    "$CC" -c "$TD/ccflowcca-entry.s" -o "$casew/ccflowcca-entry.o" \
        || { say_fail "$name: entry assemble"; return; }
    "$CC" -nostdlib "$casew/ccflowcca-entry.o" "$TD/ccflowcca.c" \
        -I"$casew" -ltinycplat -ltcc1 -Wl,-Ttext=0x60000000 \
        -o "$casew/ccflowcca.bin" 2>"$casew/link.log" \
        || { say_fail "$name: driver link (see $casew/link.log)"; return; }

    make -C "$TFA_DIR" PLAT=qemu ENABLE_RME=1 \
        QEMU_USE_GIC_DRIVER=QEMU_GICV3 \
        RMM="$RMM_IMG" BL33="$casew/ccflowcca.bin" \
        CROSS_COMPILE=aarch64-none-elf- all fip \
        >"$casew/tfa.log" 2>&1 \
        || { say_fail "$name: TF-A build (see $casew/tfa.log)"; return; }
    TFA_OUT=$TFA_DIR/build/qemu/release
    dd if="$TFA_OUT/bl1.bin" of="$casew/flash.bin" bs=4096 \
        conv=notrunc status=none \
        && dd if="$TFA_OUT/fip.bin" of="$casew/flash.bin" bs=4096 \
        seek=64 conv=notrunc status=none \
        || { say_fail "$name: flash assembly"; return; }

    local t0 qpid
    t0=$(date +%s%3N)
    timeout 900 "$QEMU_RME" \
        -machine virt,secure=on,gic-version=3,virtualization=on \
        -cpu max,x-rme=on -m 2048 -smp 1 \
        -bios "$casew/flash.bin" \
        -serial file:"$casew/serial.log" \
        -display none -semihosting -no-reboot \
        >"$casew/qemu.log" 2>&1 &
    qpid=$!
    : > "$casew/timing.txt"
    while kill -0 $qpid 2>/dev/null; do
        if ! grep -q verify_ok_ms "$casew/timing.txt" \
            && grep -qs "CCCHK: verify ok" "$casew/serial.log"; then
            echo "verify_ok_ms=$(( $(date +%s%3N) - t0 ))" \
                >> "$casew/timing.txt"
        fi
        if ! grep -q business_ms "$casew/timing.txt" \
            && grep -qs "CCBIZ: hello" "$casew/serial.log"; then
            echo "business_ms=$(( $(date +%s%3N) - t0 ))" \
                >> "$casew/timing.txt"
        fi
        sleep 0.2
    done
    wait $qpid 2>/dev/null
    echo "--- $name timing (host wall clock from qemu launch," \
         "marker first seen): $(tr '\n' ' ' < "$casew/timing.txt")"
    echo "--- $name: realm serial (tail) ---"
    tail -25 "$casew/serial.log" 2>/dev/null
}

export PATH=$ARM_GNU:$PATH
export TMPDIR=${TMPDIR:-$ENVS/qemu-tmp}
mkdir -p "$TMPDIR"

# ---- happy path ----
run_case happy "$BOOTW/root.img"
LOG=$WORK/happy/serial.log
if [ -f "$LOG" ] \
    && grep -q "CCFLOWCCA-BOOT" "$LOG" \
    && grep -q "CCFLOWCCA-SETUP-OK" "$LOG" \
    && grep -q "CCCHK: verify ok" "$LOG" \
    && grep -q "CCFLOWHELLO" "$LOG" \
    && grep -q "CCAGT: started" "$LOG" \
    && grep -q "CCAGT: measurement len=64" "$LOG" \
    && grep -q "CCBIZ: hello from container pid=1 host=ccbiz" "$LOG" \
    && grep -q "CCAGT: container /biz.ccimg exit=0" "$LOG" \
    && grep -q "CCFLOWCCA-RUN-OK" "$LOG" \
    && grep -q "CCFLOWCCA-OK" "$LOG"; then
    say_ok "happy: measured boot, checker ok, agent got the RIM, verified container started by the runtime"
else
    say_fail "happy: sequence incomplete (see $LOG)"
fi

# ---- tampered rootfs: flip one byte of /agent inside the
# image, after the manifest was generated over the clean one
cp "$BOOTW/root.img" "$WORK/root-tampered.img"
python3 - "$WORK/root-tampered.img" <<'EOF'
import sys
p = sys.argv[1]
data = bytearray(open(p, 'rb').read())
i = data.find(b"CCAGT: started")
assert i > 0, "agent marker not found in rootfs image"
data[i] ^= 0x01
open(p, 'wb').write(bytes(data))
print("tampered at offset", i)
EOF
run_case tampered "$WORK/root-tampered.img"
LOG=$WORK/tampered/serial.log
if [ -f "$LOG" ] \
    && grep -q "CCCHK: FAIL hash-mismatch /agent" "$LOG" \
    && ! grep -q "CCAGT: started" "$LOG"; then
    say_ok "tampered: checker fail-stops, agent never starts"
else
    say_fail "tampered: expected fail-stop not observed (see $LOG)"
fi

[ $FAIL -eq 0 ] && echo "ccflow-cca: PASS" || echo "ccflow-cca: FAIL"
exit $FAIL
