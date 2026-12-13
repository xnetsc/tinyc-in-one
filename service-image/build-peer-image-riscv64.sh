#!/usr/bin/env bash
# build-peer-image-riscv64.sh - build the riscv64 service
# image for the peer seat: the minimal service kernel,
# channel module, init and daemon, plus the resource
# worker, the peer device tree, the boot parts the service
# restarts itself from, and the partition plan the entry
# stub partitions by.
# The aarch64 peer image's sibling (build-peer-image.sh):
# the same build in the same shape, with this machine's
# partition constants, toolchain and device tree.
#
# The partition constants below are the one source every
# consumer reads: the device tree is substituted from
# them, svcwork is compiled with them, and
# peerplan-riscv64.bin is packed from them.  The stub and
# the flat library carry no partition of their own - they
# read the plan and the descriptor it produces.
#
# Usage: build-peer-image-riscv64.sh
# Environment overrides: LINUX_SRC, SVC_OUT, SVC_BUILD.
set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"
SVC_OUT="${SVC_OUT:-$HOME/workspace/envs/linux-svc/out}"
DTC="${DTC:-$HOME/workspace/envs/dtc/usr/bin/dtc}"
[ -x "$DTC" ] || DTC=dtc
BUILD="${SVC_BUILD:-$HOME/workspace/envs/linux-svc/build-riscv64-peer}"
JOBS="${JOBS:-3}"
KARCH=riscv
CROSS="riscv64-linux-gnu-"
UCC="riscv64-linux-gnu-gcc"
KIMAGE=arch/riscv/boot/Image

# ---- the partition (single source) ----
# RAM runs 0x80000000..0xC0000000 on this machine.  The
# first 2 MiB are the entry stub's reserved span; the
# service partition follows it, the shared zone sits
# between the partitions, and the flat partition closes
# the map - the aarch64 seat's layout at this machine's
# RAM base.
SVC_MEM_BASE=0x80000000
SVC_MEM_SIZE=0x10000000
KERNEL_PA=0x80200000
# (the riscv kernel's conventional entry: the first
# address past the stub's reserved span, 2 MiB-aligned
# as the kernel's early mappings require)
DTB_PA=0x83F00000
INITRD_PA=0x85000000
WINDOW_PA=0x90000000
LEDGER_PA=0x90200000
LEDGER_SIZE=0x10000
POOL_PA=0x91000000
POOL_SIZE=0x8000000
POOL_BLOCK=0x200000
FLAT_MEM_BASE=0xA0000000
FLAT_MEM_SIZE=0x20000000
PAYLOAD_PA=0xA0100000
DESC_PA=0xA0080000
SVC_BOOT_HART=1
FLAT_CPU_MASK=1
SVC_CPU_MASK=14
MIG_CPU=3
# the migratable hart in the service kernel's own CPU
# numbering: riscv assigns logical ids to enabled harts
# only (hart0 is the flat side's, disabled in the service
# tree), so hart 3 is the kernel's cpu2.
MIG_OS_CPU=2
# doorbell numbers, in the receiving side's interrupt
# numbering: toward the service, the supervisor software
# interrupt (cause 1 in its cpu-intc numbering) the stub
# forwards the flat side's MSIP write as; toward the
# flat side, the platform layer's machine-software
# number (TINYCPLAT_IRQ_MSOFTWARE) - channel and
# resource bells are that one line.
BELL_TO_SVC=1
BELL_TO_FLAT=0x1003
RSRC_TO_FLAT=0x1003

mkdir -p "$BUILD" "$SVC_OUT" "$SVC_OUT/rootfs-peer-riscv"

