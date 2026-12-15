#!/usr/bin/env bash
# build-peer-image.sh - build the aarch64 service image
# for the peer seat: the minimal service kernel, channel
# module, init and daemon, plus the resource worker, the
# peer device tree, the boot parts the service restarts
# itself from, and the partition plan the entry stub
# partitions by.
#
# The partition constants below are the one source every
# consumer reads: the device tree is substituted from them,
# svcwork is compiled with them, and peerplan.bin is packed
# from them.  The stub and the flat library carry no
# partition of their own - they read the plan and the
# descriptor it produces.
#
# Usage: build-peer-image.sh
# Environment overrides: LINUX_SRC, SVC_OUT.
set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"
if [ ! -d "$LINUX_SRC" ]; then
    echo "build-peer-image: kernel source tree not found: $LINUX_SRC" >&2
    echo "build-peer-image: set LINUX_SRC to an unpacked Linux 6.6.58 tree" >&2
    exit 1
fi
SVC_OUT="${SVC_OUT:-$HOME/workspace/envs/linux-svc/out}"
DTC="${DTC:-$HOME/workspace/envs/dtc/usr/bin/dtc}"
[ -x "$DTC" ] || DTC=dtc
BUILD="$HOME/workspace/envs/linux-svc/build-aarch64-peer"
JOBS="${JOBS:-3}"

# The two kernels of the two-stage start are built in two
# build trees, and the hibernation machinery will only
# restore an image whose recorded UTS_VERSION matches the
# restoring kernel's (the arm64 header invariant is the
# version string alone).  Left to themselves the two
# trees stamp different build numbers and dates into it,
# and every restore is refused as foreign.  Pin both
# inputs so the two kernels carry the same version
# string; the pair is checked against each other after
# the builds, below.
export KBUILD_BUILD_VERSION=1
export KBUILD_BUILD_TIMESTAMP="tinyc service image"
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

# ----------------------------------------------------------------
# the kernel configurations are regenerated from the
# fragment set on every build.  A configuration is a
# pure function of the tinyconfig base, the fragments
# merged over it and the configurator's closure of
# both, and nothing else may shape it: a merge that
# runs only when a tree is created freezes whatever
# the tree's history holds, so a fragment that gains,
# drops or changes a symbol outside the contract
# lists below leaves an existing tree's configuration
# untouched, and a hand-edited .config survives the
# same way.  So the configuration is rebuilt from the
# fragments on every build, before the sentinel pass
# and the contract check judge it.  The rebuild runs
# in a scratch tree beside the build tree, with the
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
    "$HERE/svc-peer.fragment"
# the sentinel pass runs on every build, over the
# regenerated configuration: merge_config.sh can
# silently drop the fragments when the base .config
# path and the -O directory interact badly; verify
# the sentinels actually landed and redo the merge
# with an explicit KCONFIG_CONFIG if any did not.
for sym in CONFIG_HOTPLUG_CPU CONFIG_KEXEC CONFIG_VIRTIO_CONSOLE \
           CONFIG_VIRTIO_BLK CONFIG_VIRTIO_NET \
           CONFIG_VIRTIO_PCI CONFIG_VIRTIO_MMIO \
           CONFIG_EFI_PARTITION CONFIG_SYSFS \
           CONFIG_HIBERNATION CONFIG_HIBERNATION_SNAPSHOT_DEV; do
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
# the peer seat's kernel contract, verified on every
# build, not just the first: the block driver the
# service reaches the assigned disks through (without
# it a stale config from an older script vintage
# silently ships a kernel that cannot see the disks it
# serves) and the hibernation pair the snapshot
# capability stands on (svc.fragment), on the same
# list for the same reason.  The pass above re-merges
# the fragments first, so a symbol still missing here
# is a defect in the fragment set, not staleness.
for sym in CONFIG_HOTPLUG_CPU CONFIG_KEXEC CONFIG_VIRTIO_CONSOLE \
           CONFIG_VIRTIO_BLK CONFIG_VIRTIO_NET \
           CONFIG_VIRTIO_PCI CONFIG_VIRTIO_MMIO \
           CONFIG_EFI_PARTITION CONFIG_SYSFS \
           CONFIG_HIBERNATION CONFIG_HIBERNATION_SNAPSHOT_DEV; do
    grep -q "^$sym=y" "$BUILD/.config" || {
        echo "build-peer-image: $sym missing in .config" >&2
        exit 1
    }
