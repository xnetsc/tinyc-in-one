#!/bin/bash
# Parameter battery for the cpu-only (flat) targets:
# x86_64-none, aarch64-none, riscv64-none.
#
# The discipline under test, in three parts:
#
#   1. Zero options work.  A normal flat program compiled with
#      nothing but the source file and -o links and boots under
#      the loader harness on every target - every parameter the
#      flat mode supports has a default.
#
#   2. Parameters with a meaning in flat mode (class a) take
#      effect.  Each one is exercised with a case whose
#      observable behavior follows the parameter's semantics:
#      a result value, an image that runs at a moved base, a
#      symbol that lands in COMMON, a marker only
#      -Wl,-whole-archive pulls in, a dependency file, macros
#      that only -O/-march/-std settings define, and so on.
#
#   3. Parameters with no meaning in flat mode (class b) are
#      refused by name.  Each one is set on a trivial compile
#      and must fail the compile with an error that names the
#      parameter itself.  The API side of the same ledger
#      (tcc_set_options strings and the libtcc setters) is
#      checked by tests/flat/api_param_test.c on x86_64-none.
#
#   run_flat_param_tests.sh [dist-root]
#
# <dist-root> holds dist/<triple> trees (default: the repo's
# build/ directory).  Exit status is nonzero if any check
# fails.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
DISTROOT=${1:-$ROOT/build}
WORK=$ROOT/build/flat-param-tests
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok() { echo "ok: $*"; }

mkdir -p "$WORK"

# ---- harnesses -------------------------------------------------
# The loader harness of run_flat_tests.sh, in three flavours:
# the hosted x86_64 one (mmaps at any base), cross ones linked
# at the default base (for images moved to 0x10000000) and
# cross ones linked high (so the zero-option images, linked at
# their targets' default bases, can be mmap'd without colliding
# with the harness itself inside the emulated address space).
gcc -O2 -o "$WORK/harness-x86_64" tests/flat/harness.c \
    || { echo "FAIL: x86_64 harness build"; exit 1; }
aarch64-linux-gnu-gcc -O2 -static \
    -o "$WORK/harness-aarch64" tests/flat/harness.c \
    || { echo "FAIL: aarch64 harness build"; exit 1; }
aarch64-linux-gnu-gcc -O2 -static -Wl,-Ttext-segment=0x10000000 \
    -o "$WORK/harness-aarch64-hi" tests/flat/harness.c \
    || { echo "FAIL: aarch64 high harness build"; exit 1; }
riscv64-linux-gnu-gcc -O2 -static \
    -o "$WORK/harness-riscv64" tests/flat/harness.c \
    || { echo "FAIL: riscv64 harness build"; exit 1; }
riscv64-linux-gnu-gcc -O2 -static -Wl,-Ttext-segment=0x10000000 \
    -o "$WORK/harness-riscv64-hi" tests/flat/harness.c \
    || { echo "FAIL: riscv64 high harness build"; exit 1; }
QEMU_AARCH64=$(command -v qemu-aarch64-static || command -v qemu-aarch64)
QEMU_RISCV64=$(command -v qemu-riscv64-static || command -v qemu-riscv64)
[ -n "$QEMU_AARCH64" ] || { echo "FAIL: no qemu-aarch64"; exit 1; }
[ -n "$QEMU_RISCV64" ] || { echo "FAIL: no qemu-riscv64"; exit 1; }

# expect_fail <needle> <desc> <cmd...> : the command must fail
# and its combined output must contain <needle>.
expect_fail() {
    local needle=$1 desc=$2
    shift 2
    local out
    out=$("$@" 2>&1)
    if [ $? -eq 0 ]; then
        say_fail "$desc: unexpectedly succeeded"
    elif ! printf '%s' "$out" | grep -qF -e "$needle"; then
        say_fail "$desc: output lacks '$needle': $out"
    else
        say_ok "$desc"
    fi
}

