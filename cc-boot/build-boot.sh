#!/bin/sh
# build-boot.sh - assemble the fixed boot item and the test
# root/data images for the unified confidential-computing
# flow (round 192), for one architecture.  This is the
# round-159 build (sev-boot/build-boot.sh) generalised: the
# boot item's composition is the same on every technology -
# the fixed kernel, a ramfs whose /init is the one checker
# (cc-boot/checker.c), the manifest slot, and the modules
# the manifest will name - and only the architecture's
# pieces (compiler, kernel image form, seam module) differ,
# arriving as inputs.
#
# Image composition (round-192 supplement, user-settled
# 2026-12-07): the kernel carries the base device surface
# built in (virtio transports, block/network/console, a
# minimal IP stack, the namespaces a container runtime
# needs - see the kernel-*.fragment files); drivers beyond
# the base stay manifest-listed modules.  The container
# runtime (cc-boot/ccrun.c) is part of the image, placed in
# the verified root as /ccrun.  The business workload is
# not part of the image: it arrives as a container image
# file on the root, named by a "container" manifest line,
# verified by the checker, and started by the agent
# through the runtime only after verification.
#
# Inputs (environment):
#   KERNEL_BUILD  kernel build tree (the tree the boot
#                 item's kernel was built in: gen_init_cpio,
#                 module builds)
#   KERNEL_IMAGE  the fixed kernel's image file (bzImage on
#                 x86_64, Image on arm64/riscv64)
#   GUEST_CC      compiler for the static guest programs
#                 (checker, agent, fake init)
#   AGENT_CLIENT  the agent's measurement-context seam
#                 implementation: one of ccflow-client-sev.c,
#                 ccflow-client-dev.c, ccflow-client-tdx.c
#   SEAM_SRC      the seam module's source (ccflow-rsi.c /
#                 ccflow-cove.c), or empty: no seam module
#                 in this architecture's ramfs
#   SEAM_NAME     the seam module's file name in /modules
#   ARCH_FLAGS    extra flags for kernel module builds
#                 (ARCH=... CROSS_COMPILE=... as words)
#   ROOTFS_SIZE   root image size for mke2fs (default 16M)
#   WORK          output directory (default: ./build-out)
#
# Outputs in $WORK:
#   kernel           the fixed kernel (copied)
#   ramfs-base.cpio  the ramfs before manifest injection
#   rootfs/          the test root staging directory
#   root.img         ext4 image built from rootfs/
#   data.img         ext4 data image (a marker file)
# The manifest generation and injection are NOT done here:
# they are the shipped tool's work, driven by the run
# scripts through the package compiler, so the acceptance
# runs exercise the tool the way a user would.
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
: "${KERNEL_BUILD:?set KERNEL_BUILD to the kernel build tree}"
: "${KERNEL_IMAGE:?set KERNEL_IMAGE to the kernel image file}"
: "${GUEST_CC:?set GUEST_CC to the guest compiler}"
: "${AGENT_CLIENT:?set AGENT_CLIENT to the seam client source}"
WORK=${WORK:-$HERE/build-out}
mkdir -p "$WORK"
ROOTFS_SIZE=${ROOTFS_SIZE:-16M}

# --- static guest programs ---------------------------------
# -iquote, not -I: the checker includes "tinycsha384.h" by
# quote, and the freestanding <stdint.h> in that directory
# must not shadow the hosted C library's own headers (with
# glibc >= 2.36 the shadowing breaks <stdlib.h>).
$GUEST_CC -static -O2 -Wall -o "$WORK/checker" \
    "$HERE/checker.c" "$ROOT/vendor-tinycc/lib/tinycsha384.c" \
    -iquote "$ROOT/freestanding-include"
$GUEST_CC -static -O2 -Wall -o "$WORK/agent" \
    "$HERE/agent.c" "$AGENT_CLIENT" \
    ${AGENT_CLIENT_EXTRA:-} -I"$HERE"
