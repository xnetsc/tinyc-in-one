#!/bin/bash
# Regression suite for the cpu-only (flat) targets:
# x86_64-none, aarch64-none, riscv64-none.
#
# For each target: build the functional program with the
# target's dist compiler, load the flat image with the loader
# harness (tests/flat/harness.c - the loading contract in
# executable form) and check the computed result, the .data
# values and the shim's .bss clearing.  x86_64 runs natively;
# aarch64 and riscv64 run under qemu user-mode emulation with
# a statically built harness of the target architecture, and
# their images are linked at 0x10000000 - an address the
# harness can mmap inside the emulated address space (which
# also exercises -Wl,-Ttext= on those targets).
#
# The negative cases run against every target's compiler:
# -shared refused by name, a missing user entry named, a libc
# symbol named as unresolved, an unaligned -Ttext base named,
# a non-flat -Wl,-oformat refused by name, and -nostdlib with
# the entry not first in the image named as misplaced.
#
#   run_flat_tests.sh [dist-root]
#
# <dist-root> holds dist/<triple> trees (default: the repo's
# build/ directory).  Exit status is nonzero if any check
# fails.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
DISTROOT=${1:-$ROOT/build}
WORK=$ROOT/build/flat-tests
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok() { echo "ok: $*"; }

# expect_link_error <compiler> <substr> <args...>
expect_link_error() {
    local cc=$1 substr=$2
    shift 2
    local out
    out=$("$cc" "$@" -o "$WORK/neg.bin" 2>&1)
    if [ $? -eq 0 ]; then
        say_fail "$cc $*: link unexpectedly succeeded"
    elif ! printf '%s' "$out" | grep -qF "$substr"; then
        say_fail "$cc $*: error does not name '$substr': $out"
    else
        say_ok "$cc: refused with '$substr'"
    fi
}

mkdir -p "$WORK"

# ---- harnesses, one per architecture --------------------------
gcc -O2 -o "$WORK/harness-x86_64" tests/flat/harness.c \
    || { echo "FAIL: x86_64 harness build"; exit 1; }
aarch64-linux-gnu-gcc -O2 -static -o "$WORK/harness-aarch64" \
    tests/flat/harness.c || { echo "FAIL: aarch64 harness build"; exit 1; }
riscv64-linux-gnu-gcc -O2 -static -o "$WORK/harness-riscv64" \
    tests/flat/harness.c || { echo "FAIL: riscv64 harness build"; exit 1; }
QEMU_AARCH64=$(command -v qemu-aarch64-static || command -v qemu-aarch64)
QEMU_RISCV64=$(command -v qemu-riscv64-static || command -v qemu-riscv64)
[ -n "$QEMU_AARCH64" ] || { echo "FAIL: no qemu-aarch64"; exit 1; }
[ -n "$QEMU_RISCV64" ] || { echo "FAIL: no qemu-riscv64"; exit 1; }

run_target() { # <triple> <harness> <base> <runner...>
    local triple=$1 harness=$2 base=$3
    shift 3
    local cc=$DISTROOT/dist/$triple/bin/tinyc
    local img=$WORK/$triple.bin
    [ -x "$cc" ] || { say_fail "$triple: no dist compiler at $cc"; return; }

    # dist inventory: the target's files are the freestanding
    # set - headers, libtcc1, the start shim, the platform
    # library slot - and the manifest names the platform lib.
    local f
    for f in lib/tcc/libtcc1.a lib/tcc/flatstart.o \
             lib/tcc/libtinycplat.a \
             lib/tcc/include-libc/stdint.h \
             lib/tcc/include-libc/limits.h \
             lib/tcc/include-libc/iso646.h; do
        [ -f "$DISTROOT/dist/$triple/$f" ] \
            || say_fail "$triple: dist is missing $f"
    done
    grep -q '"platform_lib": "lib/tcc/libtinycplat.a"' \
        "$DISTROOT/dist/$triple/manifest.json" \
        || say_fail "$triple: manifest does not name the platform library"

    # functional run
    if ! "$cc" tests/flat/flat1.c -Wl,-Ttext=$base -o "$img"; then
        say_fail "$triple: flat1 link failed"
    elif ! "$@" "$harness" "$img" "$base" 361; then
        say_fail "$triple: flat1 run failed"
    else
        say_ok "$triple: flat image runs, entry at base, result 361"
    fi

    # -nostdlib: the entry itself must be first, and is
    if ! "$cc" -nostdlib tests/flat/nostdlib_ok.c \
            -Wl,-Ttext=$base -o "$WORK/$triple-nostdlib.bin"; then
        say_fail "$triple: -nostdlib entry-first link failed"
    elif ! "$@" "$harness" "$WORK/$triple-nostdlib.bin" "$base" 7; then
        say_fail "$triple: -nostdlib run failed"
    else
        say_ok "$triple: -nostdlib image runs, result 7"
    fi

    # negative cases
    expect_link_error "$cc" "-shared is not supported" \
        -shared tests/flat/flat1.c
    expect_link_error "$cc" "unresolved reference to 'main'" \
        tests/flat/nomain.c
    expect_link_error "$cc" "unresolved reference to 'printf'" \
        tests/flat/libc_use.c
    expect_link_error "$cc" "is not at the image base" \
        -nostdlib tests/flat/nostdlib_misplaced.c
    expect_link_error "$cc" "the base must be aligned" \
        tests/flat/flat1.c -Wl,-Ttext=0x400503
    expect_link_error "$cc" "output format 'elf' is not available" \
        tests/flat/flat1.c -Wl,-oformat=elf

    # no OS identification macros on a target with no OS
    if "$cc" -E -dM tests/flat/nomain.c 2>/dev/null \
            | grep -qE '#define __linux|#define __unix'; then
        say_fail "$triple: __linux__/__unix__ predefined"
    else
        say_ok "$triple: no OS identification macros"
    fi
}

run_target x86_64-none "$WORK/harness-x86_64" 0x400000
run_target aarch64-none "$WORK/harness-aarch64" 0x10000000 \
    "$QEMU_AARCH64"
run_target riscv64-none "$WORK/harness-riscv64" 0x10000000 \
    "$QEMU_RISCV64"

if [ $FAIL -eq 0 ]; then
    echo "flat tests: all passed"
else
    echo "flat tests: FAILURES above"
fi
exit $FAIL
