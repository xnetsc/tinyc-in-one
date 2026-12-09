#!/usr/bin/env bash
# build-image.sh - build one architecture's default service
# image: the minimal service kernel, the channel module,
# and an initramfs holding the image's init and the service
# daemon, packed behind the image header the framework's
# loader reads (tinycvirt-svc.h).
#
# The image is a package artifact: it ships in the package
# environment as service-<arch>-none.img and is never part
# of a compiled flat program; the compiler copies it beside
# a program's output only when the program references the
# service surface.
#
# Usage: build-image.sh <aarch64|x86_64|riscv64>
# Environment overrides: LINUX_SRC (default
# ~/workspace/envs/linux-svc/linux-6.6.58), SVC_OUT
# (default ~/workspace/envs/linux-svc/out), BUILD (the
# kernel build directory, default
# ~/workspace/envs/linux-svc/build-<arch>), CROSS and UCC
# (the cross prefix and the userland compiler; defaults
# are the per-architecture values in the case below - CI
# has no ~/workspace/envs layout and overrides all three).
set -eu

ARCH="${1:?usage: build-image.sh <aarch64|x86_64|riscv64>}"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"
SVC_OUT="${SVC_OUT:-$HOME/workspace/envs/linux-svc/out}"
DTC="${DTC:-$HOME/workspace/envs/dtc/usr/bin/dtc}"
[ -x "$DTC" ] || DTC=dtc
BUILD="${BUILD:-$HOME/workspace/envs/linux-svc/build-$ARCH}"
JOBS="${JOBS:-3}"

case "$ARCH" in
aarch64)
    KARCH=arm64
    CROSS="${CROSS-$HOME/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-}"
    UCC="${UCC-$HOME/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-gcc}"
    KIMAGE=arch/arm64/boot/Image
    ;;
x86_64)
    KARCH=x86
    CROSS="${CROSS-}"
    UCC="${UCC-x86_64-linux-gnu-gcc}"
    KIMAGE=arch/x86/boot/bzImage
    ;;
riscv64)
    KARCH=riscv
    CROSS="${CROSS-riscv64-linux-gnu-}"
    UCC="${UCC-riscv64-linux-gnu-gcc}"
    KIMAGE=arch/riscv/boot/Image
    ;;
esac

mkdir -p "$BUILD" "$SVC_OUT" "$SVC_OUT/rootfs-$ARCH"

if [ ! -f "$BUILD/.config" ]; then
    make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" tinyconfig
    "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m -O "$BUILD" \
        "$BUILD/.config" "$HERE/svc.fragment"
    if [ "$ARCH" = x86_64 ]; then
        # tinyconfig on ARCH=x86 defaults to a 32-bit kernel;
        # the x86_64 service image is a 64-bit kernel (the
        # userland it carries - Docker, the SGX stack - is
        # 64-bit, and the channel module's 64-bit arithmetic
        # has no libgcc division helpers to fall back on)
        "$LINUX_SRC/scripts/config" --file "$BUILD/.config" \
            --enable 64BIT
    fi

    make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" olddefconfig
fi
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" -j"$JOBS" \
     "$(basename "$KIMAGE")" modules

# init and the daemon: raw-syscall static programs
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-$ARCH/init" "$HERE/src/init.c"
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-$ARCH/svcd" "$HERE/src/svcd.c"
# the architecture's confidential-computing assistant,
# when the architecture has one: the image carries it and
# init supervises it (its relay endpoint is how the
# daemon reaches the confidential-computing operations
# the flat program executes).  Built from the same
# raw-syscall userland as the daemon.
case "$ARCH" in
x86_64)
    "$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
        -I"$ROOT/freestanding-include" \
        -o "$SVC_OUT/rootfs-$ARCH/sevcd" \
        "$HERE/src/sevcd.c" "$HERE/src/sevcd-core.c" \
        "$ROOT/vendor-tinycc/lib/tinycsnp-ld.c" \
        "$ROOT/vendor-tinycc/lib/tinycsha384.c"
    "$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
        -I"$ROOT/freestanding-include" \
        -o "$SVC_OUT/rootfs-$ARCH/tdxcd" \
        "$HERE/src/tdxcd.c" "$HERE/src/tdxcd-core.c"
    ;;
aarch64)
    "$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
        -I"$ROOT/freestanding-include" \
        -o "$SVC_OUT/rootfs-$ARCH/ccacd" \
        "$HERE/src/ccacd.c" "$HERE/src/ccacd-core.c"
    ;;