if [ ! -f "$BUILD/.config" ]; then
    make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" tinyconfig
    "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m -O "$BUILD" \
        "$BUILD/.config" "$HERE/svc.fragment" \
        "$HERE/svc-peer-riscv.fragment"
    make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" olddefconfig
    # merge_config.sh can silently drop the fragments when the
    # base .config path and the -O directory interact badly;
    # verify the peer sentinels actually landed and redo the
    # merge with an explicit KCONFIG_CONFIG if they did not
    for sym in CONFIG_SMP CONFIG_HOTPLUG_CPU CONFIG_KEXEC \
               CONFIG_KEXEC_FILE \
               CONFIG_VIRTIO_PCI CONFIG_VIRTIO_BLK CONFIG_VIRTIO_CONSOLE CONFIG_SYSFS CONFIG_64BIT; do
        if ! grep -q "^$sym=y" "$BUILD/.config"; then
            KCONFIG_CONFIG="$BUILD/.config" \
            "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
                "$BUILD/.config" "$HERE/svc.fragment" \
                "$HERE/svc-peer-riscv.fragment"
            make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
                 CROSS_COMPILE="$CROSS" olddefconfig
            break
        fi
    done
    for sym in CONFIG_SMP CONFIG_HOTPLUG_CPU CONFIG_KEXEC \
               CONFIG_KEXEC_FILE \
               CONFIG_VIRTIO_PCI CONFIG_VIRTIO_BLK CONFIG_VIRTIO_CONSOLE CONFIG_SYSFS CONFIG_64BIT; do
        grep -q "^$sym=y" "$BUILD/.config" || {
            echo "build-peer-image-riscv64: $sym missing after config merge" >&2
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
    echo "build-peer-image-riscv64: CONFIG_VIRTIO_BLK missing in .config" >&2
    exit 1
}
# the file-based kexec loader the worker's self-restart
# loads through, verified on every build for the same
# reason: without it the syscall is a stub answering
# -ENOSYS and the shipped kernel cannot restart itself
# (the x86_64 seat's contract list carries the same
# symbol).
grep -q "^CONFIG_KEXEC_FILE=y" "$BUILD/.config" || {
    echo "build-peer-image-riscv64: CONFIG_KEXEC_FILE missing in .config" >&2
    exit 1
}
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" -j"$JOBS" \
     "$(basename "$KIMAGE")" modules

# init, the daemon, the resource worker: raw-syscall static
# programs.
# -fno-stack-protector is spelled out because a linux-gnu cross
# gcc may default the protector on (an aarch64-none-elf gcc
# defaults it off); these programs are
# -nostdlib, so no __stack_chk_guard provider exists.
# -mno-relax because the riscv linker otherwise relaxes
# accesses to the small-data section into gp-relative ones,
# and a raw _start (svc-sys.h) never sets gp - the first
# relaxed store faults on a zero gp (measured: svcwork
# segfault loop at its first .bss write).
"$UCC" -nostdlib -ffreestanding -static -O2 -fno-stack-protector -mno-relax \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer-riscv/init" "$HERE/src/init.c"
"$UCC" -nostdlib -ffreestanding -static -O2 -fno-stack-protector -mno-relax \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer-riscv/svcd" "$HERE/src/svcd.c"
"$UCC" -nostdlib -ffreestanding -static -O2 -fno-stack-protector -mno-relax \
    -I"$ROOT/freestanding-include" \
    -DSVCWORK_MIG_CPU=$MIG_CPU \
    -DSVCWORK_MIG_OS_CPU=$MIG_OS_CPU \
    -DSVCWORK_KERNEL_PA=$KERNEL_PA \
    -DSVCWORK_INITRD_PA=$INITRD_PA \
    -DSVCWORK_DTB_PA=$DTB_PA \
    -DSVCWORK_BLOCK_SIZE=$POOL_BLOCK \
    -o "$SVC_OUT/rootfs-peer-riscv/svcwork" "$HERE/src/svcwork.c"
