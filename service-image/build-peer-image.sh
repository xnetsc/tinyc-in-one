#!/usr/bin/env bash
# build-peer-image.sh - build the aarch64 service image for
# the peer seat: the same minimal service kernel, channel
# module, init and daemon as the nested seat's image, plus
# the resource worker, the peer device tree, the boot parts
# the service restarts itself from, and the partition plan
# the entry stub partitions by.
#
# The partition constants below are the one source every
# consumer reads: the device tree is substituted from them,
# svcwork is compiled with them, and peerplan.bin is packed
# from them.  The stub and the flat library carry no
# partition of their own - they read the plan and the
# descriptor it produces.
#
# Usage: build-peer-image.sh
# Environment overrides: LINUX_SRC, SVC_OUT (as in
# build-image.sh).
set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"
SVC_OUT="${SVC_OUT:-$HOME/workspace/envs/linux-svc/out}"
DTC="${DTC:-$HOME/workspace/envs/dtc/usr/bin/dtc}"
[ -x "$DTC" ] || DTC=dtc
BUILD="$HOME/workspace/envs/linux-svc/build-aarch64-peer"
JOBS="${JOBS:-3}"
KARCH=arm64
CROSS="$HOME/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-"
UCC="$HOME/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-gcc"
KIMAGE=arch/arm64/boot/Image

# ---- the partition (single source) ----
SVC_MEM_BASE=0x40000000
SVC_MEM_SIZE=0x10000000
KERNEL_PA=0x40000000
# (the service kernel's Image header declares text_offset
# 0: it must sit at the 2 MiB-aligned partition base
# itself - its early block mappings are built from the
# load address aligned down to the block size, so any
# offset from the base silently shifts every kernel
# mapping by that offset; measured on the harness)
DTB_PA=0x43F00000
INITRD_PA=0x45000000
# (not 0x44000000: AAVMF keeps a 128 KiB boot-services
# allocation at DRAM+64 MiB on the reference machine, and
# the stub places the parts with AllocateAddress - the
# initrd must sit clear of it; measured on the harness
# firmware, see the round's CHECK)
WINDOW_PA=0x50000000
LEDGER_PA=0x50200000
LEDGER_SIZE=0x10000
POOL_PA=0x51000000
POOL_SIZE=0x8000000
POOL_BLOCK=0x200000
FLAT_MEM_BASE=0x60000000
FLAT_MEM_SIZE=0x20000000
PAYLOAD_PA=0x60100000
DESC_PA=0x60080000
SVC_BOOT_MPIDR=0x80000001
FLAT_CPU_MASK=1
SVC_CPU_MASK=14
MIG_CPU=3
# the migratable CPU's number in the service kernel's own
# numbering: the service tree describes cpu@1..3 only, the
# kernel numbers them 0..2 (measured in-seat: logical CPU1
# is MPIDR 2), so MPIDR 3 is the kernel's cpu2 - svcwork's
# ledger index stays 3, only its sysfs/affinity operations
# use this number (see SVCWORK_MIG_OS_CPU in svcwork.c)
MIG_OS_CPU=2
BELL_TO_SVC=72
BELL_TO_FLAT=73
RSRC_TO_FLAT=74

mkdir -p "$BUILD" "$SVC_OUT" "$SVC_OUT/rootfs-peer"

