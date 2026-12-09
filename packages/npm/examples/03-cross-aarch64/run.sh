#!/bin/sh
# Example 03: cross-compile. The aarch64 compiler from the
# same package builds the same digest.c for aarch64 Linux;
# qemu-aarch64 runs it. The output is identical to the
# native run in example 02.
set -eu
cd "$(dirname "$0")"
PKG=${TINYC_PKG:-$(cd ../.. && pwd)}
HOST=${TINYC_HOST_TRIPLE:-x86_64-linux-gnu}
TARGET=aarch64-linux-gnu
TINYC="$PKG/natives/$HOST/toolchain/$TARGET/tinyc"
"$TINYC" digest.c -lpcre2 -lmbedcrypto -o digest-aarch64
file digest-aarch64
qemu-aarch64 -L /usr/aarch64-linux-gnu ./digest-aarch64