$GUEST_CC -static -O2 -Wall -o "$WORK/fake-init" "$HERE/fake-init.c"
# the container runtime of the boot image (round-192
# supplement): it ships in the verified root, next to the
# agent, and the agent invokes it by the fixed name /ccrun
$GUEST_CC -static -O2 -Wall -o "$WORK/ccrun" "$HERE/ccrun.c"
# the acceptance runs' test business program: it is NOT
# part of the boot image - it is packed into the test
# container image below and reaches the guest inside it
$GUEST_CC -static -O2 -Wall -o "$WORK/biz" "$HERE/testbiz/biz.c"

# --- modules ------------------------------------------------
# the out-of-tree test module (loaded by the checker from a
# verified root path)
make -C "$KERNEL_BUILD" M="$HERE/testmod" ${ARCH_FLAGS:-} \
    modules >/dev/null
cp "$HERE/testmod/hello.ko" "$WORK/hello.ko"
make -C "$KERNEL_BUILD" M="$HERE/testmod" ${ARCH_FLAGS:-} \
    clean >/dev/null

# the seam module, when this architecture has one
SEAM_LINE=""
if [ -n "${SEAM_SRC:-}" ]; then
    SEAMDIR="$WORK/seammod"
    mkdir -p "$SEAMDIR"
    cp "$SEAM_SRC" "$SEAMDIR/"
    SEAM_OBJ=$(basename "$SEAM_SRC" .c)
    printf 'obj-m += %s.o\n' "$SEAM_OBJ" > "$SEAMDIR/Makefile"
    make -C "$KERNEL_BUILD" M="$SEAMDIR" ${ARCH_FLAGS:-} \
        modules >/dev/null
    cp "$SEAMDIR/$SEAM_OBJ.ko" "$WORK/$SEAM_NAME"
    SEAM_LINE="file /modules/$SEAM_NAME $WORK/$SEAM_NAME 644 0 0"
fi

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
    [ -n "$SEAM_LINE" ] && echo "$SEAM_LINE"
    true
} > "$WORK/ramfs-base.spec"
"$KERNEL_BUILD/usr/gen_init_cpio" -t 0 "$WORK/ramfs-base.spec" \
    > "$WORK/ramfs-base.cpio"

# --- the fixed kernel ----------------------------------------
cp "$KERNEL_IMAGE" "$WORK/kernel"

# --- test root staging ---------------------------------------
RS=$WORK/rootfs
rm -rf "$RS"
mkdir -p "$RS/etc" "$RS/modules" "$RS/var/log" "$RS/bin" "$RS/ctr" \
         "$RS/dev"
cp "$WORK/agent"     "$RS/agent"
cp "$WORK/ccrun"     "$RS/ccrun"
cp "$WORK/fake-init" "$RS/init"
cp "$WORK/hello.ko"  "$RS/modules/hello.ko"
printf 'agent-mode=test\ncontext=seam-client\n' \
    > "$RS/etc/agent.conf"
printf 'log line that may change at runtime\n' \
    > "$RS/var/log/agent.log"
# the test business container image: a ustar root
# filesystem (the business program, its control files, an
# empty /proc for the runtime to mount) packed
# deterministically.  It sits on the root as an ordinary
# file; the manifest will name it on a "container" line,
# so the checker verifies its hash before the agent may
# start it - the business environment itself is never part
# of the boot image, only the runtime (/ccrun above) is.
BIZ=$WORK/bizroot
rm -rf "$BIZ"
mkdir -p "$BIZ/bin" "$BIZ/proc"
cp "$WORK/biz" "$BIZ/bin/biz"
printf '/bin/biz\n' > "$BIZ/cc-entry"
printf 'ccbiz\n' > "$BIZ/cc-hostname"
printf 'tinyc-ccflow-business-1\n' > "$BIZ/biz-id"
tar --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime=@0 -cf "$RS/biz.ccimg" -C "$BIZ" .
# a file outside every manifest entry would be inert; the
# excluded directory is the named runtime-variable area
mke2fs -q -t ext4 -d "$RS" -F "$WORK/root.img" "$ROOTFS_SIZE"

# --- data image ------------------------------------------------
DS=$WORK/datafs
rm -rf "$DS"
mkdir -p "$DS"
printf 'data volume marker\n' > "$DS/data.txt"
mke2fs -q -t ext4 -d "$DS" -F "$WORK/data.img" 8M

echo "build-boot: boot item assembled in $WORK"