if [ ! -f "$BUILD/.config" ]; then
    make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" tinyconfig
    "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m -O "$BUILD" \
        "$BUILD/.config" "$HERE/svc.fragment" \
        "$HERE/svc-peer.fragment"
    make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" olddefconfig
    # merge_config.sh can silently drop the fragments when the
    # base .config path and the -O directory interact badly;
    # verify the peer sentinels actually landed and redo the
    # merge with an explicit KCONFIG_CONFIG if they did not
    for sym in CONFIG_HOTPLUG_CPU CONFIG_KEXEC CONFIG_VIRTIO_CONSOLE \
               CONFIG_VIRTIO_BLK CONFIG_VIRTIO_NET \
               CONFIG_VIRTIO_PCI CONFIG_VIRTIO_MMIO \
               CONFIG_EFI_PARTITION CONFIG_SYSFS; do

        if ! grep -q "^$sym=y" "$BUILD/.config"; then
            KCONFIG_CONFIG="$BUILD/.config" \
            "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
                "$BUILD/.config" "$HERE/svc.fragment" \
                "$HERE/svc-peer.fragment"
            make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
                 CROSS_COMPILE="$CROSS" olddefconfig
            break
        fi
    done
    for sym in CONFIG_HOTPLUG_CPU CONFIG_KEXEC CONFIG_VIRTIO_CONSOLE \
               CONFIG_VIRTIO_BLK CONFIG_VIRTIO_NET \
               CONFIG_VIRTIO_PCI CONFIG_VIRTIO_MMIO \
               CONFIG_EFI_PARTITION CONFIG_SYSFS; do

        grep -q "^$sym=y" "$BUILD/.config" || {
            echo "build-peer-image: $sym missing after config merge" >&2
            exit 1
        }
    done
fi
# the block driver the service reaches the assigned disks
# through, verified on every build, not just the first:
# an existing .config is never re-merged above, so without
# this check a stale config from an older script vintage
# silently ships a kernel that cannot see the disks it
# serves (the x86_64 seat's script carries the same
# every-build contract list).
grep -q "^CONFIG_VIRTIO_BLK=y" "$BUILD/.config" || {
    echo "build-peer-image: CONFIG_VIRTIO_BLK missing in .config" >&2
    exit 1
}
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" -j"$JOBS" \
     "$(basename "$KIMAGE")" modules

# init, the daemon, the resource worker: raw-syscall static
# programs, the same shape as the nested image's
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer/init" "$HERE/src/init.c"
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer/svcd" "$HERE/src/svcd.c"
# the peer seat is aarch64: its assistant is ccacd, the
# same component the nested aarch64 image carries
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer/ccacd" \
    "$HERE/src/ccacd.c" "$HERE/src/ccacd-core.c"
# the worker hands the running kernel's boot arguments to
# its own kexec, and the one source for them is the device
# tree template below - extract, never duplicate
BOOTARGS=$(sed -n 's/^[[:space:]]*bootargs = "\(.*\)";/\1/p' \
    "$HERE/svc-peer.dts.in" | head -n 1)
[ -n "$BOOTARGS" ] || {
    echo "build-peer-image: no bootargs in svc-peer.dts.in" >&2
    exit 1
}
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 -mno-outline-atomics \
    -I"$ROOT/freestanding-include" \
    -DSVCWORK_MIG_CPU=$MIG_CPU \
    -DSVCWORK_MIG_OS_CPU=$MIG_OS_CPU \
    -DSVCWORK_KERNEL_PA=$KERNEL_PA \
    -DSVCWORK_INITRD_PA=$INITRD_PA \
    -DSVCWORK_DTB_PA=$DTB_PA \
    -DSVCWORK_BLOCK_SIZE=$POOL_BLOCK \
    "-DSVCWORK_BOOTARGS=\"$BOOTARGS\"" \
    -o "$SVC_OUT/rootfs-peer/svcwork" "$HERE/src/svcwork.c"

# the channel module, against this kernel build
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" M="$HERE/src" modules
cp "$HERE/src/tinycsvc.ko" "$SVC_OUT/rootfs-peer/"

