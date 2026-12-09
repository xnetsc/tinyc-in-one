#!/bin/sh
# build-boot.sh - assemble the fixed boot item and the test
# root/data images for the measured boot chain's acceptance
# run (round 159).
#
# Inputs (environment):
#   KERNEL_BUILD  kernel build tree (bzImage + modules); the
#                 tree the boot item's kernel.fragment was
#                 configured into.
#   WORK          output directory (default: ./build-out)
#
# Outputs in $WORK:
#   bzImage          the fixed kernel (copied)
#   ramfs-base.cpio  the ramfs before manifest injection:
#                    /init (the checker), /modules with the
#                    dm pair and sev-guest from the kernel
#                    build
#   rootfs/          the test root staging directory (agent,
#                    config, a root-side module, a fake init,
#                    an excluded log directory)
#   root.img         ext4 image built from rootfs/
#   data.img         ext4 data image (a marker file)
# The manifest generation and injection are NOT done here:
# they are the shipped tool's work, driven by
# run-acceptance.sh through the package compiler, so the
# acceptance run exercises the tool the way a user would.
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
: "${KERNEL_BUILD:?set KERNEL_BUILD to the kernel build tree}"
WORK=${WORK:-$HERE/build-out}
mkdir -p "$WORK"

CC=${CC:-gcc}

# --- static guest programs ---------------------------------
# -iquote, not -I: the checker includes "tinycsha384.h" by
# quote, and the freestanding <stdint.h> in that directory
# must not shadow the hosted C library's own headers (with
# glibc >= 2.36 the shadowing breaks <stdlib.h>). Same fix
# as cc-boot/build-boot.sh.
$CC -static -O2 -Wall -o "$WORK/checker" \
    "$HERE/checker.c" "$ROOT/vendor-tinycc/lib/tinycsha384.c" \
    -iquote "$ROOT/freestanding-include"
$CC -static -O2 -Wall -o "$WORK/agent-test" \
    "$HERE/agent-test.c" "$HERE/sev-guest-client.c"
$CC -static -O2 -Wall -o "$WORK/fake-init" "$HERE/fake-init.c"

# --- the out-of-tree test module ----------------------------
make -C "$KERNEL_BUILD" M="$HERE/testmod" modules >/dev/null
cp "$HERE/testmod/hello.ko" "$WORK/hello.ko"
# the module build leaves its products in the source dir;
# the copy in $WORK is the one that ships, so clean up
make -C "$KERNEL_BUILD" M="$HERE/testmod" clean >/dev/null

# --- ramfs base ----------------------------------------------
# Assembled with the kernel tree's own gen_init_cpio (fixed
# timestamp), so device nodes and modes are exact; the
# tool's inject step repacks it again with the manifest
# inside, deterministically.
{
    echo "dir /dev 755 0 0"
    echo "dir /proc 755 0 0"
    echo "dir /sys 755 0 0"
    echo "dir /modules 755 0 0"
    echo "nod /dev/console 600 0 0 c 5 1"
    echo "nod /dev/null 666 0 0 c 1 3"
    echo "file /init $WORK/checker 755 0 0"
    echo "file /modules/dm-mod.ko $KERNEL_BUILD/drivers/md/dm-mod.ko 644 0 0"
    echo "file /modules/dm-crypt.ko $KERNEL_BUILD/drivers/md/dm-crypt.ko 644 0 0"
    echo "file /modules/sev-guest.ko $KERNEL_BUILD/drivers/virt/coco/sev-guest/sev-guest.ko 644 0 0"
} > "$WORK/ramfs-base.spec"
"$KERNEL_BUILD/usr/gen_init_cpio" -t 0 "$WORK/ramfs-base.spec" \
    > "$WORK/ramfs-base.cpio"

# --- the fixed kernel -----------------------------------------
cp "$KERNEL_BUILD/arch/x86/boot/bzImage" "$WORK/bzImage"

# --- test root staging -----------------------------------------
RS=$WORK/rootfs
rm -rf "$RS"
mkdir -p "$RS/etc" "$RS/modules" "$RS/var/log" "$RS/bin"
cp "$WORK/agent-test" "$RS/agent"
cp "$WORK/fake-init"  "$RS/init"
cp "$WORK/hello.ko"   "$RS/modules/hello.ko"
printf 'agent-mode=test\nderive=root-vcek-measurement\n' \
    > "$RS/etc/agent.conf"
printf 'log line that may change at runtime\n' \
    > "$RS/var/log/agent.log"
# a file outside every manifest entry would be inert; the
# excluded directory is the named runtime-variable area
mke2fs -q -t ext4 -d "$RS" -F "$WORK/root.img" 16M

# --- data image --------------------------------------------------
DS=$WORK/datafs
rm -rf "$DS"
mkdir -p "$DS"
printf 'data volume marker\n' > "$DS/data.txt"
mke2fs -q -t ext4 -d "$DS" -F "$WORK/data.img" 8M

echo "build-boot: boot item assembled in $WORK"
