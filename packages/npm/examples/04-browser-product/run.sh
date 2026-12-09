#!/bin/sh
# Example 04: the browser package. guest.c is compiled by the
# WebAssembly build of the compiler into a single-file
# JavaScript product (hello.js), which a plain page then runs.
# Needs Node.js and a headless Chromium (via Playwright, as in
# the repository's own product tests).
set -eu
cd "$(dirname "$0")"
node build-product.mjs
