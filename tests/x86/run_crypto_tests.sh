#!/bin/sh
# Known-answer tests for the AES-NI / PCLMULQDQ / SHA-NI
# intrinsics (crypto_kat.c, checked against FIPS-197 and
# FIPS 180-4 vectors), a user-style AES-NI translation unit
# (aesni_user.c), and the feature gates: the crypto extensions
# are part of no -march level, so each intrinsic must refuse
# to compile -- naming the missing feature -- until its -march
# component is given.
set -u
cd "$(dirname "$0")"
ROOT=../..
V=$ROOT/vendor-tinycc
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
FAIL=0

note() { echo "x86 crypto: $*"; }
bad() { echo "x86 crypto FAIL: $*"; FAIL=1; }

[ -x $V/tcc ] || (cd $V && make >/dev/null) || { bad "tcc build"; exit 1; }

MARCH=x86-64-v2,aes,pclmul,sha
HAVE_HW=1
{ grep -qw aes /proc/cpuinfo && grep -qw pclmulqdq /proc/cpuinfo &&
  grep -qw sha_ni /proc/cpuinfo; } || HAVE_HW=0

# --- known-answer tests, this compiler and gcc ----------------
if ! $V/tcc -B $V -I $V/include -march=$MARCH \
        -o $WORK/kat_tcc crypto_kat.c 2>$WORK/e1; then
    bad "KAT tcc compile: $(head -3 $WORK/e1)"
elif [ $HAVE_HW -eq 1 ]; then
    if $WORK/kat_tcc >$WORK/o1 2>&1; then
        note "KAT (tcc): $(cat $WORK/o1)"
    else
        bad "KAT (tcc): $(cat $WORK/o1)"
    fi
else
    note "KAT (tcc): compile ok; runtime skipped (host lacks the extensions)"
fi
if ! gcc -O1 -maes -mpclmul -msha -msse4.1 \
        -o $WORK/kat_gcc crypto_kat.c 2>$WORK/e2; then
    bad "KAT gcc compile: $(head -3 $WORK/e2)"
elif [ $HAVE_HW -eq 1 ]; then
    if $WORK/kat_gcc >$WORK/o2 2>&1; then
        note "KAT (gcc): $(cat $WORK/o2)"
    else
        bad "KAT (gcc): $(cat $WORK/o2)"
    fi
fi

# --- user-style AES-NI translation unit -----------------------
if ! $V/tcc -B $V -I $V/include -march=$MARCH \
        -o $WORK/aesni_user aesni_user.c 2>$WORK/e3; then
    bad "aesni user TU tcc compile: $(head -3 $WORK/e3)"
elif [ $HAVE_HW -eq 1 ]; then
    if $WORK/aesni_user >$WORK/o3 2>&1; then
        note "$(cat $WORK/o3)"
    else
        bad "aesni user TU run: $(cat $WORK/o3)"
    fi
else
    note "aesni user TU: compile ok; runtime skipped"
fi

# --- feature gates ---------------------------------------------
cat >$WORK/gate_aes.c <<'EOF'
#include <immintrin.h>
__m128i g(__m128i a, __m128i b) { return _mm_aesenc_si128(a, b); }
EOF
cat >$WORK/gate_pclmul.c <<'EOF'
#include <immintrin.h>
__m128i g(__m128i a, __m128i b) { return _mm_clmulepi64_si128(a, b, 0); }
EOF
cat >$WORK/gate_sha.c <<'EOF'
#include <immintrin.h>
__m128i g(__m128i a, __m128i b) { return _mm_sha256msg1_epu32(a, b); }
EOF
cat >$WORK/gate_macro.c <<'EOF'
#include <immintrin.h>
#if defined(__AES__) && defined(__PCLMUL__) && defined(__SHA__)
int gate_macros_ok;
#else
#error crypto feature macros missing
#endif
EOF

# expect_gate_fail <march> <file> <feature-name>
expect_gate_fail() {
    if $V/tcc -B $V -I $V/include -march="$1" -c $WORK/$2.c \
            -o $WORK/g.o 2>$WORK/ge; then
        bad "gate: $2 compiled at -march=$1, expected a refusal"
    elif ! grep -q "$3" $WORK/ge; then
        bad "gate: $2 at -march=$1 refused without naming $3: $(head -2 $WORK/ge)"
    else
        note "gate: $2 at -march=$1 refuses, naming $3"
    fi
}
# expect_gate_ok <march> <file>
expect_gate_ok() {
    if $V/tcc -B $V -I $V/include -march="$1" -c $WORK/$2.c \
            -o $WORK/g.o 2>$WORK/ge; then
        note "gate: $2 compiles at -march=$1"
    else
        bad "gate: $2 refused at -march=$1: $(head -2 $WORK/ge)"
    fi
}

expect_gate_fail x86-64 gate_aes AES
expect_gate_fail x86-64-v3 gate_aes AES
expect_gate_fail x86-64-v4 gate_aes AES
expect_gate_ok    x86-64-v3,aes gate_aes
expect_gate_fail x86-64-v3,aes gate_pclmul PCLMUL
expect_gate_fail x86-64-v3,aes gate_sha SHA
expect_gate_ok    x86-64-v3,aes,pclmul gate_pclmul
expect_gate_ok    x86-64-v3,aes,pclmul,sha gate_sha
# the feature macros appear exactly when the components are
# given
if $V/tcc -B $V -I $V/include -march=x86-64-v3,aes,pclmul,sha \
        -c $WORK/gate_macro.c -o $WORK/g.o 2>$WORK/ge; then
    note "gate: __AES__/__PCLMUL__/__SHA__ defined with the components"
else
    bad "gate: feature macros missing with the components: $(head -2 $WORK/ge)"
fi
if $V/tcc -B $V -I $V/include -march=x86-64-v3,aes \
        -c $WORK/gate_macro.c -o $WORK/g.o 2>$WORK/ge; then
    bad "gate: feature macros defined without pclmul,sha components"
else
    note "gate: feature macros absent without the components"
fi

[ $FAIL -eq 0 ] && note "all crypto tests passed" || note "FAILURES"
exit $FAIL
