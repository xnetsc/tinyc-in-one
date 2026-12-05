#!/bin/bash
# Known-answer and feature-gate tests for the aarch64 crypto
# extension NEON intrinsics: crypto_kat.c runs the FIPS-197
# AES-128 vectors and the FIPS 180-4 "abc" SHA-1 / SHA-256
# digests through the instructions, compiled once by the vendor
# arm64-tcc and once by the cross gcc, both run under
# qemu-aarch64-static; the gate checks pin that the crypto
# names refuse to compile, naming CRYPTO, until the crypto
# -march component is given.
set -u
cd "$(dirname "$0")"
ROOT=../..
V=$ROOT/vendor-tinycc
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
FAIL=0

note() { echo "neon crypto: $*"; }
bad() { echo "neon crypto FAIL: $*"; FAIL=1; }

[ -x $V/arm64-tcc ] || (cd $V && make cross-arm64 >/dev/null 2>&1) \
    || { bad "arm64 build"; exit 1; }

MARCH=armv8.2-a+crypto
QEMU="qemu-aarch64-static -cpu max -L /usr/aarch64-linux-gnu"

# --- KAT, tcc leg -------------------------------------------------
if ! $V/arm64-tcc -B $V -I $V/include -march=$MARCH \
        -fno-asynchronous-unwind-tables -c crypto_kat.c \
        -o $WORK/kat_tcc.o 2>$WORK/tcc.err; then
    bad "tcc KAT compile: $(head -3 $WORK/tcc.err)"
elif ! aarch64-linux-gnu-gcc -o $WORK/kat_tcc $WORK/kat_tcc.o \
        2>$WORK/link.err; then
    bad "tcc KAT link: $(head -3 $WORK/link.err)"
else
    $QEMU $WORK/kat_tcc > $WORK/tcc.out; rc=$?
    if [ $rc -ne 0 ]; then
        bad "tcc KAT exit $rc: $(cat $WORK/tcc.out)"
    elif ! grep -q "all passed" $WORK/tcc.out; then
        bad "tcc KAT: $(cat $WORK/tcc.out)"
    else
        note "KAT (tcc): all passed"
    fi
fi

# --- KAT, gcc leg -------------------------------------------------
if ! aarch64-linux-gnu-gcc -O2 -march=$MARCH crypto_kat.c \
        -o $WORK/kat_gcc 2>$WORK/gcc.err; then
    bad "gcc KAT compile: $(head -3 $WORK/gcc.err)"
else
    $QEMU $WORK/kat_gcc > $WORK/gcc.out; rc=$?
    if [ $rc -ne 0 ]; then
        bad "gcc KAT exit $rc: $(cat $WORK/gcc.out)"
    elif ! grep -q "all passed" $WORK/gcc.out; then
        bad "gcc KAT: $(cat $WORK/gcc.out)"
    else
        note "KAT (gcc): all passed"
    fi
fi

# --- feature gates --------------------------------------------------
cat > $WORK/gate_aes.c <<'EOF'
#include <arm_neon.h>
uint8x16_t f(uint8x16_t a, uint8x16_t b) { return vaeseq_u8(a, b); }
EOF
cat > $WORK/gate_sha.c <<'EOF'
#include <arm_neon.h>
uint32x4_t f(uint32x4_t a, uint32x4_t b, uint32x4_t c)
{ return vsha256hq_u32(a, b, c); }
EOF

gate() { # gate <file> <march> <ok|refuse>
    local src=$1 march=$2 want=$3
    if $V/arm64-tcc -B $V -I $V/include -march=$march \
            -fno-asynchronous-unwind-tables -c $src \
            -o $WORK/gate.o 2>$WORK/gate.err; then
        if [ $want = refuse ]; then
            bad "gate: $src compiled at -march=$march, want refusal"
        else
            note "gate: $src compiles at -march=$march"
        fi
    else
        if [ $want = refuse ]; then
            if grep -q CRYPTO $WORK/gate.err; then
                note "gate: $src at -march=$march refuses, naming CRYPTO"
            else
                bad "gate: $src refusal does not name CRYPTO: $(head -2 $WORK/gate.err)"
            fi
        else
            bad "gate: $src refused at -march=$march: $(head -2 $WORK/gate.err)"
        fi
    fi
}

# the suite baseline level and the plain version both lack the
# crypto component
gate $WORK/gate_aes.c armv8.2-a+dotprod refuse
gate $WORK/gate_aes.c armv8.2-a refuse
gate $WORK/gate_sha.c armv8.2-a+dotprod refuse
gate $WORK/gate_aes.c armv8.2-a+crypto ok
gate $WORK/gate_sha.c armv8.2-a+crypto ok

# the feature macro follows the component
cat > $WORK/gate_macro.c <<'EOF'
#include <arm_neon.h>
#ifndef __ARM_FEATURE_CRYPTO
#error no crypto feature macro
#endif
int ok;
EOF
if $V/arm64-tcc -B $V -I $V/include -march=armv8.2-a+crypto \
        -fno-asynchronous-unwind-tables -c $WORK/gate_macro.c \
        -o $WORK/gate.o 2>/dev/null; then
    note "gate: __ARM_FEATURE_CRYPTO defined with the component"
else
    bad "gate: __ARM_FEATURE_CRYPTO missing with the component"
fi
if $V/arm64-tcc -B $V -I $V/include -march=armv8.2-a \
        -fno-asynchronous-unwind-tables -c $WORK/gate_macro.c \
        -o $WORK/gate.o 2>/dev/null; then
    bad "gate: __ARM_FEATURE_CRYPTO defined without the component"
else
    note "gate: __ARM_FEATURE_CRYPTO absent without the component"
fi

if [ $FAIL -eq 0 ]; then
    note "all crypto tests passed"
else
    note "FAILURES"
    exit 1
fi