# ----------------------------------------------------------------
# class (b): the refusal battery.  The parse and link code that
# refuses is shared C, and the battery runs on every target.
refusal_battery() {
    local cc=$1 t=$2

    # output form and execution model
    expect_fail "-shared is not supported" "$t -shared" \
        "$cc" -shared tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "-run is not supported" "$t -run" \
        "$cc" -run tests/flat/flat1.c
    expect_fail "-g is not supported" "$t -g (executable output)" \
        "$cc" -g tests/flat/flat1.c -o "$WORK/r.bin"

    # dynamic linking family: there is no dynamic section, no
    # dynamic symbol table, no interpreter, no soname
    expect_fail "-soname is not supported" "$t -soname" \
        "$cc" -soname libx.so tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "-rdynamic is not supported" "$t -rdynamic" \
        "$cc" -rdynamic tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "-Wl,-soname is not supported" "$t -Wl,-soname" \
        "$cc" tests/flat/flat1.c -Wl,-soname=libx.so -o "$WORK/r.bin"
    expect_fail "-Wl,-rpath is not supported" "$t -Wl,-rpath" \
        "$cc" tests/flat/flat1.c -Wl,-rpath=/x -o "$WORK/r.bin"
    expect_fail "-Wl,-dynamic-linker is not supported" \
        "$t -Wl,-dynamic-linker" \
        "$cc" tests/flat/flat1.c -Wl,-dynamic-linker=/x -o "$WORK/r.bin"
    expect_fail "-Wl,-enable-new-dtags is not supported" \
        "$t -Wl,-enable-new-dtags" \
        "$cc" tests/flat/flat1.c -Wl,-enable-new-dtags -o "$WORK/r.bin"
    expect_fail "-Wl,-Bsymbolic is not supported" "$t -Wl,-Bsymbolic" \
        "$cc" tests/flat/flat1.c -Wl,-Bsymbolic -o "$WORK/r.bin"
    expect_fail "-Wl,-znodelete is not supported" "$t -Wl,-znodelete" \
        "$cc" tests/flat/flat1.c -Wl,-znodelete -o "$WORK/r.bin"
    expect_fail "-Wl,-as-needed is not supported" "$t -Wl,-as-needed" \
        "$cc" tests/flat/flat1.c -Wl,-as-needed -o "$WORK/r.bin"
    expect_fail "-export-dynamic is not supported" \
        "$t -Wl,-export-dynamic" \
        "$cc" tests/flat/flat1.c -Wl,-export-dynamic -o "$WORK/r.bin"
    expect_fail "-Wl,-E is not supported" "$t -Wl,-E" \
        "$cc" tests/flat/flat1.c -Wl,-E -o "$WORK/r.bin"

    # ELF layout and entry machinery a headerless image has
    # nowhere to record
    expect_fail "-Wl,-section-alignment is not supported" \
        "$t -Wl,-section-alignment" \
        "$cc" tests/flat/flat1.c -Wl,-section-alignment=0x1000 \
        -o "$WORK/r.bin"
    expect_fail "-Wl,-e is not supported" "$t -Wl,-e" \
        "$cc" tests/flat/flat1.c -Wl,-e=main -o "$WORK/r.bin"
    expect_fail "-Wl,-init is not supported" "$t -Wl,-init" \
        "$cc" tests/flat/flat1.c -Wl,-init=f -o "$WORK/r.bin"
    expect_fail "-Wl,-fini is not supported" "$t -Wl,-fini" \
        "$cc" tests/flat/flat1.c -Wl,-fini=f -o "$WORK/r.bin"
    expect_fail "-Wl,-Map is not supported" "$t -Wl,-Map" \
        "$cc" tests/flat/flat1.c -Wl,-Map=x.map -o "$WORK/r.bin"
    expect_fail "-Wl,-O is not supported" "$t -Wl,-O" \
        "$cc" tests/flat/flat1.c -Wl,-O -o "$WORK/r.bin"

    # the stack belongs to whoever loads the image; the image
    # has no field to record a size in - every spelling refused
    expect_fail "-Wl,-stack=1048576 is not supported" "$t -Wl,-stack" \
        "$cc" tests/flat/flat1.c -Wl,-stack=1048576 -o "$WORK/r.bin"
    expect_fail "-Wl,-stack-size=1048576 is not supported" \
        "$t -Wl,-stack-size" \
        "$cc" tests/flat/flat1.c -Wl,-stack-size=1048576 -o "$WORK/r.bin"
    expect_fail "-Wl,-z,stack-size is not supported" \
        "$t -Wl,-z,stack-size" \
        "$cc" tests/flat/flat1.c -Wl,-z,stack-size=1048576 -o "$WORK/r.bin"
    expect_fail "-Wl,-z,now is not supported" "$t -Wl,-z,now" \
        "$cc" tests/flat/flat1.c -Wl,-z,now -o "$WORK/r.bin"

    # hosted runtimes the target does not ship
    expect_fail "-pthread is not supported" "$t -pthread" \
        "$cc" -pthread tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "-b is not supported" "$t -b" \
        "$cc" -b tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "-bt is not supported" "$t -bt" \
        "$cc" -bt tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "-ftest-coverage is not supported" \
        "$t -ftest-coverage" \
        "$cc" -ftest-coverage tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "-fasynchronous-unwind-tables is not supported" \
        "$t -fasynchronous-unwind-tables" \
        "$cc" -fasynchronous-unwind-tables tests/flat/flat1.c \
        -o "$WORK/r.bin"

    # the option table's compatibility entries, silently
    # swallowed on hosted targets, are refused by name here
    expect_fail "option '-arch' is not supported" "$t -arch" \
        "$cc" -arch x86_64 tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "option '-C' is not supported" "$t -C" \
        "$cc" -C tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "option '--param' is not supported" "$t --param" \
        "$cc" --param foo=1 tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "option '-pedantic' is not supported" "$t -pedantic" \
        "$cc" -pedantic tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "option '-pie' is not supported" "$t -pie" \
        "$cc" -pie tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "option '-no-pie' is not supported" "$t -no-pie" \
        "$cc" -no-pie tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "option '-pipe' is not supported" "$t -pipe" \
        "$cc" -pipe tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "option '-s' is not supported" "$t -s" \
        "$cc" -s tests/flat/flat1.c -o "$WORK/r.bin"
    expect_fail "option '-traditional' is not supported" \
        "$t -traditional" \
        "$cc" -traditional tests/flat/flat1.c -o "$WORK/r.bin"
}