# device tree and initramfs: the chosen initrd end in
# the tree names the size of the initramfs that contains
# the tree itself - a self-reference, settled by the
# measure-and-pad construction at the bottom of this
# script (a mismatched end truncates the archive's tail
# and the kernel refuses it).
build_initrd() { # $1 = list file, $2 = out gz
    # every timestamp in the archive is pinned: the
    # measured size below must be a function of the
    # content alone, and wall-clock stamps (gen_init_cpio's
    # defaults, the tree file's mtime, the gzip header)
    # otherwise move the compressed size by a byte or
    # two between otherwise identical builds (measured)
    "$BUILD/usr/gen_init_cpio" -t 0 "$1" > "$2.cpio"
    gzip -9 -n -c "$2.cpio" > "$2"
}
write_list() { # $1 = list file, $2 = with boot parts (0/1)
    {
        echo "dir /dev 755 0 0"
        echo "nod /dev/console 600 0 0 c 5 1"
        echo "nod /dev/null 666 0 0 c 1 3"
        echo "dir /fat 755 0 0"
        echo "dir /ext4 755 0 0"
        echo "dir /ntfs 755 0 0"
        echo "dir /fwenv 755 0 0"
        echo "dir /sys 755 0 0"
        echo "file /init $SVC_OUT/rootfs-peer/init 755 0 0"
        echo "file /svcd $SVC_OUT/rootfs-peer/svcd 755 0 0"
        echo "file /ccacd $SVC_OUT/rootfs-peer/ccacd 755 0 0"
        echo "file /svcwork $SVC_OUT/rootfs-peer/svcwork 755 0 0"
        echo "file /tinycsvc.ko $SVC_OUT/rootfs-peer/tinycsvc.ko 644 0 0"
        echo "file /peer $HERE/peer-marker 644 0 0"
        if [ "$2" = 1 ]; then
            echo "file /kernel $BUILD/$KIMAGE 644 0 0"
            echo "file /initrd.img $SVC_OUT/initrd-peer-pass1.cpio.gz 644 0 0"
            echo "file /svc.dtb $SVC_OUT/svc-peer.dtb 644 0 0"
        fi
    } > "$1"
}
echo "tinyc service image, peer seat" > "$HERE/peer-marker"

write_list "$SVC_OUT/rootfs-peer/list1" 0
build_initrd "$SVC_OUT/rootfs-peer/list1" \
             "$SVC_OUT/initrd-peer-pass1.cpio.gz"

ISTART=$((INITRD_PA))
# the initramfs carries the tree: a self-reference.
# Iterating it to a byte-exact fixed point is not
# guaranteed to terminate - the gzip size of the archive
# wobbles by a byte with the very value being solved for
# (measured on this tree's current content: a 2-cycle,
# 2307542 <-> 2307543, with a constant-size tree; the
# riscv sibling line measured the same and switched
# first).  So the placed size is chosen, not solved:
# measure the archive once, round its size up to a 4096
# boundary plus one spare block, write THAT end into the
# tree, rebuild, and pad the archive with trailing zeros
# to exactly the chosen size (the kernel's initramfs
# unpacker skips zero padding after the gzip member).
# The end in the tree is then the exact size of the
# archive as placed, by construction.
IEND=$((ISTART + 0x2000000))
sed -e "s/@INITRD_ADDR@/$ISTART/" \
    -e "s/@INITRD_END@/$IEND/" \
    "$HERE/svc-peer.dts.in" > "$SVC_OUT/svc-peer.dts"
"$DTC" -I dts -O dtb -o "$SVC_OUT/svc-peer.dtb" \
    "$SVC_OUT/svc-peer.dts" 2>/dev/null
touch -d @0 "$SVC_OUT/svc-peer.dtb"
write_list "$SVC_OUT/rootfs-peer/list2" 1
build_initrd "$SVC_OUT/rootfs-peer/list2" \
             "$SVC_OUT/initrd-peer.cpio.gz"
RAW=$(stat -c %s "$SVC_OUT/initrd-peer.cpio.gz")
PADDED=$(( (RAW / 4096 + 2) * 4096 ))
IEND=$((ISTART + PADDED))
sed -e "s/@INITRD_ADDR@/$ISTART/" \
    -e "s/@INITRD_END@/$IEND/" \
    "$HERE/svc-peer.dts.in" > "$SVC_OUT/svc-peer.dts"
