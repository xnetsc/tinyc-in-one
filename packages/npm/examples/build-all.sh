#!/bin/sh
# Compile all five examples against an installed tinyc
# package - the one-shot compile check for the examples tree.
# Running the programs is each example's own run.sh; this
# script only proves every example builds.
#
# Environment:
#   TINYC_PKG            the @xnetx/tinyc package root
#                        (default: this tree's parent, i.e.
#                        the package the examples ship in)
#   TINYC_HOST_TRIPLE    host triple (default x86_64-linux-gnu)
#   TINYC_WEB_PKG        the tinyc-web package root (example 04;
#                        default: a sibling packages/browser of
#                        the repository this package lives in)
#   TINYC_NONE_DIST      the x86_64-none toolchain directory
#                        (example 05; default: the package's own
#                        toolchain directory for x86_64-none).
#                        A build dist root (with bin/tinyc) is
#                        accepted too.
#   TINYC_PLAYWRIGHT_DIR a directory whose node_modules provide
#                        Playwright (example 04, as in the
#                        repository's product tests)
set -eu
cd "$(dirname "$0")"
PKG=${TINYC_PKG:-$(cd .. && pwd)}
HOST=${TINYC_HOST_TRIPLE:-x86_64-linux-gnu}
export TINYC_PKG="$PKG"
echo "package: $PKG (host $HOST)"

echo "== 01 node-embedded: compile + link in-process =="
(cd 01-node-embedded && node run.js --compile-only)

echo "== 02 cli-native: compile to a native executable =="
"$PKG/natives/$HOST/toolchain/$HOST/tinyc" \
    02-cli-native/digest.c -lpcre2 -lmbedcrypto \
    -o 02-cli-native/digest
echo "built 02-cli-native/digest"

echo "== 03 cross-aarch64: compile for aarch64-linux-gnu =="
"$PKG/natives/$HOST/toolchain/aarch64-linux-gnu/tinyc" \
    03-cross-aarch64/digest.c -lpcre2 -lmbedcrypto \
    -o 03-cross-aarch64/digest-aarch64
echo "built 03-cross-aarch64/digest-aarch64"

echo "== 04 browser-product: build the single-file product =="
(cd 04-browser-product && node build-product.mjs --build-only)

echo "== 05 flat-virt: compile the bare-metal payload =="
NONE_DIST=${TINYC_NONE_DIST:-$PKG/natives/$HOST/toolchain/x86_64-none}
# The package layout carries the compiler as toolchain/<target>/tinyc;
# a build dist root carries it as bin/tinyc. Accept either.
if [ -x "$NONE_DIST/tinyc" ]; then
    NONE_TINYC="$NONE_DIST/tinyc"
elif [ -x "$NONE_DIST/bin/tinyc" ]; then
    NONE_TINYC="$NONE_DIST/bin/tinyc"
else
    echo "x86_64-none compiler not found under $NONE_DIST (looked for tinyc and bin/tinyc)" >&2
    exit 1
fi
(cd 05-flat-virt && rm -f payload.bin service-x86_64-none.img &&
    "$NONE_TINYC" payload.c -Wl,-Ttext=0x100000 -o payload.bin &&
    test -f service-x86_64-none.img)
echo "built 05-flat-virt/payload.bin + service-x86_64-none.img (deployment unit)"

echo
echo "build-all: all five examples compiled"
