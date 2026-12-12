#!/usr/bin/env bash
# run_ccflow_cove.sh - the CoVE leg of the unified
# confidential-computing flow's acceptance run (round 192).
#
# Salus (the RISC-V CoVE TSM) hosts this tree's CoVE host
# driver (tests/ccflow/ccflowcove.c), which builds one TVM
# whose initial image is the flow's fixed boot item - the
# guest kernel, the ramfs carrying the unified checker, the
# manifest and the seam module, and the device tree,
# composed into one flat image and measured page by page
# into the TVM.  The root filesystem sits in a guest
# physical range outside the declared region; when the
# guest first touches one of its pages the page fault lands
# in the host driver, which backs it with a host page
# prefilled from the image and shares it in - the checker's
# manifest verification is what makes the unmeasured disk
# trustworthy, exactly as on the other technologies.
#
# Two cases, judged on the serial log:
#
#   happy:    the checker verifies the manifest end to end,
#             loads the modules in order, hands over to the
#             agent; the agent reads its measurement
#             context through the seam (/dev/ccflow, behind
#             it the TSM's measurement read) and prints it.
#   tampered: one byte of the rootfs image is flipped after
#             the manifest was generated; the checker must
#             fail-stop (CCCHK: FAIL hash-mismatch) and the
#             agent must never start.
#
# The guest kernel is the pinned 6.6.58 riscv build; its
# console is the legacy SBI console, whose putchars Salus
# forwards to the host driver, which prints them on the
# host's debug console.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/ccflow
PLATD=$ROOT/tests/tinycplat
ENVS=${ENVS:-$HOME/workspace/envs}
WORK=${WORK:-$ROOT/build/ccflow-cove}
STAGE=$WORK/stage
SOCK=$WORK/ser.sock
FAIL=0

SALUS_BIN=${SALUS_BIN:-$ENVS/cove/salus/bazel-bin/salus}
QEMU10=${QEMU10:-$ENVS/qemu-src-10.0.0/build/qemu-system-riscv64}
RISCV_KBUILD=${RISCV_KBUILD:-$ENVS/linux-ccflow/linux-riscv}
CROSSBIN=${CROSSBIN:-$ENVS/cross-shim-bin}
HOSTTOOLS=${HOSTTOOLS:-$ENVS/host-tools/usr/bin}

say_ok()   { echo "ok - $1"; }
say_fail() { echo "FAIL - $1"; FAIL=1; }

for f in "$SALUS_BIN" "$QEMU10" "$RISCV_KBUILD/arch/riscv/boot/Image"; do
    [ -f "$f" ] || { echo "FAIL: missing $f"; exit 1; }
done
mkdir -p "$WORK" "$STAGE" "$WORK/obj"
export PATH=$CROSSBIN:$HOSTTOOLS:$PATH
export BISON_PKGDATADIR=${BISON_PKGDATADIR:-$ENVS/host-tools/usr/share/bison}

# ----------------------------------------------------------------
# stage build (run_cove_salus.sh's, verbatim in shape)
# ----------------------------------------------------------------
CC=$STAGE/tcc-riscv64-none
SROOT=$STAGE/riscv64
mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc"
if [ ! -f vendor-tinycc/tccdefs_.h ]; then
    make -C vendor-tinycc tccdefs_.h >/dev/null \
        || { say_fail "vendor-tinycc tccdefs_.h"; exit 1; }
fi
if [ ! -x "$CC" ]; then
    gcc -O2 -w -o "$CC" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_RISCV64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || { say_fail "test compiler build"; exit 1; }
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
(cd vendor-tinycc && make cross-riscv64-none >/dev/null 2>&1) \
    || { say_fail "libtcc1 build"; exit 1; }
cp vendor-tinycc/riscv64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || { say_fail "libtcc1 stage"; exit 1; }
"$CC" -c "vendor-tinycc/lib/tinycvirt-cove-entry.s" \
    -o "$SROOT/lib/flatstart.o" \
    || { say_fail "entry shim build"; exit 1; }
OBJS=""
for f in tinycplat tinycplat-riscv64 tinycvirt tinycvirt-riscv64 \
         tinycvirt-cove; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib || { say_fail "$f.c build"; exit 1; }
    OBJS="$OBJS $WORK/obj/$f.o"
done
for f in tinycvirt-riscv64-ops tinycvirt-riscv64-trap \
         tinycvirt-cove-ops \
         tinycplat-riscv64-ops tinycplat-riscv64-trap; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || { say_fail "$f.s build"; exit 1; }
    OBJS="$OBJS $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $OBJS \
    || { say_fail "libtinycplat archive"; exit 1; }

