#!/usr/bin/env bash
# stage-images.sh - build the three architectures' peer
# service pairs and stage them into a dist root.
#
# Each none target's sysroot library directory in the dist
# root (<dist-root>/<arch>-none/lib/tcc) receives its
# architecture's pair - the peer service image
# (service-<arch>-peer-none.img) and its partition plan
# (peerplan-<arch>.bin) - the two files the compiler's link
# hook looks for in a library path when a flat program
# references the service, virtualization or secure-world
# surface, so the pair travels with the single-source
# target content into every host package.  At boot the
# entry stub partitions the machine by the plan and starts
# the service beside the program.  The image directory
# keeps one copy of each pair under the same names; the
# test suites stage pairs from it through SVCIMG_DIR.
#
# The pairs are built by the repository's peer image
# scripts (build-peer-image.sh for aarch64,
# build-peer-image-<arch>.sh for the others) - the same
# scripts the tools package's peer assets come from, so
# the staged pair and the packaged pair are one recipe.
#
# Usage: stage-images.sh <dist-root> <image-dir>
#
# Environment:
#   LINUX_SRC   kernel source tree (default
#               ~/workspace/envs/linux-svc/linux-6.6.58).
#               A missing tree is a named failure, never a
#               silent skip: without the pairs the none
#               targets' deployment-unit payloads cannot
#               link, so there is nothing to fall back to.
#   SVCIMG_AARCH64_CROSS
#               the system aarch64 cross prefix the CI
#               layout builds with (e.g. aarch64-linux-gnu-).
#               The aarch64 peer script names its toolchain
#               by an absolute path under ~/workspace/envs
#               with no override; when that toolchain is
#               absent and this prefix names an installed
#               system compiler, a link farm is laid down
#               at the path the script reads - one link per
#               tool, each pointing at the system tool of
#               the same role (the same substitution the
#               tools package performs).  An existing
#               toolchain is never touched.
#   JOBS, DTC   passed through to the peer image scripts.
set -eu

DIST_ROOT="${1:?usage: stage-images.sh <dist-root> <image-dir>}"
IMG_DIR="${2:?usage: stage-images.sh <dist-root> <image-dir>}"
HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"

if [ ! -d "$LINUX_SRC" ]; then
    echo "stage-images: kernel source tree not found: $LINUX_SRC" >&2
    echo "stage-images: set LINUX_SRC to an unpacked Linux 6.6.58 tree" >&2
    exit 1
fi

# The aarch64 peer script's toolchain, by the absolute
# envs path it reads; provision the link farm when the CI
# prefix is given and the toolchain itself is absent.
if [ -n "${SVCIMG_AARCH64_CROSS:-}" ]; then
    BIN="$HOME/workspace/envs/arm-gnu-toolchain/bin"
    if [ ! -x "$BIN/aarch64-none-elf-gcc" ]; then
        if ! command -v "${SVCIMG_AARCH64_CROSS}gcc" >/dev/null; then
            echo "stage-images: neither $BIN/aarch64-none-elf-gcc nor ${SVCIMG_AARCH64_CROSS}gcc exists" >&2
            exit 1
        fi
        mkdir -p "$BIN"
        for t in gcc g++ cpp ld ld.bfd as ar nm objcopy \
                 objdump strip readelf size addr2line ranlib \
                 strings c++filt elfedit; do
            src="$(command -v "${SVCIMG_AARCH64_CROSS}$t" || true)"
            if [ -n "$src" ] && [ ! -e "$BIN/aarch64-none-elf-$t" ]; then
                ln -s "$src" "$BIN/aarch64-none-elf-$t"
            fi
        done
        echo "stage-images: aarch64 toolchain link farm laid at $BIN"
    fi
fi

mkdir -p "$IMG_DIR"
for ARCH in aarch64 x86_64 riscv64; do
    LIBDIR="$DIST_ROOT/$ARCH-none/lib/tcc"
    if [ ! -d "$LIBDIR" ]; then
        echo "stage-images: none dist sysroot not found: $LIBDIR" >&2
        echo "stage-images: build the $ARCH-none dist first (./build.sh $ARCH-none)" >&2
        exit 1
    fi
    case "$ARCH" in
        aarch64) SCRIPT=build-peer-image.sh ;;
        *)       SCRIPT="build-peer-image-$ARCH.sh" ;;
    esac
    LINUX_SRC="$LINUX_SRC" SVC_OUT="$IMG_DIR" \
        "$HERE/$SCRIPT"
    # The aarch64 script writes its plan as peerplan.bin;
    # the staged name is the per-architecture one every
    # consumer reads.
    if [ "$ARCH" = aarch64 ]; then
        mv "$IMG_DIR/peerplan.bin" "$IMG_DIR/peerplan-aarch64.bin"
    fi
    cp "$IMG_DIR/service-$ARCH-peer-none.img" "$LIBDIR/"
    cp "$IMG_DIR/peerplan-$ARCH.bin" "$LIBDIR/"
    echo "stage-images: $ARCH -> $LIBDIR/service-$ARCH-peer-none.img + peerplan-$ARCH.bin"
done
