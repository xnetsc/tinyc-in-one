#!/usr/bin/env bash
# build-peer1-image.sh - build the aarch64 service image
# for the peer seat's second phase (the single-CPU
# co-kernel seat): the same minimal service kernel,
# channel module, init and daemon as the peer image,
# plus the interrupt pipe in the kernel (a patch the
# build applies to the kernel tree, plus the switch
# core and pipe header copied in from the library's
# single sources), the co-kernel device tree (one CPU;
# the channel node names the pipe's lines), and a
# partition plan whose flags word carries the co-kernel
# bit - the entry stub enters this kernel on the shared
# boot CPU through the pipe instead of starting a CPU
# of its own with PSCI.
#
# The partition constants are the peer image's, with
# the CPU division collapsed onto the one shared CPU:
# both masks name CPU 0, and the service boots on the
# machine's boot MPIDR.  Everything else - memory,
# window, ledger, pool, doorbells - is the peer seat's
# own layout, unchanged.
#
# Usage: build-peer1-image.sh
# Environment overrides: LINUX_SRC, SVC_OUT (as in the
# peer image scripts).
set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"
if [ ! -d "$LINUX_SRC" ]; then
    echo "build-peer1-image: kernel source tree not found: $LINUX_SRC" >&2
    echo "build-peer1-image: set LINUX_SRC to an unpacked Linux 6.6.58 tree" >&2
    exit 1
fi
SVC_OUT="${SVC_OUT:-$HOME/workspace/envs/linux-svc/out}"
DTC="${DTC:-$HOME/workspace/envs/dtc/usr/bin/dtc}"
[ -x "$DTC" ] || DTC=dtc
BUILD="$HOME/workspace/envs/linux-svc/build-aarch64-peer1"
JOBS="${JOBS:-3}"
KARCH=arm64
CROSS="$HOME/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-"
UCC="$HOME/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-gcc"
KIMAGE=arch/arm64/boot/Image

# ---- the partition (the peer seat's constants; the
# ---- CPU division is the one shared CPU) ----
SVC_MEM_BASE=0x40000000
SVC_MEM_SIZE=0x10000000
KERNEL_PA=0x40000000
DTB_PA=0x43F00000
INITRD_PA=0x45000000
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
SVC_BOOT_MPIDR=0x80000000
FLAT_CPU_MASK=1
SVC_CPU_MASK=1
MIG_CPU=0
# the doorbell toward the service, in the receiving
# side's interrupt numbering (the plan field's own
# contract): in this seat the service kernel runs on
# the machine's own GIC with no hypervisor translating
# for it, and its channel module's doorbell line is
# SPI 40 (svc-peer1.dts.in).  The first phase's 72 is
# that seat's hypervisor-mediated line and reaches
# nothing here.
BELL_TO_SVC=40
BELL_TO_FLAT=73
RSRC_TO_FLAT=74
PLAN_FLAGS=1

mkdir -p "$BUILD" "$SVC_OUT" "$SVC_OUT/rootfs-peer1"

# ---- the pipe in the kernel tree: the patch, then the
# ---- two single-source copies (the switch core and
# ---- the pipe page header), refreshed on every build
# ---- so the kernel side can never drift from the
# ---- library's sources ----
if ! grep -q "tinycpipe_take" \
        "$LINUX_SRC/drivers/irqchip/irq-gic.c"; then
    (cd "$LINUX_SRC" && patch -p1 --no-backup-if-mismatch \
        < "$HERE/tinycpipe/0001-irqchip-gic-tinycpipe.patch")
fi
grep -q "tinycpipe_take" "$LINUX_SRC/drivers/irqchip/irq-gic.c" || {
    echo "build-peer1-image: pipe patch did not land" >&2
    exit 1
}
cp "$ROOT/freestanding-include/tinycsvc-pipe.h" \
   "$LINUX_SRC/drivers/irqchip/tinycsvc-pipe.h"
cp "$ROOT/vendor-tinycc/lib/tinycpipe-core.S" \
   "$LINUX_SRC/drivers/irqchip/irq-gic-tinycpipe-core.S"