"$DTC" -I dts -O dtb -o "$SVC_OUT/svc-peer.dtb" \
    "$SVC_OUT/svc-peer.dts" 2>/dev/null
touch -d @0 "$SVC_OUT/svc-peer.dtb"
build_initrd "$SVC_OUT/rootfs-peer/list2" \
             "$SVC_OUT/initrd-peer.cpio.gz"
RAW=$(stat -c %s "$SVC_OUT/initrd-peer.cpio.gz")
if [ "$RAW" -gt "$PADDED" ]; then
    echo "build-peer-image: initrd grew past its padded size ($RAW > $PADDED)" >&2
    exit 1
fi
truncate -s "$PADDED" "$SVC_OUT/initrd-peer.cpio.gz"

# pack: header, then 4096-aligned kernel / initrd / dtb,
# the same container as the nested image
python3 - "$BUILD/$KIMAGE" "$SVC_OUT/initrd-peer.cpio.gz" \
        "$SVC_OUT/svc-peer.dtb" \
        "$SVC_OUT/service-aarch64-peer-none.img" <<'EOF'
import struct, sys

kpath, ipath, dpath, out = sys.argv[1:5]
def rd(p):
    with open(p, "rb") as f:
        return f.read()
kernel, initrd, dtb = rd(kpath), rd(ipath), rd(dpath)
def align(n):
    return (n + 4095) & ~4095
hdr = 4096
koff = hdr
ioff = koff + align(len(kernel))
doff = ioff + align(len(initrd))
total = doff + align(len(dtb))
img = bytearray(total)
struct.pack_into("<IIQQQQQQ", img, 0, 0x49565354, 1, koff,
                 len(kernel), ioff, len(initrd), doff,
                 len(dtb))
img[koff:koff + len(kernel)] = kernel
img[ioff:ioff + len(initrd)] = initrd
img[doff:doff + len(dtb)] = dtb
with open(out, "wb") as f:
    f.write(img)
print(f"service-aarch64-peer-none.img: total {len(img)} bytes "
      f"(kernel {len(kernel)}, initrd {len(initrd)}, "
      f"dtb {len(dtb)})")
EOF

# the partition plan the stub partitions by, packed from
# the same constants (layout: tinycsvc-peer.h; the C
# structure is 176 bytes with its alignment padding).
# The kernel's runtime footprint (file image + BSS) comes
# from the kernel build's own symbol table: _end - _text.
KERNEL_MEM_SIZE=$(python3 - "$BUILD/System.map" <<'PYEOF'
import sys
lo = hi = None
for line in open(sys.argv[1]):
    p = line.split()
    if len(p) >= 3 and p[2] == "_text":
        lo = int(p[0], 16)
    if len(p) >= 3 and p[2] == "_end":
        hi = int(p[0], 16)
print(hi - lo)
PYEOF
)
python3 - "$SVC_OUT/peerplan.bin" <<EOF
import struct

plan = struct.pack(
    "<II12Q7I4x5Q",
    0x31505054, 2,
    $PAYLOAD_PA, $KERNEL_PA, $INITRD_PA, $DTB_PA, $DESC_PA,
    $WINDOW_PA, $LEDGER_PA, $LEDGER_SIZE,
    $POOL_PA, $POOL_SIZE, $POOL_BLOCK,
    $SVC_BOOT_MPIDR,
    $FLAT_CPU_MASK, $SVC_CPU_MASK, $MIG_CPU,
    $BELL_TO_SVC, $BELL_TO_FLAT, $RSRC_TO_FLAT, 0,
    $SVC_MEM_BASE, $SVC_MEM_SIZE,
    $FLAT_MEM_BASE, $FLAT_MEM_SIZE,
    $KERNEL_MEM_SIZE)
assert len(plan) == 176, len(plan)
with open("$SVC_OUT/peerplan.bin", "wb") as f:
    f.write(plan)
print(f"peerplan.bin: {len(plan)} bytes")
EOF