done
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" -j"$JOBS" \
     "$(basename "$KIMAGE")" modules

# init, the daemon, the resource worker: raw-syscall static
# programs
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer/init" "$HERE/src/init.c"
# the daemon carries the snapshot take, whose ledger lock
# is the architecture's atomics (svcwork's line below has
# carried -mno-outline-atomics for its own since it landed)
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
    -mno-outline-atomics \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer/svcd" "$HERE/src/svcd.c" \
    "$ROOT/vendor-tinycc/lib/tinycsha384.c"
# the aarch64 seat's assistant is ccacd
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

# ----------------------------------------------------------------
# the channel module: one build per kernel, each in a
# module directory of its own beside src/, and each
# verified against its kernel before it ships.
#
# The two kernels' configurations diverge in fields
# struct module carries the moment a fragment change
# lands on one side only - KALLSYMS, set in the full
# kernel's fragment set and not the first stage's on
# the x86_64 seat, is the measured case - and a module
# compiled against one kernel is refused by the other
# at load time over the struct's size alone.  A module
# directory shared by the two builds defeats the
# per-kernel builds the call sites intend: the second
# build finds the first build's artifacts in place
# (the .ko, its recorded provenance, its
# Module.symvers) and compiles nothing, and the one
# module lands in both rootfs.  So each kernel's
# module is built fresh from the sources in a
# directory of its own (a sibling of src/, so the
# module Makefile's header path, written relative to
# src/'s place in the tree, resolves as it does for
# src/), and the product is checked against a probe
# module built against the same tree before it is
# copied anywhere: the probe's vermagic and its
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
        echo "build-peer-image: the channel module" \
             "for the $kname kernel does not match" \
             "that kernel (vermagic '$ko_vm' against" \
             "the tree's own '$probe_vm', struct" \
             "module size $ko_sz against $probe_sz)" >&2
        exit 1
    fi
    cp "$moddir/tinycsvc.ko" "$dest/"
}

# ----------------------------------------------------------------
# the first boot stage: its own minimal kernel
# (svc-stage1.fragment), its own build of the channel
# module against that kernel, and its one program.  The
# stage the stub boots is this one; the full kernel above
# is what it hands over to (or restores).
# ----------------------------------------------------------------
SBUILD="$HOME/workspace/envs/linux-svc/build-aarch64-stage1"
mkdir -p "$SBUILD" "$SVC_OUT/rootfs-stage1"
regen_config "$SBUILD" "$HERE/svc-stage1.fragment"
# the same sentinel pass as the full kernel above,
# for the stage-1 config: verify the sentinels
# landed in the regenerated configuration, re-merge
# once if any did not, and only then is a
# still-missing sentinel a defect
for sym in CONFIG_HIBERNATION CONFIG_HIBERNATION_SNAPSHOT_DEV \
           CONFIG_KEXEC_FILE CONFIG_BLK_DEV_NVME \
           CONFIG_VIRTIO_BLK CONFIG_VIRTIO_CONSOLE \
           CONFIG_MODULES CONFIG_DEVTMPFS; do
    if ! grep -q "^$sym=y" "$SBUILD/.config"; then
        KCONFIG_CONFIG="$SBUILD/.config" \
        "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
            "$SBUILD/.config" "$HERE/svc-stage1.fragment"
        make -C "$LINUX_SRC" O="$SBUILD" ARCH=$KARCH \
             CROSS_COMPILE="$CROSS" olddefconfig
        break
    fi
done
for sym in CONFIG_HIBERNATION CONFIG_HIBERNATION_SNAPSHOT_DEV \
           CONFIG_KEXEC_FILE CONFIG_BLK_DEV_NVME \
           CONFIG_VIRTIO_BLK CONFIG_VIRTIO_CONSOLE \
           CONFIG_MODULES CONFIG_DEVTMPFS; do
    grep -q "^$sym=y" "$SBUILD/.config" || {
        echo "build-peer-image: stage-1 $sym missing in .config" >&2
        exit 1
    }
done
make -C "$LINUX_SRC" O="$SBUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" -j"$JOBS" \
     "$(basename "$KIMAGE")" modules
# the channel module, against the stage-1 kernel (the full
# kernel's own build of it follows below and lands in the
# full rootfs, as before)
build_channel_module "$SBUILD" "$HERE/mod-stage1" \
    "$SVC_OUT/rootfs-stage1" "first-stage"