# ----------------------------------------------------------------
# the kernel configuration is regenerated from the
# fragment set on every build, as in the peer image
# scripts.  A configuration is a pure function of
# the tinyconfig base, the fragments merged over it
# and the configurator's closure of both, and nothing
# else may shape it: a merge that runs only when a
# tree is created freezes whatever the tree's history
# holds, so a fragment that gains, drops or changes
# a symbol outside the contract list below leaves an
# existing tree's configuration untouched, and a
# hand-edited .config survives the same way.  So the
# configuration is rebuilt from the fragments on
# every build, before the sentinel pass and the
# contract check judge it.  The rebuild runs in a
# scratch tree beside the build tree, with the
# creation flow's own commands, and replaces the
# tree's .config only when the result differs, so a
# build whose recipe did not change leaves the tree's
# incremental state untouched.
# ----------------------------------------------------------------
regen_config() {
    # $1 the kernel build tree; the rest are the
    # fragments of this kernel's recipe, in merge order
    local tree="$1"; shift
    local scratch="$tree.regen"
    rm -rf "$scratch"
    mkdir -p "$scratch"
    make -C "$LINUX_SRC" O="$scratch" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" tinyconfig
    "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
        -O "$scratch" "$scratch/.config" "$@"
    make -C "$LINUX_SRC" O="$scratch" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" olddefconfig
    if ! cmp -s "$scratch/.config" "$tree/.config"; then
        cp "$scratch/.config" "$tree/.config"
    fi
    rm -rf "$scratch"
}

regen_config "$BUILD" "$HERE/svc.fragment" \
    "$HERE/svc-peer.fragment" "$HERE/svc-peer1.fragment"
# the sentinel pass and the contract check run on
# every build: verify the sentinels landed in the
# regenerated configuration, re-merge once with an
# explicit KCONFIG_CONFIG if any did not, and only
# then is a still-missing sentinel a defect
for sym in CONFIG_HOTPLUG_CPU CONFIG_KEXEC CONFIG_VIRTIO_CONSOLE \
           CONFIG_VIRTIO_PCI CONFIG_TINYCPIPE CONFIG_SYSFS; do
    if ! grep -q "^$sym=y" "$BUILD/.config"; then
        KCONFIG_CONFIG="$BUILD/.config" \
        "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
            "$BUILD/.config" "$HERE/svc.fragment" \
            "$HERE/svc-peer.fragment" \
            "$HERE/svc-peer1.fragment"
        make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
             CROSS_COMPILE="$CROSS" olddefconfig
        break
    fi
done
for sym in CONFIG_HOTPLUG_CPU CONFIG_KEXEC CONFIG_VIRTIO_CONSOLE \
           CONFIG_VIRTIO_PCI CONFIG_TINYCPIPE CONFIG_SYSFS; do
    grep -q "^$sym=y" "$BUILD/.config" || {
        echo "build-peer1-image: $sym missing after config merge" >&2
        exit 1
    }
done
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" -j"$JOBS" \
     "$(basename "$KIMAGE")" modules

# init, the daemon, the resource worker: the peer
# image's own programs, unchanged
"$UCC" -nostdlib -ffreestanding -static -O2 \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer1/init" "$HERE/src/init.c"
# the daemon carries the snapshot take, whose ledger
# lock is the architecture's atomics and whose seal
# is the tree's SHA-384: as in the peer image's line
# for the same program, the atomics stay inline and
# the hash source links in
"$UCC" -nostdlib -ffreestanding -static -O2 -mno-outline-atomics \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer1/svcd" "$HERE/src/svcd.c" \
    "$ROOT/vendor-tinycc/lib/tinycsha384.c"
"$UCC" -nostdlib -ffreestanding -static -O2 -mno-outline-atomics \
    -I"$ROOT/freestanding-include" \
    -DSVCWORK_MIG_CPU=3 \
    -DSVCWORK_KERNEL_PA=$KERNEL_PA \
    -DSVCWORK_INITRD_PA=$INITRD_PA \
    -DSVCWORK_DTB_PA=$DTB_PA \
    -DSVCWORK_BLOCK_SIZE=$POOL_BLOCK \
    -o "$SVC_OUT/rootfs-peer1/svcwork" "$HERE/src/svcwork.c"

