#!/bin/bash
# Build the standard matrix probe (probe.c) for all 12 targets
# with one host's compiler bodies. The three none targets have
# no libc for probe.c to build against: their cell compiles
# the freestanding probe (tests/flat/flat1.c, the flat suite's
# functional program) to a flat image instead, named *.bin;
# the probe-exec jobs never run it (the flat suite owns
# executing flat images, through its loader harness).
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
#
# A hosted linux-gnu executable needs the target's runtime
# libc.so.6 at link time, and no non-Linux host has it: the
# dist carries only the GROUP script (libc.so naming
# libc.so.6), never the runtime library itself. On a
# non-Linux host the linux-gnu legs therefore compile to
# object only and the ELF machine is checked, as
# tests/windows/run_windows_cross_smoke.sh does; the product
# is named *.o so the probe-exec jobs never try to run it.
# Linux hosts link the full executable, which probe-exec
# then runs on the target platform.
set -u
ROOT=${1:?usage: build_probes.sh <dists-root> <host-label> <out-dir>}
HOST=${2:?host label}
OUT=${3:?output dir}
HERE=$(cd "$(dirname "$0")" && pwd)
TARGETS="x86_64-linux-gnu aarch64-linux-gnu riscv64-linux-gnu
x86_64-w64-mingw32 x86_64-linux-android aarch64-linux-android
x86_64-apple-darwin arm64-apple-darwin wasm32-wasi
x86_64-none aarch64-none riscv64-none"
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
        x86_64-w64-mingw32) name="probe-$HOST-$t.exe"; flags=""; SRC="$HERE/probe.c" ;;
        wasm32-wasi)        name="probe-$HOST-$t.wasm"; flags="-nostdlib"; SRC="$HERE/probe.c" ;;
        *-none)             name="probe-$HOST-$t.bin"; flags=""; SRC="$HERE/../flat/flat1.c" ;;
        *)                  name="probe-$HOST-$t"; flags=""; SRC="$HERE/probe.c" ;;
    esac
    case $t in
        *-linux-gnu)
            case $HOST in
                linux-*) ;;
                *)
                    if "$body" -c "$HERE/probe.c" -o "$OUT/$name.o" 2>"$OUT/$name.log"; then
                        got=$(od -A n -j 18 -N 2 -t u2 "$OUT/$name.o" | tr -d ' ')
                        case $t in
                            x86_64-linux-gnu) want=62 ;;
                            aarch64-linux-gnu) want=183 ;;
                            riscv64-linux-gnu) want=243 ;;
                        esac
                        if [ "$got" = "$want" ]; then
                            echo "probe built (object only: no target libc.so.6 on this host): $HOST -> $t"
                        else
                            echo "probe BUILD FAILED: $HOST -> $t" >&2
                            echo "    ELF e_machine $got, want $want" >&2
                            fail=1
                        fi
                    else
                        echo "probe BUILD FAILED: $HOST -> $t" >&2
                        sed 's/^/    /' "$OUT/$name.log" >&2
                        fail=1
                    fi
                    rm -f "$OUT/$name.log"
                    continue
                    ;;
            esac
            ;;
    esac
    if "$body" $flags "$SRC" -o "$OUT/$name" 2>"$OUT/$name.log"; then
        echo "probe built: $HOST -> $t"
    else
        echo "probe BUILD FAILED: $HOST -> $t" >&2
        sed 's/^/    /' "$OUT/$name.log" >&2
        fail=1
    fi
    rm -f "$OUT/$name.log"
done
exit $fail