riscv64)
    "$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
        -I"$ROOT/freestanding-include" \
        -o "$SVC_OUT/rootfs-$ARCH/coved" \
        "$HERE/src/coved.c" "$HERE/src/coved-core.c" -lgcc
    ;;
esac


# the channel module, against this kernel build
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" M="$HERE/src" modules
cp "$HERE/src/tinycsvc.ko" "$SVC_OUT/rootfs-$ARCH/"

# initramfs
LIST="$SVC_OUT/rootfs-$ARCH/list"
{
    echo "dir /dev 755 0 0"
    echo "nod /dev/console 600 0 0 c 5 1"
    echo "nod /dev/null 666 0 0 c 1 3"
    echo "dir /fat 755 0 0"
    echo "dir /ext4 755 0 0"
    echo "dir /ntfs 755 0 0"
    echo "dir /fwenv 755 0 0"
    echo "dir /sys 755 0 0"
    echo "file /init $SVC_OUT/rootfs-$ARCH/init 755 0 0"
    echo "file /svcd $SVC_OUT/rootfs-$ARCH/svcd 755 0 0"
    case "$ARCH" in
    x86_64)
        echo "file /sevcd $SVC_OUT/rootfs-$ARCH/sevcd 755 0 0"
        echo "file /tdxcd $SVC_OUT/rootfs-$ARCH/tdxcd 755 0 0"
        ;;
    aarch64)
        echo "file /ccacd $SVC_OUT/rootfs-$ARCH/ccacd 755 0 0"
        ;;
    riscv64)
        echo "file /coved $SVC_OUT/rootfs-$ARCH/coved 755 0 0"
        ;;
    esac

    echo "file /tinycsvc.ko $SVC_OUT/rootfs-$ARCH/tinycsvc.ko 644 0 0"
} > "$LIST"
"$BUILD/usr/gen_init_cpio" "$LIST" > "$SVC_OUT/initrd-$ARCH.cpio"
gzip -9 -c "$SVC_OUT/initrd-$ARCH.cpio" > "$SVC_OUT/initrd-$ARCH.cpio.gz"

# device tree (aarch64: the only architecture whose service
# machine boots through the framework's DT path today)
DTB_SIZE=0
if [ "$ARCH" = aarch64 ]; then
    KSIZE=$(stat -c %s "$BUILD/$KIMAGE")
    ISIZE=$(stat -c %s "$SVC_OUT/initrd-$ARCH.cpio.gz")
    # the framework loads the kernel at IPA 0x60200000 and
    # the initrd at 0x62000000 (tinycvirt-svc-aarch64.c)
    ISTART=$((0x62000000))
    IEND=$((ISTART + ISIZE))
    sed -e "s/@INITRD_ADDR@/$ISTART/" \
        -e "s/@INITRD_END@/$IEND/" \
        "$HERE/svc.dts.in" > "$SVC_OUT/svc-$ARCH.dts"
    "$DTC" -I dts -O dtb -o "$SVC_OUT/svc-$ARCH.dtb" \
        "$SVC_OUT/svc-$ARCH.dts" 2>/dev/null
    DTB_SIZE=$(stat -c %s "$SVC_OUT/svc-$ARCH.dtb")
    : "$KSIZE"
fi

# pack: header, then 4096-aligned kernel / initrd / dtb
python3 - "$ARCH" "$BUILD/$KIMAGE" "$SVC_OUT/initrd-$ARCH.cpio.gz" \
        "$SVC_OUT/svc-$ARCH.dtb" "$SVC_OUT/service-$ARCH-none.img" <<'EOF'
import struct, sys, os

arch, kpath, ipath, dpath, out = sys.argv[1:6]
def rd(p):
    with open(p, "rb") as f:
        return f.read()
kernel = rd(kpath)
initrd = rd(ipath)
dtb = rd(dpath) if os.path.exists(dpath) else b""
def align(n):
    return (n + 4095) & ~4095
hdr = 4096
koff = hdr
ioff = koff + align(len(kernel))
doff = ioff + align(len(initrd))
total = doff + align(len(dtb)) if dtb else ioff + align(len(initrd))
img = bytearray(total)
struct.pack_into("<IIQQQQQQ", img, 0, 0x49565354, 1, koff,
                 len(kernel), ioff, len(initrd),
                 doff if dtb else 0, len(dtb))
img[koff:koff + len(kernel)] = kernel
img[ioff:ioff + len(initrd)] = initrd
if dtb:
    img[doff:doff + len(dtb)] = dtb
with open(out, "wb") as f:
    f.write(img)
print(f"service-{arch}-none.img: total {len(img)} bytes "
      f"(kernel {len(kernel)}, initrd {len(initrd)}, dtb {len(dtb)})")
EOF
