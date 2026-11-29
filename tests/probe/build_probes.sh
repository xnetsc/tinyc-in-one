#!/bin/bash
# Build the standard matrix probe (probe.c) for all 9 targets
# with one host's compiler bodies.
#
# Usage: build_probes.sh <dists-root> <host-label> <out-dir>
#
# <dists-root> holds one directory per target triple, each
# with bin/tinyc (or bin/tinyc.exe) - a build/dist tree, a
# build/dist-host tree, an assembled dist tree or the mac
# bundle's dist tree all have this shape. Products land in
# <out-dir> as probe-<host-label>-<triple> (plus .exe for the
# Windows target, .wasm for the wasm32 target), one line is
# printed per cell, and the exit status is nonzero if any
# cell fails to compile or link.
set -u
ROOT=${1:?usage: build_probes.sh <dists-root> <host-label> <out-dir>}
HOST=${2:?host label}
OUT=${3:?output dir}
HERE=$(cd "$(dirname "$0")" && pwd)
TARGETS="x86_64-linux-gnu aarch64-linux-gnu riscv64-linux-gnu
x86_64-w64-mingw32 x86_64-linux-android aarch64-linux-android
x86_64-apple-darwin arm64-apple-darwin wasm32-wasi"
mkdir -p "$OUT"
fail=0
for t in $TARGETS; do
    body="$ROOT/$t/bin/tinyc"
    [ -x "$body" ] || body="$ROOT/$t/bin/tinyc.exe"
    if [ ! -x "$body" ]; then
        echo "probe MISSING BODY: $HOST -> $t ($ROOT/$t/bin)" >&2
        fail=1
        continue
    fi
    case $t in
        x86_64-w64-mingw32) name="probe-$HOST-$t.exe"; flags="" ;;
        wasm32-wasi)        name="probe-$HOST-$t.wasm"; flags="-nostdlib" ;;
        *)                  name="probe-$HOST-$t"; flags="" ;;
    esac
    if "$body" $flags "$HERE/probe.c" -o "$OUT/$name" 2>"$OUT/$name.log"; then
        echo "probe built: $HOST -> $t"
    else
        echo "probe BUILD FAILED: $HOST -> $t" >&2
        sed 's/^/    /' "$OUT/$name.log" >&2
        fail=1
    fi
    rm -f "$OUT/$name.log"
done
exit $fail