# The deployment-unit gate: the host references the service
# surface, so its link requires the target's service pair in
# a library path.  Build the tree's real peer pair from
# source and stage it with the archive.
SVC_OUT="$WORK/svcimg" \
    bash service-image/build-peer-image-riscv64.sh >/dev/null 2>&1 \
    || { say_fail "riscv64 peer pair build"; exit 1; }
cp "$WORK/svcimg/service-riscv64-peer-none.img" "$SROOT/lib/" \
    || { say_fail "riscv64 peer image stage"; exit 1; }
cp "$WORK/svcimg/peerplan-riscv64.bin" "$SROOT/lib/" \
    || { say_fail "riscv64 peerplan stage"; exit 1; }
say_ok "riscv64: stage built"

# ----------------------------------------------------------------
# the fixed boot item (cc-boot), CoVE flavour
# ----------------------------------------------------------------
BOOTW=$WORK/boot
mkdir -p "$BOOTW"
ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- \
KERNEL_BUILD=$RISCV_KBUILD \
KERNEL_IMAGE=$RISCV_KBUILD/arch/riscv/boot/Image \
GUEST_CC="riscv64-linux-gnu-gcc -static" \
AGENT_CLIENT=$ROOT/cc-boot/ccflow-client-dev.c \
SEAM_SRC=$ROOT/cc-boot/ccflow-cove.c SEAM_NAME=ccflow-cove.ko \
ROOTFS_SIZE=8192 WORK=$BOOTW \
    sh $ROOT/cc-boot/build-boot.sh >"$WORK/build-boot.log" 2>&1 \
    || { say_fail "build-boot (see $WORK/build-boot.log)"; exit 1; }
say_ok "boot item assembled (kernel + checker ramfs + rootfs)"
echo "sizes: kernel=$(stat -c %s "$BOOTW/kernel")" \
     "rootfs=$(stat -c %s "$BOOTW/root.img")" \
     "checker=$(stat -c %s "$BOOTW/checker")" \
     "ccrun=$(stat -c %s "$BOOTW/ccrun")" \
     "bizimg=$(stat -c %s "$BOOTW/rootfs/biz.ccimg")"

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

TVM_BASE=0x80200000
DTB_OFF=0x1800000

