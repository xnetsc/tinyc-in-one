#!/bin/bash
# Host-side verification for one flatlib arch leg, called
# by run_tests.sh after the twelve guest boots: pull the
# products off the service disk's FAT partition and
# compare each byte for byte against the hosted
# compiler's product for the same target.
#
# The reference invocation is shaped to the payload's:
# the payload compiles a source STRING (whose name in the
# products is "<string>") and writes it under the name
# "/OUT/<code>.BIN" - and some targets embed those names
# (Mach-O debug entries carry the input name, the wasm
# bundle's registry key is the output name).  So the
# hosted compiler is fed a file literally named <string>
# and told to write the same output name; the host side
# of that name is a scratch /OUT at the filesystem root.
# (An API-shaped reference through the dist's lib/libtcc.a
# was tried first and is not usable for this: that archive
# is a make-install build whose baked CONFIG path
# templates are not the per-target defines build.sh gives
# the compiler binary - it resolves the build machine's
# system headers and the full glibc linker script, which
# adds an ld-linux DT_NEEDED the shaped invocation never
# produces.  The compiler binary carries the same core
# with the defines the flat archives mirror.)
#
# The products ride the disk under their short staging
# codes (see gen_suite.py); the extraction is the suite's
# own FAT walk (extract_out.py), which does not stop at
# the zeroed directory slots the service volume was
# measured to carry after several remount cycles.
set -u
ROOT=$1
WORK=$2
TD=$ROOT/tests/flatlib
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }

rm -rf "$WORK/out"
python3 "$TD/extract_out.py" "$WORK/disk1.img" "$WORK/out" \
    || FAIL=1
[ $FAIL -eq 0 ] || exit 1
N=$(ls "$WORK/out" | wc -l)
[ "$N" -eq 12 ] || say_fail "expected 12 products in OUT, got $N"

# target -> staging code (mirrors gen_suite.py's CODES)
code_for() {
    case $1 in
        x86_64-linux-gnu)     echo L64 ;;
        aarch64-linux-gnu)    echo LARM ;;
        riscv64-linux-gnu)    echo LRV ;;
        x86_64-w64-mingw32)   echo W64 ;;
        x86_64-linux-android) echo A64 ;;
        aarch64-linux-android) echo AARM ;;
        x86_64-apple-darwin)  echo D64 ;;
        arm64-apple-darwin)   echo DARM ;;
        wasm32-wasi)          echo WASM ;;
        x86_64-none)          echo N64 ;;
        aarch64-none)         echo NARM ;;
        riscv64-none)         echo NRV ;;
    esac
}

TARGETS="x86_64-linux-gnu aarch64-linux-gnu riscv64-linux-gnu
x86_64-w64-mingw32 x86_64-linux-android aarch64-linux-android
x86_64-apple-darwin arm64-apple-darwin wasm32-wasi
x86_64-none aarch64-none riscv64-none"
REFD=$WORK/ref
mkdir -p "$REFD"
mkdir -p /OUT 2>/dev/null || sudo -n mkdir -p /OUT 2>/dev/null || true
# the reference input: a file named <string>, like the
# payload's string compile names it
mkdir -p "$REFD/in"
cp "$TD/bench.c" "$REFD/in/<string>"
for T in $TARGETS; do
    C=$(code_for "$T")
    OPTS=""
    case $T in
        *-none)     OPTS="-Wl,-Ttext=0x100000" ;;
        wasm32-wasi) OPTS="-nostdlib" ;;
    esac
    rm -f "/OUT/$C.BIN"
    (cd "$REFD/in" && "$ROOT/build/dist/$T/bin/tinyc" \
        $OPTS '<string>' -o "/OUT/$C.BIN") \
        2>"$REFD/$T.log" \
        || { say_fail "reference compile $T: $(cat "$REFD/$T.log")"; continue; }
    cp "/OUT/$C.BIN" "$REFD/$C.BIN"
    if cmp -s "$WORK/out/$C.BIN" "$REFD/$C.BIN"; then
        say_ok "byte-identical: $T"
    else
        say_fail "product differs: $T (guest $(stat -c%s "$WORK/out/$C.BIN" 2>/dev/null) vs hosted $(stat -c%s "$REFD/$C.BIN" 2>/dev/null) bytes)"
    fi
done
exit $FAIL