# the stage's one program; its kexec boot arguments are the
# service's own, extracted above from the device tree
# template for svcwork - one source, never duplicated
"$UCC" -nostdlib -ffreestanding -fno-stack-protector -static -O2 \
    -mno-outline-atomics \
    -I"$ROOT/freestanding-include" \
    "-DSNAPSTAGE_BOOTARGS=\"$BOOTARGS\"" \
    -o "$SVC_OUT/rootfs-stage1/snapstage" \
    "$HERE/src/snapstage.c" \
    "$ROOT/vendor-tinycc/lib/tinycsha384.c"

# the channel module, against this kernel build
build_channel_module "$BUILD" "$HERE/mod-peer" \
    "$SVC_OUT/rootfs-peer" "full"

# the two kernels must carry the same UTS_VERSION, or
# the hibernation restore refuses the full kernel's
# images as foreign (see the pinning note at the top)
UTS_FULL=$(grep '^#define UTS_VERSION' \
    "$BUILD/include/generated/utsversion.h")
UTS_S1=$(grep '^#define UTS_VERSION' \
    "$SBUILD/include/generated/utsversion.h")
if [ "$UTS_FULL" != "$UTS_S1" ]; then
    echo "build-peer-image: kernel version strings differ" \
         "($UTS_FULL vs $UTS_S1): a snapshot taken by the" \
         "full kernel would be refused by the first" \
         "stage's restore" >&2
    exit 1
fi

# ----------------------------------------------------------------
# device tree and initramfs, in two stages.
#
# Each stage's initramfs comes in two forms: a core (the
# stage's own programs, no boot parts) and a final (the
# core plus the parts the stage hands control to, plus
# the image identity file).  The stage-1 handover is the
# primary boot path - every boot takes it - so the boot
# archive the stub places carries the full stage's
# FINAL: the full kernel booted by the handover holds
# the restart payload and the identity, exactly what the
# stub's one-stage boot used to hand it directly.  The
# full stage's final in turn carries the stage-1
# RESTART archive: the stage-1 kernel plus an archive
# whose continuation is the full stage's CORE, so a
# service restarted by the resource worker runs the
# core rootfs and holds no boot parts - exactly as the
# pre-two-stage image's restarted kernel held none (what
# it carried as /initrd.img was the pass-1 core too).
# No archive contains itself or the other's boot
# archive, so no size here is a fixed point; the sizes
# are measured and padded, never solved.
# ----------------------------------------------------------------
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
build_initrd_s1() { # $1 = list file, $2 = out gz
    "$SBUILD/usr/gen_init_cpio" -t 0 "$1" > "$2.cpio"
    gzip -9 -n -c "$2.cpio" > "$2"
}
write_list_full() { # $1 = list file, $2 = final (0/1)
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
            echo "file /kernel $SBUILD/$KIMAGE 644 0 0"
            echo "file /initrd.img $SVC_OUT/initrd-stage1.cpio.gz 644 0 0"
            echo "file /svc.dtb $SVC_OUT/svc-peer.dtb 644 0 0"
            echo "file /svcimageid $SVC_OUT/svcimageid 644 0 0"
        fi
    } > "$1"
}
write_list_stage1() { # $1 = list file, $2 = continuation
                      # initrd (empty for the core)
    {
        echo "dir /dev 755 0 0"
        echo "nod /dev/console 600 0 0 c 5 1"
        echo "nod /dev/null 666 0 0 c 1 3"
        echo "file /init $SVC_OUT/rootfs-stage1/snapstage 755 0 0"
        echo "file /tinycsvc.ko $SVC_OUT/rootfs-stage1/tinycsvc.ko 644 0 0"
        if [ -n "$2" ]; then
            echo "file /kernel $BUILD/$KIMAGE 644 0 0"
            echo "file /initrd.img $2 644 0 0"
            echo "file /svcimageid $SVC_OUT/svcimageid 644 0 0"
        fi
    } > "$1"
}
echo "${PEER_MARKER_TEXT:-tinyc service image, peer seat}" \
    > "$HERE/peer-marker"

# the cores
write_list_full "$SVC_OUT/rootfs-peer/list1" 0
build_initrd "$SVC_OUT/rootfs-peer/list1" \
             "$SVC_OUT/initrd-peer-pass1.cpio.gz"
write_list_stage1 "$SVC_OUT/rootfs-stage1/list1" ""
build_initrd_s1 "$SVC_OUT/rootfs-stage1/list1" \
             "$SVC_OUT/initrd-stage1-pass1.cpio.gz"

