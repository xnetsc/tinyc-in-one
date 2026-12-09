#!/bin/bash
# Build the round-153 guest assets into a persistent directory:
# a minimal arm64 Linux kernel (tinyconfig + the named
# fragment), a static raw-syscall init, the initramfs cpio and
# the guest DTB.  Nothing here is part of the shipped library;
# the kernel is a third-party image the VMM payload boots, and
# it lives outside the repository (default
# ~/workspace/envs/linux-vmm) because a kernel tree does not
# belong in this repo.
#
# Layout produced in $VMM_LINUX_ASSETS:
#   Image            the guest kernel
#   initramfs.cpio   uncompressed newc initramfs with /init
#   vmm.dtb          the guest device tree
#   linux-6.6.58/    the kernel tree (kept for rebuilds)
set -eu
cd "$(dirname "$0")"
HERE=$PWD
ASSETS=${VMM_LINUX_ASSETS:-$HOME/workspace/envs/linux-vmm}
KVER=linux-6.6.58
SRC=$ASSETS/$KVER
TC=$HOME/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-
export ARCH=arm64
export CROSS_COMPILE=$TC

mkdir -p "$ASSETS"
if [ ! -d "$SRC" ]; then
    if [ ! -f "$ASSETS/$KVER.tar.xz" ]; then
        curl -sL -o "$ASSETS/$KVER.tar.xz" \
            "https://cdn.kernel.org/pub/linux/kernel/v6.x/$KVER.tar.xz"
    fi
    tar -C "$ASSETS" -xf "$ASSETS/$KVER.tar.xz"
fi

# kernel configuration: tinyconfig plus the fragment, checked
# symbol by symbol so a silently dropped driver is a build
# failure here, not a boot failure later
if [ ! -f "$SRC/.config" ]; then
    make -C "$SRC" tinyconfig >/dev/null
    "$SRC/scripts/kconfig/merge_config.sh" -m -O "$SRC" \
        "$SRC/.config" "$HERE/vmm.fragment" >/dev/null
    make -C "$SRC" olddefconfig >/dev/null
fi
for sym in CONFIG_PRINTK CONFIG_TTY CONFIG_SERIAL_AMBA_PL011 \
           CONFIG_SERIAL_AMBA_PL011_CONSOLE CONFIG_BLK_DEV_INITRD \
           CONFIG_BINFMT_ELF CONFIG_ARM_GIC CONFIG_ARM_ARCH_TIMER \
           CONFIG_ARM_PSCI_FW; do
    grep -q "^$sym=y" "$SRC/.config" \
        || { echo "build_guest: $sym not =y after config merge" >&2; exit 1; }
done
# CONFIG_SMP is forced on by the arm64 architecture config;
# the guest stays single-vCPU because the device tree
# describes exactly one cpu node.

make -C "$SRC" -j"$(nproc)" Image
cp "$SRC/arch/arm64/boot/Image" "$ASSETS/Image"

# the guest init: a static, libc-free program on raw syscalls
# (-fno-builtin keeps the compiler from turning the program's
# own byte loops into calls to a libc it does not have)
${TC}gcc -O2 -fno-builtin -static -nostdlib -Wl,-e,_start \
    -o "$ASSETS/init" "$HERE/init.c"

# the initramfs, packed with the kernel's own gen_init_cpio
cat > "$ASSETS/initramfs.list" <<EOF
dir /dev 0755 0 0
nod /dev/console 0600 0 0 c 5 1
nod /dev/null 0666 0 0 c 1 3
file /init $ASSETS/init 0755 0 0
EOF
"$SRC/usr/gen_init_cpio" "$ASSETS/initramfs.list" > "$ASSETS/initramfs.cpio"

# the DTB: the initrd end depends on the cpio just packed
INITRD_END=$(printf '0x%x' $((0x50000000 + $(stat -c %s "$ASSETS/initramfs.cpio"))))
sed "s/@INITRD_END@/$INITRD_END/" "$HERE/vmm.dts.in" > "$ASSETS/vmm.dts"
dtc -I dts -O dtb -o "$ASSETS/vmm.dtb" "$ASSETS/vmm.dts" 2>/dev/null

echo "guest assets in $ASSETS:"
ls -la "$ASSETS/Image" "$ASSETS/initramfs.cpio" "$ASSETS/vmm.dtb"
