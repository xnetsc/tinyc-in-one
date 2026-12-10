#!/bin/bash
# Acceptance suite for the flat compiler library
# (round 210): a flat program links the shipped libtcc.a
# for its architecture and, through the unchanged hosted
# libtcc API, compiles the benchmark source for all twelve
# targets, writing each product to the service disk.  The
# suite compares every product byte for byte with the
# hosted compiler's product for the same target (the
# cross-host identity rule) and checks the payload's
# in-memory compile-relocate-call leg on its own target.
#
#   run_tests.sh [x86_64|aarch64|riscv64|all]
#
# The machine is the peer suite's: the entry stub seats
# the service Linux beside the flat program, and the
# sysroots ride the FAT partition of the service's disk -
# the compiler library reads and writes them through the
# platform stdio binding, like any flat file use.
#
# A missing tool or dist is a named failure, never a
# silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/flatlib
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

ARCHES=${1:-all}
[ "$ARCHES" = all ] && ARCHES="x86_64 aarch64 riscv64"

for t in qemu-system-x86_64 qemu-system-aarch64 \
         qemu-system-riscv64 mkfs.vfat mcopy mmd mdir \
         mkfs.ext4 mkntfs python3; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here"
done
[ $FAIL -eq 0 ] || { echo "flatlib: FAILURES (see above)"; exit 1; }

for A in $ARCHES; do
    case $A in
        x86_64|aarch64|riscv64) ;;
        *) echo "unknown arch: $A" >&2; exit 1 ;;
    esac
    for T in x86_64-linux-gnu aarch64-linux-gnu \
             riscv64-linux-gnu x86_64-w64-mingw32 \
             x86_64-linux-android aarch64-linux-android \
             x86_64-apple-darwin arm64-apple-darwin \
             wasm32-wasi x86_64-none aarch64-none \
             riscv64-none; do
        [ -d "$ROOT/build/dist/$T" ] \
            || say_named "dist $T not built - run ./build.sh first"
    done
    [ -f "$ROOT/build/dist/$A-none/lib/tcc/libtcc.a" ] \
        || say_named "flat compiler library for $A-none missing"
done
[ $FAIL -eq 0 ] || { echo "flatlib: FAILURES (see above)"; exit 1; }

TARGETS12="x86_64-linux-gnu aarch64-linux-gnu riscv64-linux-gnu
x86_64-w64-mingw32 x86_64-linux-android aarch64-linux-android
x86_64-apple-darwin arm64-apple-darwin wasm32-wasi
x86_64-none aarch64-none riscv64-none"

run_arch() {
    local A=$1
    local WORK=$ROOT/build/flatlib-tests-$A
    local DIST=$ROOT/build/dist/$A-none
    mkdir -p "$WORK/fx"
    echo "===== flatlib $A ====="

    python3 "$TD/gen_suite.py" "$ROOT" "$A" "$WORK" \
        || { say_fail "$A: fixture generation"; return; }
    say_ok "$A: fixtures (12 sysroots on the service disk)"

    local RUNSH=run_$A.sh
    [ "$A" = x86_64 ] && RUNSH=run_x86.sh
    bash "$TD/$RUNSH" "$ROOT" "$WORK" prep \
        || { FAIL=1; return; }

    # one payload per target, each linking that target's
    # own shipped compiler-library archive from
    # lib/tcc/targets/<target>/ - the hosted shape, where
    # each target's libtcc belongs to one program.  The
    # payload link base is the arch's partition-plan
    # payload base.
    local TTEXT=0x100000
    case $A in
        aarch64) TTEXT=0x60100000 ;;
        riscv64) TTEXT=0xa0100000 ;;
    esac
    local T SAN SELF
    for T in $TARGETS12; do
        SAN=$(printf %s "$T" | sed 's/[^A-Za-z0-9]/_/g')
        SELF=0
        [ "$T" = "$A-none" ] && SELF=1
        if ! "$DIST/bin/tinyc" "$TD/flatlib.c" \
            "-DFLATLIB_CFG_H=\"flatlib_cfg_$SAN.h\"" \
            -I"$WORK" -I"$DIST/include" \
            -I"$DIST/lib/tcc/include-libc" \
            "$DIST/lib/tcc/targets/$T/libtcc.a" \
            "$DIST/lib/tcc/libtinycplat.a" \
            -Wl,-Ttext=$TTEXT -o "$WORK/payload.bin" \
            2>"$WORK/payload-$T.linklog"; then
            say_fail "$A/$T: payload link: $(cat "$WORK/payload-$T.linklog")"
            continue
        fi
        say_ok "$A/$T: payload linked against targets/$T/libtcc.a"
        bash "$TD/$RUNSH" "$ROOT" "$WORK" "$T" "$SELF" \
            || FAIL=1
    done

    bash "$TD/verify.sh" "$ROOT" "$WORK" || FAIL=1
}

for A in $ARCHES; do
    run_arch "$A"
done

echo
if [ $FAIL -eq 0 ]; then
    echo "flatlib: ALL PASS"
else
    echo "flatlib: FAILURES (see above)"
fi
exit $FAIL