# ----------------------------------------------------------------
# per-target run: zero options + the class (a) battery.
#   $1 triple  $2 default base  $3 default char result (0/1)
#   $4 char flip flag  $5 char flip result  $6 valid -march
#   $7 -dumpmachine architecture needle
#   $8.. runner words for the cross harnesses (empty on x86_64)
run_target() {
    local triple=$1 defbase=$2 charexp=$3 flipflag=$4 flipexp=$5 march=$6
    local machine=$7
    shift 7
    local cc=$DISTROOT/dist/$triple/bin/tinyc
    local w=$WORK/$triple
    mkdir -p "$w"
    [ -x "$cc" ] || { say_fail "$triple: no dist compiler at $cc"; return; }

    # runhi: run an image linked at the default base, through
    # the high-linked harness (or the hosted one on x86_64).
    # runmv: run an image moved to 0x10000000, through the
    # default-base harness.  The qemu prefix, if any, is
    # captured first - the helpers are shell functions and
    # would otherwise see their own arguments.
    local QPREFIX=("$@")
    if [ "$triple" = x86_64-none ]; then
        runhi() { "$WORK/harness-x86_64" "$1" "$defbase" "$2"; }
        runmv() { "$WORK/harness-x86_64" "$1" 0x10000000 "$2"; }
    elif [ "$triple" = aarch64-none ]; then
        runhi() { "${QPREFIX[@]}" "$WORK/harness-aarch64-hi" "$1" "$defbase" "$2"; }
        runmv() { "${QPREFIX[@]}" "$WORK/harness-aarch64" "$1" 0x10000000 "$2"; }
    else
        runhi() { "${QPREFIX[@]}" "$WORK/harness-riscv64-hi" "$1" "$defbase" "$2"; }
        runmv() { "${QPREFIX[@]}" "$WORK/harness-riscv64" "$1" 0x10000000 "$2"; }
    fi

    # ---- 1. zero options: source file and -o only ----------
    if "$cc" tests/flat/flat1.c -o "$w/zero.bin" 2>"$w/zero.err"; then
        if runhi "$w/zero.bin" 361 >/dev/null 2>&1; then
            say_ok "$triple: zero-option image boots at $defbase"
        else
            say_fail "$triple: zero-option image did not run"
        fi
    else
        say_fail "$triple: zero-option compile failed: $(cat "$w/zero.err")"
    fi

    # ---- class (a), behavioral ------------------------------
    # image base, both spellings
    if "$cc" tests/flat/flat1.c -Wl,-Ttext=0x10000000 -o "$w/mv1.bin" \
            2>/dev/null && runmv "$w/mv1.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -Wl,-Ttext= moves the base"
    else
        say_fail "$triple: -Wl,-Ttext= case"
    fi
    if "$cc" tests/flat/flat1.c -Wl,-image-base=0x10000000 \
            -o "$w/mv2.bin" 2>/dev/null \
            && runmv "$w/mv2.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -Wl,-image-base= moves the base"
    else
        say_fail "$triple: -Wl,-image-base= case"
    fi

    # -nostdlib with the entry contract on the moved base
    if "$cc" -nostdlib tests/flat/nostdlib_ok.c \
            -Wl,-Ttext=0x10000000 -o "$w/nsd.bin" 2>/dev/null \
            && runmv "$w/nsd.bin" 7 >/dev/null 2>&1; then
        say_ok "$triple: -nostdlib image runs"
    else
        say_fail "$triple: -nostdlib case"
    fi

    # -D / -U decide the result value
    if "$cc" tests/flat/param_ret.c -DPARAM_VALUE=42 -o "$w/d.bin" \
            2>/dev/null && runhi "$w/d.bin" 42 >/dev/null 2>&1; then
        say_ok "$triple: -D sets the macro"
    else
        say_fail "$triple: -D case"
    fi
    if "$cc" tests/flat/param_ret.c -DPARAM_VALUE=42 -UPARAM_VALUE \
            -o "$w/u.bin" 2>/dev/null \
            && runhi "$w/u.bin" 0 >/dev/null 2>&1; then
        say_ok "$triple: -U removes the macro"
    else
        say_fail "$triple: -U case"
    fi
    if "$cc" tests/flat/param_ret.c -Wp,-DPARAM_VALUE=9 -o "$w/wp.bin" \
            2>/dev/null && runhi "$w/wp.bin" 9 >/dev/null 2>&1; then
        say_ok "$triple: -Wp, passes the option through"
    else
        say_fail "$triple: -Wp, case"
    fi

    # include paths: -I, -isystem, -include
    if "$cc" tests/flat/param_inc.c -I tests/flat/paraminc \
            -o "$w/i.bin" 2>/dev/null \
            && runhi "$w/i.bin" 7 >/dev/null 2>&1; then
        say_ok "$triple: -I finds the header"
    else
        say_fail "$triple: -I case"
    fi
    if "$cc" tests/flat/param_inc.c -isystem tests/flat/paraminc \
            -o "$w/is.bin" 2>/dev/null \
            && runhi "$w/is.bin" 7 >/dev/null 2>&1; then
        say_ok "$triple: -isystem finds the header"
    else
        say_fail "$triple: -isystem case"
    fi
    if "$cc" tests/flat/param_noinc.c -I tests/flat/paraminc \
            -include paramval.h -o "$w/inc.bin" 2>/dev/null \
            && runhi "$w/inc.bin" 7 >/dev/null 2>&1; then
        say_ok "$triple: -include pulls the header in"
    else
        say_fail "$triple: -include case"
    fi

    # libraries: -ar builds the archive (the archive tool is
    # part of the exercised surface), -L/-l and the -Wl,
    # spellings resolve it
    if "$cc" -c tests/flat/param_lib.c -o "$w/param_lib.o" 2>/dev/null \
            && "$cc" -ar rcs "$w/libparam.a" "$w/param_lib.o" \
            && "$cc" tests/flat/param_libmain.c -L "$w" -lparam \
                -o "$w/l.bin" 2>/dev/null \
            && runhi "$w/l.bin" 5 >/dev/null 2>&1; then
        say_ok "$triple: -ar + -L/-l link and run"
    else
        say_fail "$triple: -L/-l case"
    fi
    if "$cc" tests/flat/param_libmain.c "-Wl,-L,$w" -Wl,-l,param \
            -o "$w/lw.bin" 2>/dev/null \
            && runhi "$w/lw.bin" 5 >/dev/null 2>&1; then
        say_ok "$triple: -Wl,-L,/-l, link and run"
    else
        say_fail "$triple: -Wl,-L,/-l, case"
    fi

    # -Wl,-nostdlib really controls the baked library path:
    # with it, -ltcc1 is no longer found; without it, it is
    if "$cc" tests/flat/flat1.c -ltcc1 -o "$w/t1.bin" 2>/dev/null; then
        say_ok "$triple: -ltcc1 resolves by default"
    else
        say_fail "$triple: -ltcc1 default resolution"
    fi
    expect_fail "library 'tcc1' not found" \
        "$triple: -Wl,-nostdlib drops the baked library path" \
        "$cc" tests/flat/flat1.c -Wl,-nostdlib -ltcc1 -o "$w/t2.bin"

    # -c produces a relocatable object; the object links on
    if "$cc" -c tests/flat/flat1.c -o "$w/f.o" 2>/dev/null \
            && readelf -h "$w/f.o" 2>/dev/null | grep -q "REL" \
            && "$cc" "$w/f.o" -o "$w/fo.bin" 2>/dev/null \
            && runhi "$w/fo.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -c object links and runs"
    else
        say_fail "$triple: -c case"
    fi

    # -g is real for object output: debug sections appear
    if "$cc" -c tests/flat/flat1.c -g -o "$w/g.o" 2>/dev/null \
            && readelf -S "$w/g.o" 2>/dev/null \
                | grep -qE '\.stab|\.debug'; then
        say_ok "$triple: -g -c emits debug sections"
    else
        say_fail "$triple: -g -c case"
    fi

    # -r partially links two units into one object
    if "$cc" -c tests/flat/param_wa.c -o "$w/wa.o" 2>/dev/null \
            && "$cc" -r "$w/param_lib.o" "$w/wa.o" -o "$w/merged.o" \
                2>/dev/null \
            && "$cc" tests/flat/param_libmain.c "$w/merged.o" \
                -o "$w/r.bin" 2>/dev/null \
            && runhi "$w/r.bin" 5 >/dev/null 2>&1; then
        say_ok "$triple: -r partial link works"
    else
        say_fail "$triple: -r case"
    fi

    # -Wl,-whole-archive pulls an unreferenced member in
    if "$cc" -ar rcs "$w/libwa.a" "$w/wa.o" \
            && "$cc" tests/flat/param_wa_main.c -L "$w" -lwa \
                -o "$w/wa0.bin" 2>/dev/null \
            && ! grep -aq "TINYC-WA-MARKER" "$w/wa0.bin" \
            && "$cc" tests/flat/param_wa_main.c -Wl,-whole-archive \
                -L "$w" -lwa -Wl,-no-whole-archive \
                -o "$w/wa1.bin" 2>/dev/null \
            && grep -aq "TINYC-WA-MARKER" "$w/wa1.bin"; then
        say_ok "$triple: -Wl,-whole-archive pulls the member in"
    else
        say_fail "$triple: -Wl,-whole-archive case"
    fi

    # -Wl,-oformat=binary is the one format there is
    if "$cc" tests/flat/flat1.c -Wl,-oformat=binary -o "$w/of.bin" \
            2>/dev/null && runhi "$w/of.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -Wl,-oformat=binary works"
    else
        say_fail "$triple: -Wl,-oformat=binary case"
    fi

    # -static: the image is static by construction
    if "$cc" -static tests/flat/flat1.c -o "$w/st.bin" 2>/dev/null \
            && runhi "$w/st.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -static image runs"
    else
        say_fail "$triple: -static case"
    fi

    # -std: __STDC_VERSION__ follows the selected spelling
    if "$cc" tests/flat/param_std.c -o "$w/std0.bin" 2>/dev/null \
            && runhi "$w/std0.bin" 99 >/dev/null 2>&1 \
            && "$cc" -std=c11 tests/flat/param_std.c -o "$w/std1.bin" \
                2>/dev/null \
            && runhi "$w/std1.bin" 11 >/dev/null 2>&1; then
        say_ok "$triple: -std=c11 raises __STDC_VERSION__"
    else
        say_fail "$triple: -std case"
    fi

    # -O: the level is recorded; __OPTIMIZE__ follows it
    if "$cc" tests/flat/param_opt.c -o "$w/o0.bin" 2>/dev/null \
            && runhi "$w/o0.bin" 0 >/dev/null 2>&1 \
            && "$cc" -O2 tests/flat/param_opt.c -o "$w/o2.bin" \
                2>/dev/null \
            && runhi "$w/o2.bin" 1 >/dev/null 2>&1; then
        say_ok "$triple: -O2 defines __OPTIMIZE__"
    else
        say_fail "$triple: -O case"
    fi

    # char signedness: the target default, then the flip flag
    if "$cc" tests/flat/param_char.c -o "$w/ch0.bin" 2>/dev/null \
            && runhi "$w/ch0.bin" "$charexp" >/dev/null 2>&1 \
            && "$cc" "$flipflag" tests/flat/param_char.c \
                -o "$w/ch1.bin" 2>/dev/null \
            && runhi "$w/ch1.bin" "$flipexp" >/dev/null 2>&1; then
        say_ok "$triple: char signedness default + $flipflag"
    else
        say_fail "$triple: char signedness case"
    fi

    # -fcommon moves a tentative definition into COMMON
    if "$cc" -c tests/flat/param_common_b.c -o "$w/cb0.o" 2>/dev/null \
            && ! readelf -s "$w/cb0.o" 2>/dev/null \
                | grep param_shared | grep -q COM \
            && "$cc" -fcommon -c tests/flat/param_common_b.c \
                -o "$w/cb1.o" 2>/dev/null \
            && readelf -s "$w/cb1.o" 2>/dev/null \
                | grep param_shared | grep -q COM; then
        say_ok "$triple: -fcommon emits a COMMON symbol"
    else
        say_fail "$triple: -fcommon case"
    fi

    # -fleading-underscore prefixes emitted symbols
    if "$cc" -c tests/flat/param_lib.c -o "$w/lu0.o" 2>/dev/null \
            && readelf -s "$w/lu0.o" 2>/dev/null \
                | grep -q " param_lib_fn" \
            && "$cc" -fleading-underscore -c tests/flat/param_lib.c \
                -o "$w/lu1.o" 2>/dev/null \
            && readelf -s "$w/lu1.o" 2>/dev/null \
                | grep -q "_param_lib_fn"; then
        say_ok "$triple: -fleading-underscore prefixes symbols"
    else
        say_fail "$triple: -fleading-underscore case"
    fi

    # dollar identifiers: on by default, -fno- turns them off
    printf 'int main(void) { int a$b = 6; return a$b; }\n' > "$w/dol.c"
    if "$cc" "$w/dol.c" -o "$w/dol.bin" 2>/dev/null \
            && runhi "$w/dol.bin" 6 >/dev/null 2>&1; then
        say_ok "$triple: dollar identifiers on by default"
    else
        say_fail "$triple: dollar identifier default case"
    fi
    expect_fail "error" "$triple: -fno-dollars-in-identifiers" \
        "$cc" -fno-dollars-in-identifiers "$w/dol.c" -o "$w/dol2.bin"

    # the no- forms of the refused -f switches state what the
    # target always does, and are honored
    if "$cc" -fno-asynchronous-unwind-tables tests/flat/flat1.c \
            -o "$w/nu.bin" 2>/dev/null \
            && runhi "$w/nu.bin" 361 >/dev/null 2>&1 \
            && "$cc" -fno-test-coverage tests/flat/flat1.c \
                -o "$w/nc.bin" 2>/dev/null \
            && runhi "$w/nc.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -fno-asynchronous-unwind-tables / -fno-test-coverage honored"
    else
        say_fail "$triple: -fno- forms case"
    fi

    # front-end -f switches with no flat-specific consumer
    # distinction compile and run like anywhere else
    if "$cc" -fms-extensions -fgnu89-inline tests/flat/flat1.c \
            -o "$w/fe.bin" 2>/dev/null \
            && runhi "$w/fe.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -fms-extensions / -fgnu89-inline compile and run"
    else
        say_fail "$triple: front-end -f switches case"
    fi

    # -march: a valid string is accepted, a bogus one refused
    # by name (the parser is the target's own)
    if "$cc" -march="$march" tests/flat/flat1.c -o "$w/ma.bin" \
            2>/dev/null && runhi "$w/ma.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -march=$march accepted"
    else
        say_fail "$triple: -march valid case"
    fi
    expect_fail "unknown -march" "$triple: -march=bogus refused" \
        "$cc" -march=bogus tests/flat/flat1.c -o "$w/ma2.bin"

    # -m64 is the only width there is; it compiles
    if "$cc" -m64 tests/flat/flat1.c -o "$w/m64.bin" 2>/dev/null \
            && runhi "$w/m64.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -m64 compiles and runs"
    else
        say_fail "$triple: -m64 case"
    fi

    # diagnostics: the implicit-declaration warning is on by
    # default, -w silences it, -Werror makes it fatal
    local wout
    wout=$("$cc" tests/flat/param_impl.c -o "$w/wi.bin" 2>&1)
    if printf '%s' "$wout" | grep -q "implicit declaration" \
            && runhi "$w/wi.bin" 3 >/dev/null 2>&1; then
        say_ok "$triple: warnings on by default"
    else
        say_fail "$triple: default warning case"
    fi
    wout=$("$cc" -w tests/flat/param_impl.c -o "$w/wi2.bin" 2>&1)
    if [ -z "$wout" ]; then
        say_ok "$triple: -w silences warnings"
    else
        say_fail "$triple: -w case: $wout"
    fi
    expect_fail "implicit declaration" "$triple: -Werror is fatal" \
        "$cc" -Werror tests/flat/param_impl.c -o "$w/wi3.bin"

    # -E preprocesses; -P drops the line markers
    local nmarks nmarks_p
    nmarks=$("$cc" -E tests/flat/flat1.c 2>/dev/null | grep -c '^# ')
    nmarks_p=$("$cc" -E -P tests/flat/flat1.c 2>/dev/null \
        | grep -c '^# ')
    if [ "$nmarks" -gt 0 ] && [ "$nmarks_p" -eq 0 ] \
            && "$cc" -E tests/flat/param_ret.c 2>/dev/null \
                | grep -q "return 0;"; then
        say_ok "$triple: -E preprocesses, -P drops line markers"
    else
        say_fail "$triple: -E/-P case (marks=$nmarks/$nmarks_p)"
    fi

    # dependency generation: -MMD/-MF writes the file, -MP
    # adds the phony header lines
    if "$cc" -MMD -MF "$w/dep.d" -c tests/flat/flat1.c \
            -o "$w/dep.o" 2>/dev/null \
            && grep -q "flat1.c" "$w/dep.d" \
            && "$cc" -MMD -MF "$w/dep2.d" -MP -c \
                tests/flat/param_inc.c -I tests/flat/paraminc \
                -o "$w/dep2.o" 2>/dev/null \
            && grep -q "paramval.h:" "$w/dep2.d"; then
        say_ok "$triple: -MMD/-MF/-MP dependency files"
    else
        say_fail "$triple: dependency generation case"
    fi

    # -nostdinc drops the baked include paths too
    expect_fail "include file 'stdint.h' not found" \
        "$triple: -nostdinc drops baked include paths" \
        "$cc" -nostdinc tests/flat/flat1.c -o "$w/ni.bin"
    if "$cc" -nostdinc -I tests/flat/paraminc \
            tests/flat/param_inc.c -o "$w/ni2.bin" 2>/dev/null \
            && runhi "$w/ni2.bin" 7 >/dev/null 2>&1; then
        say_ok "$triple: -nostdinc with an explicit -I still works"
    else
        say_fail "$triple: -nostdinc + -I case"
    fi

    # -B selects the runtime directory: a bad one fails on the
    # start object by name, the real one works
    expect_fail "file 'flatstart.o' not found" \
        "$triple: -B to a bad directory fails by name" \
        "$cc" -B /nonexistent tests/flat/flat1.c -o "$w/b.bin"
    if "$cc" -B "$DISTROOT/dist/$triple/lib/tcc" \
            tests/flat/flat1.c -o "$w/b2.bin" 2>/dev/null \
            && runhi "$w/b2.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -B to the runtime directory works"
    else
        say_fail "$triple: -B case"
    fi

    # -x says what the input is, whatever its name
    cp tests/flat/flat1.c "$w/prog.txt"
    if "$cc" -x c "$w/prog.txt" -o "$w/x.bin" 2>/dev/null \
            && runhi "$w/x.bin" 361 >/dev/null 2>&1; then
        say_ok "$triple: -x c compiles a .txt source"
    else
        say_fail "$triple: -x case"
    fi

    # informational switches print and exit 0
    if "$cc" -dumpversion 2>/dev/null | grep -q "0.9.28" \
            && "$cc" -dumpmachine 2>/dev/null | grep -q "$machine" \
            && "$cc" -print-search-dirs 2>/dev/null \
                | grep -q "libtcc1" \
            && "$cc" -h </dev/null 2>&1 | grep -qi "usage"; then
        say_ok "$triple: -dumpversion/-dumpmachine/-print-search-dirs/-h"
    else
        say_fail "$triple: informational switches case"
    fi
    if "$cc" -v tests/flat/flat1.c -o "$w/v.bin" 2>&1 \
            | grep -q "tcc version"; then
        say_ok "$triple: -v prints the version banner"
    else
        say_fail "$triple: -v case"
    fi
    if "$cc" -bench tests/flat/flat1.c -o "$w/be.bin" 2>&1 \
            | grep -q "lines"; then
        say_ok "$triple: -bench prints compile statistics"
    else
        say_fail "$triple: -bench case"
    fi
    if "$cc" -E -dM tests/flat/flat1.c 2>/dev/null \
            | grep -q "__STDC__"; then
        say_ok "$triple: -dM dumps the predefined macros"
    else
        say_fail "$triple: -dM case"
    fi
}