# the image identity: one digest over everything a boot
# of this unit runs - both kernels and both cores.  The
# finals are deterministic functions of these inputs and
# the identity itself, so the identity names the whole
# unit.  Every stage carries it as /svcimageid; the
# snapshot header records it, and a restore is refused
# when the running unit's identity differs from the
# snapshot's.
python3 - "$BUILD/$KIMAGE" "$SBUILD/$KIMAGE" \
        "$SVC_OUT/initrd-peer-pass1.cpio.gz" \
        "$SVC_OUT/initrd-stage1-pass1.cpio.gz" \
        "$SVC_OUT/svcimageid" <<'EOF'
import hashlib, sys
h = hashlib.sha384()
for p in sys.argv[1:5]:
    with open(p, "rb") as f:
        h.update(f.read())
with open(sys.argv[5], "wb") as f:
    f.write(h.digest())
print(f"svcimageid: {h.hexdigest()}")
EOF

# the stage-1 restart archive: the stage-1 programs
# plus the full kernel with the full CORE as its initrd
# (what the full stage's final carries for the resource
# worker's kexec)
write_list_stage1 "$SVC_OUT/rootfs-stage1/list2" \
    "$SVC_OUT/initrd-peer-pass1.cpio.gz"
build_initrd_s1 "$SVC_OUT/rootfs-stage1/list2" \
             "$SVC_OUT/initrd-stage1.cpio.gz"

# the full stage's final and the stage-1 boot archive
# settle together with the device tree: the tree names
# the boot archive's span, the full final carries the
# tree, and the boot archive carries the full final.
# The tree's size does not depend on the span it names,
# so two passes settle every size: the second pass's
# padded span must equal the first's, and is checked.
PADDED1=0
for pass in 1 2; do
    ISTART=$((INITRD_PA))
    IEND=$((ISTART + PADDED1))
    sed -e "s/@INITRD_ADDR@/$ISTART/" \
        -e "s/@INITRD_END@/$IEND/" \
        "$HERE/svc-peer.dts.in" > "$SVC_OUT/svc-peer.dts"
    "$DTC" -I dts -O dtb -o "$SVC_OUT/svc-peer.dtb" \
        "$SVC_OUT/svc-peer.dts" 2>/dev/null
    touch -d @0 "$SVC_OUT/svc-peer.dtb"

    write_list_full "$SVC_OUT/rootfs-peer/list2" 1
    build_initrd "$SVC_OUT/rootfs-peer/list2" \
                 "$SVC_OUT/initrd-peer.cpio.gz"
    RAW=$(stat -c %s "$SVC_OUT/initrd-peer.cpio.gz")
    PADDEDF=$(( (RAW / 4096 + 2) * 4096 ))
    truncate -s "$PADDEDF" "$SVC_OUT/initrd-peer.cpio.gz"

    write_list_stage1 "$SVC_OUT/rootfs-stage1/list3" \
        "$SVC_OUT/initrd-peer.cpio.gz"
    build_initrd_s1 "$SVC_OUT/rootfs-stage1/list3" \
                 "$SVC_OUT/initrd-stage1-boot.cpio.gz"
    RAW=$(stat -c %s "$SVC_OUT/initrd-stage1-boot.cpio.gz")
    NEW1=$(( (RAW / 4096 + 2) * 4096 ))
    if [ "$pass" = 2 ] && [ "$NEW1" != "$PADDED1" ]; then
        echo "build-peer-image: stage-1 boot archive size" \
             "did not settle ($PADDED1 -> $NEW1)" >&2
        exit 1
    fi
    PADDED1=$NEW1
done
truncate -s "$PADDED1" "$SVC_OUT/initrd-stage1-boot.cpio.gz"

# pack: header, then 4096-aligned kernel / initrd / dtb,
# in the TSVI container.  The parts are the FIRST stage's:
# its kernel, its boot initramfs, and the tree that names
# its span - the stub boots the first stage, and every
# later transition is the stages' own kexec work.
python3 - "$SBUILD/$KIMAGE" "$SVC_OUT/initrd-stage1-boot.cpio.gz" \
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
# The kernel the stub places is the first stage's, so the
# footprint is the first stage's build's.
KERNEL_MEM_SIZE=$(python3 - "$SBUILD/System.map" <<'PYEOF'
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
