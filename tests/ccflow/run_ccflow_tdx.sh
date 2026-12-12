#!/usr/bin/env bash
# run_ccflow_tdx.sh - the TDX wiring of the unified
# confidential-computing flow (round 192).
#
# Builds the flow's fixed boot item for x86_64 (the same
# kernel and checker ramfs the other technologies boot,
# with the TDX measurement seam in the agent), packs it
# into the TDX face's container (tinyctdx_image_hdr +
# params page), and drives it through the TDX assistant
# face (tinyctdx.h) in the tdxsvc rig: the shipped tdxcd
# core behind the rig's dispatcher, a recording mock module
# as the SEAMCALL transport.  The payload
# (tests/ccflow/ccflowtdx.c) asserts the whole flow -
# create, load in batches until the container's layout is
# fed, init and pin the returned measurement against the
# value recomputed independently from the container's own
# bytes, destroy with opens == closes.
#
# No TDX module and no service VM exist in this
# environment: what this proves is the wiring - the flow's
# steps and the real boot item's bytes through the same
# calls every other technology uses.  A real TD launch is
# named unverified in the round's CHECK, pending TDX
# hardware, with rounds 168/176's evidence wording.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/ccflow
RTD=$ROOT/tests/tdxsvc
PLATD=$ROOT/tests/tinycplat
ENVS=${ENVS:-$HOME/workspace/envs}
WORK=${WORK:-$ROOT/build/ccflow-tdx}
STAGE=$WORK/stage
FAIL=0

X86_KBUILD=${X86_KBUILD:-$ENVS/linux-ccflow/build-x86_64}
CROSSBIN=${CROSSBIN:-$ENVS/cross-shim-bin}
HOSTTOOLS=${HOSTTOOLS:-$ENVS/host-tools/usr/bin}

say_ok()   { echo "ok - $1"; }
say_fail() { echo "FAIL - $1"; FAIL=1; }

[ -f "$X86_KBUILD/arch/x86/boot/bzImage" ] \
    || { echo "FAIL: missing x86 kernel build at $X86_KBUILD"; exit 1; }
mkdir -p "$WORK" "$STAGE"
export PATH=$CROSSBIN:$HOSTTOOLS:$PATH
export BISON_PKGDATADIR=${BISON_PKGDATADIR:-$ENVS/host-tools/usr/share/bison}

# ----------------------------------------------------------------
# the fixed boot item (cc-boot), TDX flavour: the agent's
# seam is the /dev/tdx_guest report client; the manifest is
# generated and injected exactly as on the other legs.
# ----------------------------------------------------------------
BOOTW=$WORK/boot
mkdir -p "$BOOTW"
KERNEL_BUILD=$X86_KBUILD \
KERNEL_IMAGE=$X86_KBUILD/arch/x86/boot/bzImage \
GUEST_CC="gcc -static" \
AGENT_CLIENT=$ROOT/cc-boot/ccflow-client-tdx.c \
ROOTFS_SIZE=8192 WORK=$BOOTW \
    sh $ROOT/cc-boot/build-boot.sh >"$WORK/build-boot.log" 2>&1 \
    || { say_fail "build-boot (see $WORK/build-boot.log)"; exit 1; }
say_ok "boot item assembled (kernel + checker ramfs + rootfs)"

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
TCC_RUN gen --root "$BOOTW/rootfs" --out "$WORK/manifest" \
    --agent /agent --root-dev /dev/vda --data-dev /dev/vdb \
    --module root:/modules/hello.ko \
    --container /biz.ccimg >/dev/null \
    || { say_fail "manifest gen"; exit 1; }
TCC_RUN inject --ramfs "$BOOTW/ramfs-base.cpio" \
    --manifest "$WORK/manifest" --out "$WORK/ramfs.cpio" >/dev/null \
    || { say_fail "manifest inject"; exit 1; }

# ----------------------------------------------------------------
# the TTDX container: header page, params page (TD_PARAMS +
# the launch inputs the image carries), kernel, ramfs.  The
# container is written as a binary and appended to the boot
# disk at a fixed LBA (the payload reads it from there with
# ATA PIO - it is far beyond what the boot stub could carry
# embedded in the payload).
# ----------------------------------------------------------------
TTDX_LBA=1024
TTDX_ADDR=16777216
python3 - "$BOOTW/kernel" "$WORK/ramfs.cpio" \
    "$WORK/ccflow.ttdx" "$WORK/layout-pages.txt" <<'PYEOF'