run_case() {
    # $1 = case name, $2 = rootfs image to hand the TVM
    local name=$1 rootfs=$2
    local casew=$WORK/$name
    mkdir -p "$casew"

    TCC_RUN gen --root "$BOOTW/rootfs" --out "$casew/manifest" \
        --agent /agent --root-dev /dev/mtdblock0 \
        --data-dev /dev/mtdblock1 \
        --module /modules/ccflow-cove.ko \
        --module root:/modules/hello.ko \
        --container /biz.ccimg >/dev/null \
        || { say_fail "$name: manifest gen"; return; }
    TCC_RUN inject --ramfs "$BOOTW/ramfs-base.cpio" \
        --manifest "$casew/manifest" --out "$casew/ramfs.cpio" \
        >/dev/null \
        || { say_fail "$name: manifest inject"; return; }

    # compose the flat TVM image: kernel at the base, ramfs
    # 2 MiB-aligned after it, DTB at the fixed offset; the
    # DTB's initrd span is filled with the composed addresses.
    # The header is removed first and the composition's exit
    # status is checked: a failed composition must never
    # leave a stale header from an earlier run in place for
    # the link to silently pick up (measured failure mode:
    # a composition that died on a missing dtc left a
    # previous run's image in place and the run tested that
    # old image instead of the current sources).
    rm -f "$casew/ccflowcove-image.h"
    local ksize ramfs_off
    ksize=$(stat -c %s "$BOOTW/kernel")
    ramfs_off=$(python3 -c "print((($ksize + 0x1FFFFF) // 0x200000) * 0x200000)")
    python3 - "$BOOTW/kernel" "$casew/ramfs.cpio" "$TD/tvm.dts" \
        "$rootfs" "$casew/ccflowcove-image.h" "$ramfs_off" \
        "$TVM_BASE" "$DTB_OFF" <<'EOF'
import struct, subprocess, sys, tempfile, os
kernel = open(sys.argv[1], 'rb').read()
ramfs = open(sys.argv[2], 'rb').read()
dts = open(sys.argv[3]).read()
rootfs = open(sys.argv[4], 'rb').read()
out_path = sys.argv[5]
ramfs_off = int(sys.argv[6])
base = int(sys.argv[7], 16)
dtb_off = int(sys.argv[8], 16)
initrd_start = base + ramfs_off
initrd_end = initrd_start + len(ramfs)
dts = dts.replace("linux,initrd-start = <0x0 0x80200000>;",
                  "linux,initrd-start = <0x0 0x%x>;" % initrd_start)
dts = dts.replace("linux,initrd-end = <0x0 0x80200000>;",
                  "linux,initrd-end = <0x0 0x%x>;" % initrd_end)
with tempfile.TemporaryDirectory() as td:
    src = os.path.join(td, "tvm.dts")
    dtb = os.path.join(td, "tvm.dtb")
    open(src, "w").write(dts)
    subprocess.run(["dtc", "-I", "dts", "-O", "dtb", "-o", dtb, src],
                   check=True)
    dtb_data = open(dtb, 'rb').read()
span = dtb_off + len(dtb_data)
total = (span + 4095) // 4096 * 4096
img = bytearray(total)
img[0:len(kernel)] = kernel
img[ramfs_off:ramfs_off + len(ramfs)] = ramfs
img[dtb_off:dtb_off + len(dtb_data)] = dtb_data
def emit(f, name, data):
    f.write("static const unsigned char %s[] = {\n" % name)
    for i in range(0, len(data), 12):
        f.write("    " + ",".join(str(b) for b in data[i:i+12]) + ",\n")
    f.write("};\n")
    f.write("static const unsigned long %s_len = %d;\n" % (name, len(data)))
with open(out_path, 'w') as f:
    f.write("/* generated by run_ccflow_cove.sh */\n")
    f.write("#define CCFLOW_DTB_GPA 0x%xul\n" % (base + dtb_off))
    emit(f, "ccflow_tvm_image", bytes(img))
    f.write("#define ccflow_tvm_image_len %d\n" % total)
    emit(f, "ccflow_rootfs", rootfs)
EOF
    [ -f "$casew/ccflowcove-image.h" ] \
        || { say_fail "$name: image composition"; return; }

    "$CC" -I"$casew" "$TD/ccflowcove.c" -Wl,-Ttext=0x80200000 \
        -o "$casew/ccflowcove.bin" 2>"$casew/host.linklog" \
        || { say_fail "$name: host link (see $casew/host.linklog)"; return; }

    rm -f "$SOCK"
    local t0
    t0=$(date +%s%3N)
    timeout 420 "$QEMU10" \
        -M virt,aia=aplic-imsic,aia-guests=5 \
        -cpu rv64,v=on,vlen=256,elen=64,smaia=true,ssaia=true,sscofpmf=true,smstateen=true \
        -smp 1 -m 2048 \
        -kernel "$SALUS_BIN" \
        -device guest-loader,kernel="$casew/ccflowcove.bin",addr=0xc0200000 \
        -device riscv-iommu-pci,vendor-id=0x1efd,device-id=0xedf1 \
        -chardev socket,id=ser0,path="$SOCK",server=on,wait=on \
        -serial chardev:ser0 \
        -display none -monitor none -no-reboot &
    QPID=$!
    if [ "$name" = happy ]; then
        python3 "$TD/cove-harness.py" "$SOCK" "$casew/serial.log" 400 \
            "+CCFLOWCOVE-BOOT" "+CCFLOWCOVE-SETUP-OK" \
            "+CCCHK: verify ok" "+CCFLOWHELLO" \
            "+CCAGT: started" "+CCAGT: measurement len=" \
            "+CCBIZ: hello from container pid=1 host=ccbiz" \
            "+CCAGT: container /biz.ccimg exit=0" \
            "+CCFLOWCOVE-RUN-OK" "+CCFLOWCOVE-OK" \
            "!Kernel panic"
    else
        python3 "$TD/cove-harness.py" "$SOCK" "$casew/serial.log" 400 \
            "+CCFLOWCOVE-BOOT" "+CCFLOWCOVE-SETUP-OK" \
            "+CCCHK: FAIL hash-mismatch /agent" \
            "!CCAGT: started"
    fi
    HRC=$?
    kill $QPID 2>/dev/null; wait $QPID 2>/dev/null
    echo "timing($name): launch_to_all_markers=$(( $(date +%s%3N) - t0 ))ms" \
         "(host wall clock; the harness returns when its last" \
         "expected marker is seen)"
    echo "--- $name: serial (tail) ---"
    tail -20 "$casew/serial.log" 2>/dev/null
    if [ $HRC -eq 0 ]; then
        say_ok "$name: sequence as expected"
    else
        say_fail "$name: harness rc=$HRC (see $casew/serial.log)"
    fi
}

# ---- happy path ----
run_case happy "$BOOTW/root.img"

# ---- tampered rootfs ----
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

[ $FAIL -eq 0 ] && echo "ccflow-cove: PASS" || echo "ccflow-cove: FAIL"
exit $FAIL