run_target x86_64-none 0x400000 0 -funsigned-char 1 x86-64 x86_64
run_target aarch64-none 0x400000 1 -fsigned-char 0 armv8-a aarch64 \
    "$QEMU_AARCH64"
run_target riscv64-none 0x10000 1 -fsigned-char 0 rv64gc riscv64 \
    "$QEMU_RISCV64"

refusal_battery "$DISTROOT/dist/x86_64-none/bin/tinyc" x86_64-none
refusal_battery "$DISTROOT/dist/aarch64-none/bin/tinyc" aarch64-none
refusal_battery "$DISTROOT/dist/riscv64-none/bin/tinyc" riscv64-none

# ----------------------------------------------------------------
# x86_64-only extras: -march feature macros, -mno-sse, and the
# API side of the ledger.
CCX=$DISTROOT/dist/x86_64-none/bin/tinyc
if [ "$($CCX -E -dM tests/flat/flat1.c 2>/dev/null \
        | grep -c __AVX2__)" -eq 0 ] \
        && [ "$($CCX -march=x86-64-v3 -E -dM tests/flat/flat1.c \
            2>/dev/null | grep -c __AVX2__)" -eq 1 ]; then
    say_ok "x86_64-none: -march=x86-64-v3 defines __AVX2__"
else
    say_fail "x86_64-none: -march feature macro case"
