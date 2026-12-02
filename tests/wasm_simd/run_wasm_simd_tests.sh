#!/bin/bash
# wasm SIMD intrinsic macro coverage: the generated probes in
# this directory call every shipped-but-unexercised wasm
# intrinsic with deterministic inputs and check the results
# against element-wise scalar models.  Each probe file is
# compiled with the shipped wasm32 compiler (freestanding
# module) and run under the node harness in this directory;
# any MISMATCH line or nonzero exit fails the leg.  There is
# no second compiler for the current intrinsic spellings
# (the reference header predates the _s/_u names), so the
# scalar models inside the probes are the value reference.
set -u
cd "$(dirname "$0")/../.." || exit 1
TCC=build/dist/wasm32-wasi/bin/tinyc
if [ ! -x "$TCC" ]; then echo "wasm: $TCC not built" >&2; exit 1; fi
if ! command -v node >/dev/null 2>&1; then
    echo "wasm: node not available" >&2; exit 1
fi
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0
ran=0
for src in tests/wasm_simd/wasm_simd_macros*.c; do
    [ -e "$src" ] || continue
    ran=$((ran + 1))
    mod="$TMP/$(basename "$src" .c).wasm"
    if ! "$TCC" -nostdlib "$src" -o "$mod" 2>"$TMP/err"; then
        echo "FAIL(wasm-tcc) $src"; cat "$TMP/err"; fail=1; continue
    fi
    out=$(node tests/wasm_simd/wasm_harness.mjs "$mod" 2>&1)
    rc=$?
    if [ $rc -ne 0 ] || printf '%s' "$out" | grep -q MISMATCH; then
        echo "FAIL(wasm-run) $src (rc=$rc)"
        printf '%s\n' "$out" | head -20
        fail=1; continue
    fi
    echo "PASS $src"
done
[ "$ran" -gt 0 ] || { echo "wasm: no probe files" >&2; exit 1; }
exit $fail