# ----------------------------------------------------------------
# the channel module: one build for this kernel, in a
# module directory of its own beside src/, verified
# against the kernel before it ships.
#
# This seat has the one kernel, so no second build
# overwrites the first here; the trap is the shared
# directory.  src/ carries the module's sources and,
# in a checkout, the recorded artifacts of builds run
# there against other kernels (the .ko itself, its
# .cmd provenance, its Module.symvers): a build run
# in src/ can find such a module in place and, where
# the recorded state lets it, compile nothing, and
# the foreign module ships in this rootfs for this
# kernel to refuse at load time.  So the module is
# built fresh from the sources in a directory of its
# own (a sibling of src/, so the module Makefile's
# header path, written relative to src/'s place in
# the tree, resolves as it does for src/), and the
# product is checked against a probe module built
# against the same tree before it is copied anywhere:
# the probe's vermagic and its
# .gnu.linkonce.this_module section size are that
# tree's own by construction, and the channel module
# must match both.  The size is the very quantity the
# kernel itself checks at load time.
# ----------------------------------------------------------------
build_channel_module() {
    # $1 the kernel build tree; $2 the module build
    # directory (this kernel's alone); $3 the rootfs
    # directory the module ships in; $4 the kernel's
    # name, for error reports
    local tree="$1" moddir="$2" dest="$3" kname="$4"
    local probedir="$moddir-probe"
    rm -rf "$moddir" "$probedir"
    mkdir -p "$moddir" "$probedir"
    cp "$HERE/src/Makefile" "$HERE/src/tinycsvc.c" \
       "$moddir/"
    make -C "$LINUX_SRC" O="$tree" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" M="$moddir" modules
    printf '#include <linux/module.h>\nMODULE_LICENSE("GPL");\n' \
        > "$probedir/probe.c"
    printf 'obj-m := probe.o\n' > "$probedir/Makefile"
    make -C "$LINUX_SRC" O="$tree" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" M="$probedir" modules
    local ko_vm probe_vm ko_sz probe_sz
    ko_vm=$(readelf -p .modinfo "$moddir/tinycsvc.ko" |
            sed -n 's/.*vermagic=//p' |
            sed 's/[[:space:]]*$//')
    probe_vm=$(readelf -p .modinfo "$probedir/probe.ko" |
               sed -n 's/.*vermagic=//p' |
               sed 's/[[:space:]]*$//')
    ko_sz=$(readelf -SW "$moddir/tinycsvc.ko" |
            awk '{ for (i = 1; i <= NF; i++)
                     if ($i == ".gnu.linkonce.this_module")
                       print $(i + 4) }')
    probe_sz=$(readelf -SW "$probedir/probe.ko" |
               awk '{ for (i = 1; i <= NF; i++)
                     if ($i == ".gnu.linkonce.this_module")
                       print $(i + 4) }')
    if [ -z "$ko_vm" ] || [ -z "$probe_vm" ] ||
       [ -z "$ko_sz" ] || [ -z "$probe_sz" ] ||
       [ "$ko_vm" != "$probe_vm" ] ||
       [ "$ko_sz" != "$probe_sz" ]; then
        echo "build-peer1-image: the channel module" \
             "for the $kname kernel does not match" \
             "that kernel (vermagic '$ko_vm' against" \
             "the tree's own '$probe_vm', struct" \
             "module size $ko_sz against $probe_sz)" >&2
        exit 1
    fi
    cp "$moddir/tinycsvc.ko" "$dest/"
}

# the channel module, against this kernel build (its
# probe arms the pipe in this seat: the device tree
# names the pipe's lines)
build_channel_module "$BUILD" "$HERE/mod-peer1" \
    "$SVC_OUT/rootfs-peer1" "peer1"

# device tree and initramfs, settled by the same
# measure-and-pad construction as build-peer-image.sh
build_initrd() { # $1 = list file, $2 = out gz
    # timestamps pinned, as in build-peer-image.sh:
    # the measured size must be a function of the
    # content alone (measured: unpinned stamps move the
    # compressed size between identical builds)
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
        echo "dir /sys 755 0 0"
        echo "file /init $SVC_OUT/rootfs-peer1/init 755 0 0"
        echo "file /svcd $SVC_OUT/rootfs-peer1/svcd 755 0 0"
        echo "file /svcwork $SVC_OUT/rootfs-peer1/svcwork 755 0 0"
        echo "file /tinycsvc.ko $SVC_OUT/rootfs-peer1/tinycsvc.ko 644 0 0"
        echo "file /peer $HERE/peer-marker 644 0 0"
        if [ "$2" = 1 ]; then
            echo "file /kernel $BUILD/$KIMAGE 644 0 0"
            echo "file /initrd.img $SVC_OUT/initrd-peer1-pass1.cpio.gz 644 0 0"
            echo "file /svc.dtb $SVC_OUT/svc-peer1.dtb 644 0 0"
        fi
    } > "$1"
}
echo "tinyc service image, peer seat" > "$HERE/peer-marker"