fi
if [ "$($CCX -E -dM tests/flat/flat1.c 2>/dev/null \
        | grep -c __SSE2__)" -eq 1 ] \
        && [ "$($CCX -mno-sse -E -dM tests/flat/flat1.c 2>/dev/null \
            | grep -c __SSE2__)" -eq 0 ]; then
    say_ok "x86_64-none: -mno-sse drops __SSE2__"
else
    say_fail "x86_64-none: -mno-sse case"
fi
if "$CCX" -ms-bitfields tests/flat/flat1.c -o "$WORK/msb.bin" \
        2>/dev/null \
        && "$WORK/harness-x86_64" "$WORK/msb.bin" 0x400000 361 \
            >/dev/null 2>&1; then
    say_ok "x86_64-none: -ms-bitfields compiles and runs"
else
    say_fail "x86_64-none: -ms-bitfields case"
fi

# ---- API battery (x86_64-none) ---------------------------------
# A libtcc with the none target's defines, linked from the same
# staged source tree the dist compiler itself is built from
# (build/work/x86_64-none/src: the vendor sources with the
# build's own main-entry transformation applied), with the
# command-line main renamed away, plus the IO layer.  The
# staged tree's generated config.h supplies CONFIG_TCCDIR, so
# {B} resolves to this dist exactly as it does inside the
# shipped compiler.
SRCDIR=$DISTROOT/work/x86_64-none/src
if [ -f "$SRCDIR/config.h" ]; then
    if gcc -O2 -Dmain=tinyc_cli_main -DTCC_TARGET_X86_64 \
            -DTARGETOS_NONE=1 \
            '-DCONFIG_TCC_CRTPREFIX="{B}"' \
            '-DCONFIG_TCC_LIBPATHS="{B}"' \
            '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include:{B}/include-libc"' \
            -I "$SRCDIR" -I core \
            -c "$SRCDIR/tcc.c" -o "$WORK/amalgam.o" \
            2>"$WORK/amalgam.err" \
            && gcc -O2 -I core -c core/tcc_io.c \
                -o "$WORK/tcc_io.o" 2>>"$WORK/amalgam.err" \
            && gcc -O2 -I "$SRCDIR" \
                tests/flat/api_param_test.c "$WORK/amalgam.o" \
                "$WORK/tcc_io.o" -o "$WORK/api_param_test" \
                -ldl -lm -lpthread 2>>"$WORK/amalgam.err"; then
        if "$WORK/api_param_test" "$ROOT/tests/flat/paraminc" \
                "$ROOT/tests/flat/param_inc.c" "$WORK/api.bin" \
                && "$WORK/harness-x86_64" "$WORK/api.bin" 0x400000 7 \
                    >/dev/null 2>&1; then
            say_ok "api: parameter ledger holds through the setters"
        else
            say_fail "api: api_param_test run failed"
        fi
    else
        say_fail "api: test build failed: $(cat "$WORK/amalgam.err")"
    fi
else
    say_fail "api: no generated config.h under $SRCDIR (build the dists first)"
fi

if [ $FAIL -ne 0 ]; then
    echo "flat param tests: FAILURES"
    exit 1
fi
echo "flat param tests: all passed"
