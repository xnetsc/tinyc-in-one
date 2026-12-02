#!/bin/bash
# Macro coverage probes for the shipped headers.
#
# tests/scan_macro_coverage.py classifies every macro the shipped
# headers define (with each target's own packaged compiler, in
# trial inclusion contexts) and generates one probe TU per
# (target, header, inclusion flavor) that prints the value of
# every macro no other test surface references - or, for macros
# whose expansion is not a printable value, exercises the
# expansion in its classified context (type, expression, call).
# This driver refreshes the classification, regenerates the
# probes, compiles and links every probe with the target's
# packaged compiler, and runs and value-diffs them wherever this
# machine has an execution face and a reference compiler (see
# tests/macro_probes_driver.py for the faces).  The Darwin
# targets, x86_64-linux-android and wasm32-wasi are compiled and
# linked here; their value execution belongs to the platform CI
# legs (the macOS SDK-free battery runs the Darwin probes against
# the SDK, the Android emulator job and the browser header gate
# run their targets' programs).
#
# Usage: run_macro_probes.sh [--compile-only] [target ...]
# Targets use the manifest names (x86_64-windows, not the dist
# triple).  Default: every target in the generated manifest.
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
FAIL=0

ARGS=""
for a in "$@"; do ARGS="$ARGS $a"; done

python3 tests/scan_macro_coverage.py classify \
    > "$WORK/classify.log" 2>&1 \
    || { echo "macro-probes: FAIL classify"; tail -5 "$WORK/classify.log"; exit 1; }
python3 tests/scan_macro_coverage.py generate "$WORK/probes" \
    --triage "$WORK/triage.json" > "$WORK/generate.log" 2>&1 \
    || { echo "macro-probes: FAIL generate"; tail -5 "$WORK/generate.log"; exit 1; }
head -2 "$WORK/generate.log"

python3 tests/macro_probes_driver.py "$WORK" $ARGS || FAIL=1

# coverage gate: every untested macro in the shipped headers
# is probed above, covered by a SIMD family probe, or carried
# in an exclusions file with its mechanism
python3 tests/scan_macro_coverage.py check \
    || { echo "macro-probes: FAIL coverage gate"; FAIL=1; }

if [ $FAIL -eq 0 ]; then echo "macro-probes: PASS";
else echo "macro-probes: FAIL (details: $WORK/failures.json)"; fi
exit $FAIL