write_list "$SVC_OUT/rootfs-peer1/list1" 0
build_initrd "$SVC_OUT/rootfs-peer1/list1" \
             "$SVC_OUT/initrd-peer1-pass1.cpio.gz"

ISTART=$((INITRD_PA))
# the initramfs carries the tree: a self-reference.
# Iterating it to a byte-exact fixed point is not
# guaranteed to terminate - the gzip size of the archive
# wobbles by a byte with the very value being solved for
# (measured on the peer tree's content: a 2-cycle,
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
    "$HERE/svc-peer1.dts.in" > "$SVC_OUT/svc-peer1.dts"
"$DTC" -I dts -O dtb -o "$SVC_OUT/svc-peer1.dtb" \
    "$SVC_OUT/svc-peer1.dts" 2>/dev/null
touch -d @0 "$SVC_OUT/svc-peer1.dtb"
write_list "$SVC_OUT/rootfs-peer1/list2" 1
build_initrd "$SVC_OUT/rootfs-peer1/list2" \
             "$SVC_OUT/initrd-peer1.cpio.gz"
RAW=$(stat -c %s "$SVC_OUT/initrd-peer1.cpio.gz")
PADDED=$(( (RAW / 4096 + 2) * 4096 ))
IEND=$((ISTART + PADDED))
sed -e "s/@INITRD_ADDR@/$ISTART/" \
    -e "s/@INITRD_END@/$IEND/" \
    "$HERE/svc-peer1.dts.in" > "$SVC_OUT/svc-peer1.dts"
"$DTC" -I dts -O dtb -o "$SVC_OUT/svc-peer1.dtb" \
    "$SVC_OUT/svc-peer1.dts" 2>/dev/null
touch -d @0 "$SVC_OUT/svc-peer1.dtb"
build_initrd "$SVC_OUT/rootfs-peer1/list2" \
             "$SVC_OUT/initrd-peer1.cpio.gz"
RAW=$(stat -c %s "$SVC_OUT/initrd-peer1.cpio.gz")
if [ "$RAW" -gt "$PADDED" ]; then
    echo "build-peer1-image: initrd grew past its padded size ($RAW > $PADDED)" >&2
    exit 1
fi
truncate -s "$PADDED" "$SVC_OUT/initrd-peer1.cpio.gz"

# pack: header, then 4096-aligned kernel / initrd / dtb,
# the same container as the peer image
python3 - "$BUILD/$KIMAGE" "$SVC_OUT/initrd-peer1.cpio.gz" \
        "$SVC_OUT/svc-peer1.dtb" \
        "$SVC_OUT/service-aarch64-peer1-none.img" <<'EOF'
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
print(f"service-aarch64-peer1-none.img: total {len(img)} bytes "
      f"(kernel {len(kernel)}, initrd {len(initrd)}, "
      f"dtb {len(dtb)})")
EOF

# the partition plan, packed from the same constants;
# the flags word carries the co-kernel bit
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
python3 - "$SVC_OUT/peerplan-peer1.bin" <<EOF
import struct

plan = struct.pack(
    "<II12Q7I4x5Q",
    0x31505054, 2,
    $PAYLOAD_PA, $KERNEL_PA, $INITRD_PA, $DTB_PA, $DESC_PA,
    $WINDOW_PA, $LEDGER_PA, $LEDGER_SIZE,
    $POOL_PA, $POOL_SIZE, $POOL_BLOCK,
    $SVC_BOOT_MPIDR,
    $FLAT_CPU_MASK, $SVC_CPU_MASK, $MIG_CPU,
    $BELL_TO_SVC, $BELL_TO_FLAT, $RSRC_TO_FLAT, $PLAN_FLAGS,
    $SVC_MEM_BASE, $SVC_MEM_SIZE,
    $FLAT_MEM_BASE, $FLAT_MEM_SIZE,
    $KERNEL_MEM_SIZE)
assert len(plan) == 176, len(plan)
with open("$SVC_OUT/peerplan-peer1.bin", "wb") as f:
    f.write(plan)
print(f"peerplan-peer1.bin: {len(plan)} bytes")
EOF