# the confidential-computing assistant: coved, the
# service-side half of the CoVE assistant face - the
# daemon reaches it with the operations the flat program
# executes.  Built from the same raw-syscall userland as
# the daemon, in its combined-image binding (the channel
# device's window plus the relay socket, the sevcd/ccacd
# shape); the /dev/mem scan binding in the same source is
# the standalone CoVE rig's, not this seat's.
"$UCC" -nostdlib -ffreestanding -static -O2 -fno-stack-protector -mno-relax \
    -I"$ROOT/freestanding-include" -DCOVED_RELAY_BINDING \
    -o "$SVC_OUT/rootfs-peer-riscv/coved" \
    "$HERE/src/coved.c" "$HERE/src/coved-core.c" -lgcc

# the channel module, against this kernel build
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" M="$HERE/src" modules
cp "$HERE/src/tinycsvc.ko" "$SVC_OUT/rootfs-peer-riscv/"

# device tree, iterated to a fixed point: the chosen
# initrd end names the final initramfs size, which itself
# contains the tree.  The tree's size does not change
# between passes (the values are fixed-width cells), but
# the initramfs is gzipped over the tree's bytes, so its
# size still moves by a few bytes per pass - iterate until
# the end the tree names equals the size of the initramfs
# that contains that very tree, and fail if it never
# settles (a mismatched end truncates the archive's tail
# and the kernel refuses it).
build_initrd() { # $1 = list file, $2 = out gz
    "$BUILD/usr/gen_init_cpio" "$1" > "$2.cpio"
    gzip -9 -c "$2.cpio" > "$2"
}
write_list() { # $1 = list file, $2 = with boot parts (0/1)
    {
        echo "dir /dev 755 0 0"
        echo "nod /dev/console 600 0 0 c 5 1"
        echo "nod /dev/null 666 0 0 c 1 3"
        echo "dir /fat 755 0 0"
        echo "dir /ext4 755 0 0"
        echo "dir /ntfs 755 0 0"
        echo "dir /sys 755 0 0"
        echo "file /init $SVC_OUT/rootfs-peer-riscv/init 755 0 0"
        echo "file /svcd $SVC_OUT/rootfs-peer-riscv/svcd 755 0 0"
        echo "file /svcwork $SVC_OUT/rootfs-peer-riscv/svcwork 755 0 0"
        echo "file /coved $SVC_OUT/rootfs-peer-riscv/coved 755 0 0"
        echo "file /tinycsvc.ko $SVC_OUT/rootfs-peer-riscv/tinycsvc.ko 644 0 0"
        echo "file /peer $HERE/peer-marker 644 0 0"
        if [ "$2" = 1 ]; then
            # /kernel is the kexec copy svcwork loads, not the
            # copy the stub boots: this kernel's only
            # kexec_file loader is the ELF loader
            # (arch/riscv/kernel/machine_kexec_file.c registers
            # elf_kexec_ops alone), and the flat Image is not
            # an ELF - measured in-seat, kexec_file_load on it
            # answers -ENOEXEC and the restart never happens.
            # The stub-booted copy in the image's kernel slot
            # stays the flat Image (see the assembly below).
            echo "file /kernel $BUILD/vmlinux 644 0 0"
            echo "file /initrd.img $SVC_OUT/initrd-peer-riscv-pass1.cpio.gz 644 0 0"
            echo "file /svc.dtb $SVC_OUT/svc-peer-riscv.dtb 644 0 0"
        fi
    } > "$1"
}
echo "tinyc service image, peer seat" > "$HERE/peer-marker"

write_list "$SVC_OUT/rootfs-peer-riscv/list1" 0
build_initrd "$SVC_OUT/rootfs-peer-riscv/list1" \
             "$SVC_OUT/initrd-peer-riscv-pass1.cpio.gz"

