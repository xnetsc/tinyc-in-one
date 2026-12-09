#!/usr/bin/env bash
# stage-images.sh - build the three architectures' default
# service images and stage them into a dist root.
#
# Each none target's sysroot library directory in the dist
# root (<dist-root>/<arch>-none/lib/tcc) receives its
# architecture's image (service-<arch>-none.img) - the file
# the compiler's link hook looks for in a library path when
# a flat program references the service, virtualization or
# secure-world surface - so the image travels with the
# single-source target content into every host package.
# The image directory keeps one copy of each image (plus
# build-image.sh's intermediate files); the test suites
# stage images from it through SVCIMG_DIR.
#
# Usage: stage-images.sh <dist-root> <image-dir>
#
# Environment:
#   LINUX_SRC   kernel source tree (default
#               ~/workspace/envs/linux-svc/linux-6.6.58).
#               A missing tree is a named failure, never a
#               silent skip: without the images the none
#               targets' deployment-unit payloads cannot
#               link, so there is nothing to fall back to.
#   SVC_BUILD_ROOT
#               kernel build directories live under it as
#               build-<arch> (default
#               ~/workspace/envs/linux-svc, the layout
#               build-image.sh uses on its own).
#   SVCIMG_AARCH64_CROSS / SVCIMG_AARCH64_UCC
#               the aarch64 image build's cross prefix and
#               userland compiler (default: build-image.sh's
#               own defaults, the bare-metal toolchain
#               under ~/workspace/envs; CI passes the system
#               aarch64-linux-gnu- prefix). The userland
#               compiler defaults to <prefix>gcc.
#   JOBS, DTC   passed through to build-image.sh.
set -eu

DIST_ROOT="${1:?usage: stage-images.sh <dist-root> <image-dir>}"
IMG_DIR="${2:?usage: stage-images.sh <dist-root> <image-dir>}"
HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"
SVC_BUILD_ROOT="${SVC_BUILD_ROOT:-$HOME/workspace/envs/linux-svc}"

if [ ! -d "$LINUX_SRC" ]; then
    echo "stage-images: kernel source tree not found: $LINUX_SRC" >&2
    echo "stage-images: set LINUX_SRC to an unpacked Linux 6.6.58 tree" >&2
    exit 1
fi

mkdir -p "$IMG_DIR"
for ARCH in aarch64 x86_64 riscv64; do
    LIBDIR="$DIST_ROOT/$ARCH-none/lib/tcc"
    if [ ! -d "$LIBDIR" ]; then
        echo "stage-images: none dist sysroot not found: $LIBDIR" >&2
        echo "stage-images: build the $ARCH-none dist first (./build.sh $ARCH-none)" >&2
        exit 1
    fi
    if [ "$ARCH" = aarch64 ] && [ -n "${SVCIMG_AARCH64_CROSS:-}" ]; then
        CROSS="$SVCIMG_AARCH64_CROSS" \
        UCC="${SVCIMG_AARCH64_UCC:-${SVCIMG_AARCH64_CROSS}gcc}" \
        LINUX_SRC="$LINUX_SRC" BUILD="$SVC_BUILD_ROOT/build-$ARCH" \
        SVC_OUT="$IMG_DIR" \
            "$HERE/build-image.sh" "$ARCH"
    else
        LINUX_SRC="$LINUX_SRC" BUILD="$SVC_BUILD_ROOT/build-$ARCH" \
        SVC_OUT="$IMG_DIR" \
            "$HERE/build-image.sh" "$ARCH"
    fi
    cp "$IMG_DIR/service-$ARCH-none.img" "$LIBDIR/"
    echo "stage-images: $ARCH -> $LIBDIR/service-$ARCH-none.img"
done