import struct, sys
kernel = open(sys.argv[1], 'rb').read()
ramfs = open(sys.argv[2], 'rb').read()
PARAMS_OFF = 4096
KERNEL_OFF = 8192
RAMFS_OFF = KERNEL_OFF + ((len(kernel) + 4095) // 4096) * 4096
total = RAMFS_OFF + ((len(ramfs) + 4095) // 4096) * 4096
img = bytearray(total)
for i in range(4096):
    img[PARAMS_OFF + i] = (i * 5 + 1) & 0xff
tp = PARAMS_OFF
img[tp:tp + 1024] = b"\0" * 1024
struct.pack_into("<Q", img, tp + 0x00, 0)          # attributes
struct.pack_into("<Q", img, tp + 0x08, 0x3)        # xfam FP+SSE
struct.pack_into("<I", img, tp + 0x10, 1)          # max_vcpus
struct.pack_into("<Q", img, tp + 0x18, 0x3)        # eptp_controls
struct.pack_into("<Q", img, tp + 0x20, 0x1)        # exec_controls
struct.pack_into("<H", img, tp + 0x28, 100)        # tsc_frequency
struct.pack_into("<Q", img, PARAMS_OFF + 1024, 0)  # vp_init_rcx
struct.pack_into("<I", img, PARAMS_OFF + 1032, 0)  # vp_x2apic_id
struct.pack_into("<I", img, PARAMS_OFF + 1036, 2)  # nr_vp_pages
struct.pack_into("<Q", img, PARAMS_OFF + 1040,
                 (17 << 56) | 0x100)               # mrtd_field
img[KERNEL_OFF:KERNEL_OFF + len(kernel)] = kernel
img[RAMFS_OFF:RAMFS_OFF + len(ramfs)] = ramfs
struct.pack_into("<I", img, 0, 0x58445454)         # magic "TTDX"
struct.pack_into("<I", img, 4, 1)                  # version
struct.pack_into("<Q", img, 8, PARAMS_OFF)
struct.pack_into("<Q", img, 16, KERNEL_OFF)
struct.pack_into("<Q", img, 24, len(kernel))
struct.pack_into("<Q", img, 32, RAMFS_OFF)
struct.pack_into("<Q", img, 40, len(ramfs))
struct.pack_into("<Q", img, 48, 256 * 1024 * 1024)  # mem_size
struct.pack_into("<Q", img, 56, 0)                   # base_gpa
open(sys.argv[3], 'wb').write(bytes(img))
pages = (len(kernel) + 4095) // 4096 + (len(ramfs) + 4095) // 4096
open(sys.argv[4], 'w').write(str(pages))
print("container: %d bytes (kernel %d, ramfs %d), %d layout pages"
      % (len(img), len(kernel), len(ramfs), pages))
PYEOF
[ -f "$WORK/ccflow.ttdx" ] \
    || { say_fail "container build"; exit 1; }
say_ok "TTDX container built from the boot item"
LAYOUT_PAGES=$(cat "$WORK/layout-pages.txt")
POOL_PAGES=$((LAYOUT_PAGES + 64))
cat > "$WORK/ccflowtdx-disk.h" <<EOF
/* generated by run_ccflow_tdx.sh */
#define CCFLOW_TTDX_LBA $TTDX_LBA
#define CCFLOW_TTDX_LEN $(stat -c %s "$WORK/ccflow.ttdx")
#define CCFLOW_TTDX_ADDR ${TTDX_ADDR}ul
EOF

# ----------------------------------------------------------------
# stage build (the x86_64 leg of tests/tdxsvc/run_tests.sh,
# verbatim in shape)
# ----------------------------------------------------------------
NAME=x86_64
sroot=$STAGE/$NAME
cc=$STAGE/tcc-$NAME-none
mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
         "$WORK/obj-$NAME"
if [ ! -x "$cc" ]; then
    gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_X86_64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$sroot\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || { say_fail "$NAME: test compiler build"; exit 1; }
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$sroot/include/"
cp freestanding-include/*.h "$sroot/include-libc/"
cp -r freestanding-include/sys "$sroot/include-libc/"
(cd vendor-tinycc && make "cross-$NAME-none" >/dev/null 2>&1) \
    || { say_fail "$NAME: libtcc1 build"; exit 1; }
cp "vendor-tinycc/$NAME-none-libtcc1.a" "$sroot/lib/libtcc1.a" \
    || { say_fail "$NAME: libtcc1 stage"; exit 1; }
"$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
    || { say_fail "$NAME: flatstart build"; exit 1; }
objs=""
for f in tinycplat "tinycplat-$NAME" tinycplat-pci tinycvirt \
         "tinycvirt-$NAME" tinycplat-heap \
         tinycplat-wq tinycplat-display tinycplat-display-font \
         tinycplat-stdio tinycplat-stdio-fmt tinycvirt-svc \
         tinycvirt-plat-x86_64 tinycvirt-tdx-x86_64; do
    "$cc" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj-$NAME/$f.o" \
        -Ivendor-tinycc/lib \
        || { say_fail "$NAME: $f.c build"; exit 1; }
    objs="$objs $WORK/obj-$NAME/$f.o"
done
"$cc" -c vendor-tinycc/lib/tinycvirt-tdxsvc.c \
    -o "$WORK/obj-$NAME/tinycvirt-tdxsvc.o" \
    -Ivendor-tinycc/lib -DTDXSVC_POOL_PAGES=$POOL_PAGES \
    -DTDXSVC_MAX_SESSIONS=2 \
    || { say_fail "$NAME: tinycvirt-tdxsvc.c build"; exit 1; }
objs="$objs $WORK/obj-$NAME/tinycvirt-tdxsvc.o"
for f in tinycplat-x86_64-ops tinycplat-x86_64-vectors \
         tinycvirt-x86_64-ops tinycvirt-tdx-ops; do
    "$cc" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj-$NAME/$f.o" \
        || { say_fail "$NAME: $f.s build"; exit 1; }
    objs="$objs $WORK/obj-$NAME/$f.o"
done
ar rcs "$sroot/lib/libtinycplat.a" $objs \
    || { say_fail "$NAME: libtinycplat archive"; exit 1; }
say_ok "$NAME: stage built"

SVCIMG=${SVCIMG:-$HOME/workspace/envs/linux-svc/out/service-x86_64-peer-none.img}
if [ -f "$SVCIMG" ]; then
    cp "$SVCIMG" "$sroot/lib/service-x86_64-peer-none.img" \
        || { say_fail "service image stage"; exit 1; }
else
    say_fail "service-x86_64-peer-none.img not found at $SVCIMG"
    exit 1
fi
SVCPLAN=${SVCPLAN:-$HOME/workspace/envs/linux-svc/out/peerplan-x86_64.bin}
if [ -f "$SVCPLAN" ]; then
    cp "$SVCPLAN" "$sroot/lib/peerplan-x86_64.bin" \
        || { say_fail "peerplan stage"; exit 1; }
else
    say_fail "peerplan-x86_64.bin not found at $SVCPLAN (the peer image and its partition plan are one deployment pair)"
    exit 1
fi

"$cc" "$TD/ccflowtdx.c" "$RTD/rig.c" \
    "$ROOT/service-image/src/tdxcd-core.c" \
    -I"$WORK" -I"$RTD" -I"$ROOT/service-image/src" \
    -I"$ROOT/vendor-tinycc/lib" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-ccflowtdx.bin" \
    2>"$WORK/ccflowtdx.linklog" \
    || { say_fail "payload link: $(cat "$WORK/ccflowtdx.linklog")"; exit 1; }
say_ok "payload linked"

# ----------------------------------------------------------------
# disk image + run (the tinycplat BIOS stubs, tdxsvc's way)
# ----------------------------------------------------------------
STAGE2_SECTORS=16
build_x86_image() {
    local payload=$1 img=$2
    as --32 --defsym STAGE2_SECTORS=$STAGE2_SECTORS \
        -o "$WORK/stage1.o" "$PLATD/stubs/x86-stage1.S" || return 1
    ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/stage1.elf" "$WORK/stage1.o" \
        && objcopy -O binary "$WORK/stage1.elf" "$WORK/stage1.bin" || return 1
    [ "$(stat -c %s "$WORK/stage1.bin")" = 512 ] || return 1
    as --32 -o "$WORK/stage2.o" "$TD/stubs/x86-stage2-big.S" || return 1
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
    # the container at its fixed LBA, clear of the payload
    [ $((1 + STAGE2_SECTORS + psec)) -le $TTDX_LBA ] || return 1
    dd if="$WORK/ccflow.ttdx" of="$img" bs=512 seek=$TTDX_LBA conv=notrunc 2>/dev/null
    python3 - "$img" "$psec" "$((1 + STAGE2_SECTORS))" "$psz" <<'PYEOF'
import struct, sys
img, psec, plba, psz = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
with open(img, "r+b") as f:
    f.seek(512 + 4)
    f.write(struct.pack("<H", psec))
    f.write(struct.pack("<H", plba))
    f.write(struct.pack("<I", psz))
PYEOF
}

img="$WORK/x86_64-ccflowtdx.img" log="$WORK/x86_64-ccflowtdx.serial"
build_x86_image "$WORK/x86_64-ccflowtdx.bin" "$img" \
    || { say_fail "disk image build"; exit 1; }
timeout 60 qemu-system-x86_64 -machine pc -m 64 -nic none \
    -cpu qemu64,vendor=GenuineIntel,-svm \
    -drive file="$img",format=raw,if=ide -boot order=c \
    -serial file:"$log" -display none \
    -device isa-debug-exit,iobase=0x501,iosize=0x04 \
    -no-reboot >/dev/null 2>&1
rc=$?
if [ $rc -ne 1 ]; then
    say_fail "qemu exit $rc, want 1 (payload rc 0); serial:"
    sed 's/^/    /' "$log" 2>/dev/null | head -30
elif ! grep -q "CCFLOWTDX-OK" "$log"; then
    say_fail "marker CCFLOWTDX-OK missing; serial:"
    sed 's/^/    /' "$log" 2>/dev/null | head -30
else
    say_ok "wiring: container consumed, measurement pinned, CCFLOWTDX-OK"
fi

[ $FAIL -eq 0 ] && echo "ccflow-tdx: PASS" || echo "ccflow-tdx: FAIL"
exit $FAIL
