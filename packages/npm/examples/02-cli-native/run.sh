#!/bin/sh
# Example 02: the command-line style. The dual-form file from
# the package is the tcc command: compile digest.c (the same
# source as example 01) into a native executable and run it.
set -eu
cd "$(dirname "$0")"
PKG=${TINYC_PKG:-$(cd ../.. && pwd)}
HOST=${TINYC_HOST_TRIPLE:-x86_64-linux-gnu}
TINYC=$(node ../resolve-compiler.js "$PKG" "$HOST")
"$TINYC" digest.c -lpcre2 -lmbedcrypto -o digest
./digest