ISTART=$((INITRD_PA))
# The tree carries the initramfs end in its chosen node, and
# the initramfs carries the tree: a self-reference.  Iterating
# it to a byte-exact fixed point is not guaranteed to
# terminate - the gzip size of the archive wobbles by a byte
# with the very value being solved for (measured: a 2-cycle,
# 2163685 <-> 2163686, with a constant-size tree).  So the
# placed size is chosen, not solved: measure the archive
# once, round its size up to a 4096 boundary plus one spare
# block, write THAT end into the tree, rebuild, and pad the
# archive with trailing zeros to exactly the chosen size
# (the kernel's initramfs unpacker skips zero padding after
# the gzip member).  The end in the tree is then the exact
# size of the image as placed, by construction.
IEND=$((ISTART + 0x2000000))
sed -e "s/@INITRD_ADDR@/$ISTART/" \
    -e "s/@INITRD_END@/$IEND/" \
    "$HERE/svc-peer-riscv.dts.in" > "$SVC_OUT/svc-peer-riscv.dts"
"$DTC" -I dts -O dtb -o "$SVC_OUT/svc-peer-riscv.dtb" \
    "$SVC_OUT/svc-peer-riscv.dts" 2>/dev/null
write_list "$SVC_OUT/rootfs-peer-riscv/list2" 1
build_initrd "$SVC_OUT/rootfs-peer-riscv/list2" \
             "$SVC_OUT/initrd-peer-riscv.cpio.gz"
RAW=$(stat -c %s "$SVC_OUT/initrd-peer-riscv.cpio.gz")
PADDED=$(( (RAW / 4096 + 2) * 4096 ))
IEND=$((ISTART + PADDED))
sed -e "s/@INITRD_ADDR@/$ISTART/" \
    -e "s/@INITRD_END@/$IEND/" \
    "$HERE/svc-peer-riscv.dts.in" > "$SVC_OUT/svc-peer-riscv.dts"
"$DTC" -I dts -O dtb -o "$SVC_OUT/svc-peer-riscv.dtb" \
    "$SVC_OUT/svc-peer-riscv.dts" 2>/dev/null
build_initrd "$SVC_OUT/rootfs-peer-riscv/list2" \
             "$SVC_OUT/initrd-peer-riscv.cpio.gz"
RAW=$(stat -c %s "$SVC_OUT/initrd-peer-riscv.cpio.gz")
if [ "$RAW" -gt "$PADDED" ]; then
    echo "build-peer-image-riscv64: initrd grew past its padded size ($RAW > $PADDED)" >&2
    exit 1
fi
truncate -s "$PADDED" "$SVC_OUT/initrd-peer-riscv.cpio.gz"

# pack: header, then 4096-aligned kernel / initrd / dtb,
# in the TSVI container
python3 - "$BUILD/$KIMAGE" "$SVC_OUT/initrd-peer-riscv.cpio.gz" \
        "$SVC_OUT/svc-peer-riscv.dtb" \
        "$SVC_OUT/service-riscv64-peer-none.img" <<'EOF'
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
print(f"service-riscv64-peer-none.img: total {len(img)} bytes "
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
python3 - "$SVC_OUT/peerplan-riscv64.bin" <<EOF
import struct

plan = struct.pack(
    "<II12Q7I4x5Q",
    0x31505054, 2,
    $PAYLOAD_PA, $KERNEL_PA, $INITRD_PA, $DTB_PA, $DESC_PA,
    $WINDOW_PA, $LEDGER_PA, $LEDGER_SIZE,
    $POOL_PA, $POOL_SIZE, $POOL_BLOCK,
    $SVC_BOOT_HART,
    $FLAT_CPU_MASK, $SVC_CPU_MASK, $MIG_CPU,
    $BELL_TO_SVC, $BELL_TO_FLAT, $RSRC_TO_FLAT, 0,
    $SVC_MEM_BASE, $SVC_MEM_SIZE,
    $FLAT_MEM_BASE, $FLAT_MEM_SIZE,
    $KERNEL_MEM_SIZE)
assert len(plan) == 176, len(plan)
with open("$SVC_OUT/peerplan-riscv64.bin", "wb") as f:
    f.write(plan)
print(f"peerplan-riscv64.bin: {len(plan)} bytes")
EOF
