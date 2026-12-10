#!/bin/bash
# Build the TinyC dual-form kernel matrix.
#
# Usage: ./build.sh [triple ...]
# With no arguments the full matrix is built. Hosts and targets are
# 64-bit only. The dual-form files produced here run on the build
# host (a Linux host); each one is a TCC whose target is its triple
# (upstream TCC is one binary per target):
#
#   x86_64-linux-gnu        native when the host is x86_64, else cross
#   aarch64-linux-gnu       native when the host is aarch64, else cross
#   riscv64-linux-gnu       cross, glibc sysroot in /usr/riscv64-linux-gnu
#   x86_64-w64-mingw32      cross, PE output (upstream x86_64-win32 target)
#   aarch64-linux-android   cross, bundled bionic headers (vendor-android/)
#   x86_64-linux-android    native when the host is x86_64, else cross
#
# A linux-gnu target whose CPU matches the build host is built in
# native mode; any other linux-gnu target is built in cross mode.
# Either way the dist bundles the target's glibc header tree and
# crt objects (vendor-glibc/), and the dual-form file's baked
# search paths take headers and crt objects from the bundle. The
# programs it compiles link the system libc.so.6 / libm.so.6
# dynamically: the bundle carries libc.so / libm.so linker scripts
# that resolve to those runtime files, so no libc development
# package is needed on the machine running the compiler. The same
# rule picks the compiler for the host variants below.
#
# The Darwin targets (arm64-apple-darwin, x86_64-apple-darwin) are
# built here like the other cross targets: the dual-form file runs
# on this (Linux) host and targets Mach-O (see build_darwin). The
# Darwin HOST variant - a dual-form file that itself runs on macOS
# (Mach-O executable with an embedded dylib segment, see the design
# doc) - is a different artifact, built only on a macOS host
# (mac-test-bundle/build-mac.sh).
#
# Host variants (the dual-form file compiled to RUN on another host,
# target == host) are built with the "host" subcommand:
#
#   ./build.sh host [host-triple ...]
#
# Supported here: the two linux-gnu triples and x86_64-w64-mingw32.
# A Linux variant whose CPU matches the build host is compiled with
# the host compiler; any other Linux variant with the <triplet>-gcc
# cross compiler (the binary is a native-configured TCC for that
# machine, verified under qemu-user). The MinGW variant uses a MinGW cross gcc; the
# recipe's CC can be overridden with TINYC_MINGW_CC, e.g. plain gcc
# on a Windows runner. Host variants land in build/dist-host/<triple>/
# with the same internal layout as build/dist plus a manifest that
# records host, target (== host) and how the build was produced.
#
# A Windows host that targets every triple (not just its own) is
# built with the "host-win" subcommand:
#
#   ./build.sh host-win [target-triple ...]
#
# One PE dual-form compiler per target, all with host
# x86_64-w64-mingw32: the native win32 triple reuses build_host_mingw,
# every other triple uses build_host_mingw_for with the target defines
# and baked search paths of the Linux dist for that target family.
# The dists land in build/dist-host/<triple>/ with the same internal
# layout as build/dist/<triple>/, plus bin/ companions so the .exe
# also works when run directly. The MinGW C compiler is
# TINYC_MINGW_CC (default x86_64-w64-mingw32-gcc).
#
# The full body set for a Linux host (one compiler body per
# target, each compiled with the host's cross C compiler) is
# built with the "crosshost" subcommand:
#
#   ./build.sh crosshost [linux-host-triple]
#
# The dists land in build/dist-crosshost/<host>/<triple>/.
#
# Target-side content is single-source: the dist builders above
# build each target's files once into build/dist/<triple>, and
# the host, host-win and crosshost builds stage those files from
# there instead of compiling them again (see stage_target_tree).
# TINYC_TARGET_CONTENT overrides the directory staged from.
#
# Each triple lands in build/dist/<triple>/ with the layout:
#   bin/tinyc            dual-form file (executable + dlopen-able)
#   include/             libtcc.h, tinyc_io.h
#   lib/tcc/libtcc1.a    target runtime library
#   lib/tcc/include/     TCC builtin headers
#   lib/tcc/include-libc/  libc headers: glibc (linux-gnu triples),
#                        bionic (android triples)
# The none dists additionally carry the compiler library built
# to run in the flat environment itself (see build_flatlib):
#   lib/tcc/libtcc.a     the library for the dist's own target
#   lib/tcc/targets/<T>/ the library for each other target T,
#                        with T's sysroot under sysroot/
#   lib/tcc/libc/        glibc crt objects + libc.so/libm.so linker
#                        scripts (linux-gnu triples); bionic crt
#                        objects + libc/libm/libdl link-time stubs
#                        (android triples)
#   manifest.json        target, isa baseline, file locations
# The Windows variant keeps its support files under lib/tcc/win32/
# (include/ + lib/), mirroring upstream's win32 layout.
set -e
cd "$(dirname "$0")"
ROOT=$PWD

# Build host CPU (x86_64 | aarch64 | riscv64 on the Linux hosts this
# script supports); drives the native/cross choice described above.
HOST_ARCH=$(uname -m)

ALL="x86_64-linux-gnu aarch64-linux-gnu riscv64-linux-gnu x86_64-w64-mingw32 aarch64-linux-android x86_64-linux-android arm64-apple-darwin x86_64-apple-darwin wasm32-wasi x86_64-none aarch64-none riscv64-none"
if [ $# -gt 0 ]; then TRIPLES="$*"; else TRIPLES="$ALL"; fi

ANDROID_API=${TINYC_ANDROID_API:-30}
# The NDK release vendor-android/ was collected from; the android
# dists bundle its headers and link inputs, so building or running
# the android compilers needs no NDK on the machine.
ANDROID_NDK_VER=r26d
VER=$(cat vendor-tinycc/VERSION)

# Stack hardening for the binaries this script builds with a
# host compiler — the dual-form bodies and host variants
# compiled directly below (which take $STACK_FLAGS on their
# command lines) and every configure+make tree (whose CFLAGS
# the export sets; upstream configure otherwise defaults to a
# plain "-Wall -O2"). -fstack-clash-protection probes each
# stack frame page by page as it is allocated, so a frame too
# large for the remaining stack faults on the guard page
# instead of jumping over it and writing into whatever memory
# lies below the stack. -fstack-protector-strong plants a
# canary in frames holding local arrays or address-taken
# locals, so a write past such a frame aborts through
# __stack_chk_fail before the corrupted frame is used. A
# compiler that does not implement one of the two for a
# target drops it with a warning rather than failing the
# build (clang drops clash protection for Mach-O targets and
# keeps the protector; the MinGW driver accepts both and the
# clash probes are the PE chkstk mechanism Windows already
# applies). The flags stop at this script's own compiles:
# the code TCC compiles for a target takes its flag set from
# tools/ (the bundled libraries and libtcc1 objects), where
# the self-containment contract admits the clash probes but
# not the canary's runtime references.
STACK_FLAGS="-fstack-protector-strong -fstack-clash-protection"
export CFLAGS="-Wall -O2 $STACK_FLAGS"

# URL add surfaces (core/tcc_url.c): compiler binaries carry
# the feature whenever a host-flavoured libcurl + mbedTLS set
# (tools/build_host_libs.sh, the vendored libraries in the
# flavour that runs inside the compiler process) exists for the
# host the binary runs on: a Linux host's own toolchain, the
# aarch64 cross compiler (aarch64 host variants and crosshost
# bodies), the MinGW host build, and the macOS host build
# (mac-test-bundle/build-mac.sh). The emscripten builds compile
# the hooks out (TINYC_HAVE_URL undefined); the browser package
# provides the same surface from its JavaScript glue instead.
ensure_host_url_libs() {
    if [ ! -f "$ROOT/build/host-libs/libcurl.a" ]; then
        bash "$ROOT/tools/build_host_libs.sh" >&2
    fi
}
host_url_flags() {
    ensure_host_url_libs
    printf '%s' "-DTINYC_HAVE_URL -I$ROOT/vendor-curl/include $ROOT/core/tcc_url.c $ROOT/build/host-libs/libcurl.a $ROOT/build/host-libs/libmbedtls.a $ROOT/build/host-libs/libmbedx509.a $ROOT/build/host-libs/libmbedcrypto.a"
}
ensure_aarch64_url_libs() {
    if [ ! -f "$ROOT/build/host-libs-aarch64/libcurl.a" ]; then
        CC=aarch64-linux-gnu-gcc AR=aarch64-linux-gnu-ar \
        HOST_LIBS_OUT="$ROOT/build/host-libs-aarch64" \
            bash "$ROOT/tools/build_host_libs.sh" >&2
    fi
}
aarch64_url_flags() {
    ensure_aarch64_url_libs
    printf '%s' "-DTINYC_HAVE_URL -I$ROOT/vendor-curl/include $ROOT/core/tcc_url.c $ROOT/build/host-libs-aarch64/libcurl.a $ROOT/build/host-libs-aarch64/libmbedtls.a $ROOT/build/host-libs-aarch64/libmbedx509.a $ROOT/build/host-libs-aarch64/libmbedcrypto.a"
}
# The MinGW host flavour: windows-family configuration, built
# with the same compiler the host build itself uses (the MinGW
# cross compiler here, or a native Windows gcc when
# TINYC_MINGW_CC names one).
ensure_mingw_url_libs() {
    local MINGW_CC=${TINYC_MINGW_CC:-x86_64-w64-mingw32-gcc}
    if [ ! -f "$ROOT/build/host-libs-mingw/libcurl.a" ]; then
        CC=$MINGW_CC AR=${MINGW_CC%gcc}ar \
        HOST_LIBS_CFG="$ROOT/libs-config/windows" \
        HOST_LIBS_OUT="$ROOT/build/host-libs-mingw" \
            bash "$ROOT/tools/build_host_libs.sh" >&2
    fi
}
mingw_url_flags() {
    ensure_mingw_url_libs
    printf '%s' "-DTINYC_HAVE_URL -DCURL_STATICLIB -I$ROOT/vendor-curl/include $ROOT/core/tcc_url.c $ROOT/build/host-libs-mingw/libcurl.a $ROOT/build/host-libs-mingw/libmbedtls.a $ROOT/build/host-libs-mingw/libmbedx509.a $ROOT/build/host-libs-mingw/libmbedcrypto.a -lws2_32 -lbcrypt -lpthread"
}
# The same wiring split for builds that compile their objects
# separately (build_host_mingw_for): the define for the unity
# compile, the archives for the link.
mingw_url_defines() {
    printf '%s' "-DTINYC_HAVE_URL -DCURL_STATICLIB -I$ROOT/vendor-curl/include"
}
mingw_url_libs() {
    ensure_mingw_url_libs
    printf '%s' "$ROOT/build/host-libs-mingw/libcurl.a $ROOT/build/host-libs-mingw/libmbedtls.a $ROOT/build/host-libs-mingw/libmbedx509.a $ROOT/build/host-libs-mingw/libmbedcrypto.a -lws2_32 -lbcrypt -lpthread"
}

# Optimizing-compiler resolution (tinyc_opt_cc) and the
# libtcc1 C-object rebuild helpers (libtcc1_recompile,
# opt_swap_object) for the bundled code TCC compiles without
# optimization passes.
. "$ROOT/tools/opt-cc.sh"

# Output formats per backend family, verified against the upstream
# sources (libtcc.h TCC_OUTPUT_*; ELF content from the ELF writer,
# COFF/PE content from tccpe.c, archives are ar files; tcc.c
# default_output_name gives .exe/.dll on PE targets and .o for
# object output on every target, a.out for ELF executables). The
# value depends only on the target backend, so the same triple
# carries a byte-identical "outputs" field on every host; it is the
# authority every package manifest copies verbatim
# (tests/check_outputs_consistency.py).
print_outputs() {
    case $1 in
        pe) cat <<'JSON'
  "outputs": {
    "exe": {"format": "PE executable", "ext": ".exe"},
    "obj": {"format": "COFF object", "ext": ".o"},
    "shared": {"format": "PE DLL", "ext": ".dll"},
    "ar": {"format": "ar archive", "ext": ".a"}
  },
JSON
            ;;
        macho) cat <<'JSON'
  "outputs": {
    "exe": {"format": "Mach-O executable", "ext": ""},
    "obj": {"format": "Mach-O object", "ext": ".o"},
    "shared": {"format": "Mach-O dylib", "ext": ".dylib"},
    "ar": {"format": "ar archive", "ext": ".a"}
  },
JSON
            ;;
        wasm) cat <<'JSON'
  "outputs": {
    "module": {"format": "WebAssembly", "ext": ".wasm"}
  },
JSON
            ;;
        flat) cat <<'JSON'
  "outputs": {
    "exe": {"format": "flat binary image", "ext": ".bin"},
    "obj": {"format": "ELF relocatable", "ext": ".o"},
    "ar": {"format": "ar archive", "ext": ".a"}
  },
JSON
            ;;
        *) cat <<'JSON'
  "outputs": {
    "exe": {"format": "ELF executable", "ext": ""},
    "obj": {"format": "ELF relocatable", "ext": ".o"},
    "shared": {"format": "ELF shared object", "ext": ".so"},
    "ar": {"format": "ar archive", "ext": ".a"}
  },
JSON
            ;;
    esac
}

# ISA baselines, verified against the upstream backend sources
# (x86_64-gen.c: xmm used for scalar FP, no ymm/AVX anywhere;
#  arm64-gen.c: scalar FP on the ARMv8.0-A v-register file, no vector
#  instruction emission, no SVE; riscv64-gen.c/-asm.c: no RVV).
# Search paths baked into the linux-gnu dual-form files. {B} is the
# target's lib/tcc directory inside the package sysroot. The bundled
# glibc headers (include-libc) are searched before TCC's builtin
# headers, and the crt objects come from the bundled copies in
# libc/, so compiling a hosted program needs no system header or
# crt file. libc/ also carries libc.so and libm.so linker scripts
# (GROUP entries naming the runtime shared objects); the library
# search continues into the system library directory passed to
# gnu_defs, where the runtime libc.so.6 / libm.so.6 themselves are
# found, so the produced program is an ordinary dynamic ELF whose
# DT_NEEDED names the system libraries.
#
# gnu_defs <system-lib-dir> [path-sep] fills GNU_DEFS for one linux-gnu build.
# The separator between the baked search paths must be the PATHSEP of
# the OS the dual-form file RUNS on, not of the build host: libtcc
# splits these strings on PATHSEP (tcc.h), which is ':' on Unix but
# ';' on Windows. Baking ':' paths into a Windows PE makes the whole
# string one nonexistent path, so the library search finds neither
# libc nor libtcc1.a and the link silently produces an empty file
# (the output stage skips the write once nb_errors is set, while
# tcc_main still exits 0). The default ':' is for the Linux/macOS
# builds; the Windows host dispatch passes ';'. The system library
# directory is a Linux path: it only resolves on a Unix host, so it
# is appended only for the ':' form - and in both of its shapes.
# The same binary runs on the cross-build host (the target's libc
# lives in the cross sysroot /usr/<triple>/lib) and on the target
# host itself (the native multiarch directory /usr/lib/<triple>),
# so both directories are baked: only one of the two exists on any
# machine, and the library search skips the other. Baking only the
# cross directory broke the native host (linux-arm64 run
# 46257453255: the cross-built aarch64 body baked only
# /usr/aarch64-linux-gnu/lib, which does not exist on the arm64
# runner, and the hello link failed with 'libc.so.6 not found').
# The ';' form gains {B}/lib: that is the PE runtime directory
# where the host-win build mirrors libtcc1.a (and runmain.o) next
# to the exe, and the tcc.h PE default ({B}/lib) the -D override
# dropped - without it the library search never looks there
# (windows run 46257453255: 'libtcc1.a not found' on every ELF
# leg although bin/lib/libtcc1.a was staged).
gnu_defs() {
    local sep=${2:-:}
    local libpaths="{B}/libc${sep}{B}"
    if [ "$sep" = ":" ]; then
        libpaths="${libpaths}${sep}$1"
        case "$1" in
            /usr/*/lib)
                local t=${1#/usr/}
                t=${t%/lib}
                libpaths="${libpaths}${sep}/usr/lib/$t"
                ;;
            /usr/lib/*)
                libpaths="${libpaths}${sep}/usr/${1#/usr/lib/}/lib"
                ;;
        esac
    elif [ "$sep" = ";" ]; then
        libpaths="${libpaths}${sep}{B}/lib"
    fi
    GNU_DEFS=(
        "-DCONFIG_TCC_SYSINCLUDEPATHS=\"{B}/include-libc${sep}{B}/include\""
        '-DCONFIG_TCC_CRTPREFIX="{B}/libc"'
        "-DCONFIG_TCC_LIBPATHS=\"${libpaths}\""
    )
}

# --- bundled glibc headers + crt for the linux-gnu targets --------
# vendor-glibc/<triple>/ carries the target's glibc header tree and
# crt objects (LGPL; see vendor-glibc/README.md and the COPYING.LIB
# in each triple directory). add_glibc_to_dist copies them into a
# dist and adds the libc.so / libm.so linker scripts described
# above.
GLIBC_VER=2.39

# add_glibc_to_dist <dist> <triple>   (linux-gnu triples only)
add_glibc_to_dist() {
    local DIST=$1 TRIPLE=$2
    local VDIR=$ROOT/vendor-glibc/$TRIPLE
    if [ ! -d "$VDIR" ]; then
        echo "missing vendored glibc tree: $VDIR" >&2
        exit 1
    fi
    mkdir -p "$DIST/lib/tcc/include-libc" "$DIST/lib/tcc/libc"
    cp -r "$VDIR/include/." "$DIST/lib/tcc/include-libc/"
    cp "$VDIR"/crt/*.o "$DIST/lib/tcc/libc/"
    printf 'GROUP ( libc.so.6 )\n' > "$DIST/lib/tcc/libc/libc.so"
    printf 'GROUP ( libm.so.6 )\n' > "$DIST/lib/tcc/libc/libm.so"
    cp "$VDIR/COPYING.LIB" "$DIST/lib/tcc/libc/"
}

# --- bundled bionic headers + link inputs for the android targets -
# vendor-android/ carries the bundled header set collected from
# the NDK sysroot (the bionic surface at the C / POSIX layer: the
# C standard library, the full POSIX surface and bionic's own
# libc-level extensions, plus the kernel UAPI headers their
# include closure pulls in) and, per
# triple and API level, its crt objects and libc/libm/libdl
# link-time stubs (Apache-2.0 and BSD-style terms; see
# vendor-android/README.md and the NOTICE there).
# add_android_to_dist copies them into a dist, and the android
# dual-form files' baked search paths take headers and crt objects
# from the bundle, so compiling a hosted program needs no NDK on
# the machine running the compiler. The stubs carry the SONAMEs
# libc.so / libm.so / libdl.so, so the produced program is an
# ordinary dynamic ELF whose DT_NEEDED names the system bionic
# libraries, loaded by /system/bin/linker64 at run time.

# add_android_to_dist <dist> <triple>   (android triples only)
add_android_to_dist() {
    local DIST=$1 TRIPLE=$2
    local VDIR=$ROOT/vendor-android
    local LIBSRC=$VDIR/$TRIPLE/$ANDROID_API/lib
    if [ ! -d "$LIBSRC" ]; then
        echo "missing vendored bionic tree: $LIBSRC" >&2
        exit 1
    fi
    mkdir -p "$DIST/lib/tcc/include-libc" "$DIST/lib/tcc/libc"
    cp -r "$VDIR/include/." "$DIST/lib/tcc/include-libc/"
    cp "$LIBSRC"/* "$DIST/lib/tcc/libc/"
    cp "$VDIR/NOTICE" "$DIST/lib/tcc/libc/"
}

ISA_X86_64="x86-64 baseline; scalar floating point via SSE2 (xmm registers); no AVX code generation"
ISA_ARM64="ARMv8.0-A baseline (FP/NEON register file is architectural); scalar FP code generation only, no NEON vector instructions, no SVE"
ISA_RISCV64="RV64GC baseline (I/M/A/F/D/C); no Vector extension (RVV) support"

# add_win32_pthread <SRC>
# The win32 target's pthread surface (win32/include/pthread.h,
# sched.h, semaphore.h) is implemented by win32/lib/pthread.c
# over the Win32 primitives in kernel32; the implementation
# ships statically inside libtcc1.a, which every program
# links, so pthread programs need no extra link flag and no
# runtime DLL beyond the Windows system ones. Compile it with
# the just-built cross compiler - the win32 target's objects
# stay TCC-built (see tools/opt-cc.sh) - and merge it into
# that compiler's libtcc1.a before any dist copy is taken.
add_win32_pthread() {
    local SRC=$1
    local XTCC="$SRC/x86_64-win32-tcc"
    [ -x "$XTCC" ] || XTCC="$SRC/x86_64-win32-tcc.exe"
    "$XTCC" -B"$SRC/win32" -I"$SRC/include" -I"$SRC" \
        -c "$SRC/win32/lib/pthread.c" \
        -o "$SRC/tinyc-win32-pthread.o"
    (cd "$SRC" && ar r "x86_64-win32-libtcc1.a" \
        "tinyc-win32-pthread.o")
    # The C11 threads surface (win32/include/threads.h) is
    # implemented over that pthread by win32/lib/threads.c and
    # ships in the same archive, for the same reason.
    "$XTCC" -B"$SRC/win32" -I"$SRC/include" -I"$SRC" \
        -c "$SRC/win32/lib/threads.c" \
        -o "$SRC/tinyc-win32-threads.o"
    (cd "$SRC" && ar r "x86_64-win32-libtcc1.a" \
        "tinyc-win32-threads.o")
    # The <uchar.h> conversion functions (win32/include/
    # uchar.h) are implemented by win32/lib/uchar.c with its
    # own UTF-8 codec: the target runtime exports none of
    # them.  Same archive, same reason.
    "$XTCC" -B"$SRC/win32" -I"$SRC/include" -I"$SRC" \
        -c "$SRC/win32/lib/uchar.c" \
        -o "$SRC/tinyc-win32-uchar.o"
    (cd "$SRC" && ar r "x86_64-win32-libtcc1.a" \
        "tinyc-win32-uchar.o")
    # The 64i32 find/stat variants (win32/lib/findstat.c)
    # are declared by <io.h>, <wchar.h> and <sys/stat.h>
    # but exported by no runtime DLL: msvcrt exports only
    # the 64-bit-size forms.  The file implements them
    # over those forms.  Same archive, same reason.
    "$XTCC" -B"$SRC/win32" -I"$SRC/include" -I"$SRC" \
        -c "$SRC/win32/lib/findstat.c" \
        -o "$SRC/tinyc-win32-findstat.o"
    (cd "$SRC" && ar r "x86_64-win32-libtcc1.a" \
        "tinyc-win32-findstat.o")
    # The remaining names the win32 headers declare but
    # msvcrt.dll does not export (win32/lib/nolock.c,
    # secure.c, dirent.c, msprintf.c, pglobals.c,
    # loadlib.c, localex.c, timeutil.c, mathx.c,
    # strtox.c, miscx.c, gs.c, fenv.c) are implemented
    # over the entry points and data the DLL does export.
    # Same archive, same reason.
    local name
    for name in nolock secure dirent msprintf pglobals \
            loadlib localex timeutil mathx strtox miscx \
            gs fenv; do
        "$XTCC" -B"$SRC/win32" -I"$SRC/include" -I"$SRC" \
            -c "$SRC/win32/lib/$name.c" \
            -o "$SRC/tinyc-win32-$name.o"
        (cd "$SRC" && ar r "x86_64-win32-libtcc1.a" \
            "tinyc-win32-$name.o")
    done
}

# add_default_libs <triple> <dist>
# Build the bundled default libraries (libcurl, PCRE2, mbedTLS;
# see libs-config/README.md) into the dist's sysroot with the
# target's optimizing C compiler (tinyc_opt_cc in
# tools/opt-cc.sh; tools/build_default_libs.sh fails the
# build where no optimizing compiler is available), except
# the windows family, which is built with the target TCC
# (see tools/build_default_libs.sh), and with
# a TCC that targets <triple> and runs on this machine as the
# archiver: the dist's own binary when it runs here, else the
# matrix dist's binary for the same target, else
# $TINYC_LIBS_TCC when the caller provides one. When no
# runnable target TCC exists the build fails, unless
# TINYC_LIBS_SKIP=1 is set (compiler-only dev builds of
# foreign-host dists), in which case the dist is left without
# the libraries and says so.
add_default_libs() {
    local TRIPLE=$1 DIST=$2 FAMILY
    case $TRIPLE in
        *-linux-gnu)     FAMILY=linux-gnu ;;
        *-linux-android) FAMILY=android ;;
        *-apple-darwin)  FAMILY=darwin ;;
        *-w64-mingw32)   FAMILY=windows ;;
        *) return 0 ;;
    esac
    local cand XTCC=""
    for cand in ${TINYC_LIBS_TCC:-} "$DIST/bin/tinyc" \
                "$ROOT/build/dist/$TRIPLE/bin/tinyc"; do
        [ -n "$cand" ] && [ -x "$cand" ] || continue
        if "$cand" -v </dev/null >/dev/null 2>&1; then XTCC=$cand; break; fi
    done
    if [ -z "$XTCC" ]; then
        if [ "${TINYC_LIBS_SKIP:-}" = 1 ]; then
            echo "WARNING: no runnable $TRIPLE compiler here; " \
                 "$DIST ships without the default libraries" >&2
            return 0
        fi
        echo "error: no runnable $TRIPLE compiler for the default " \
             "libraries (set TINYC_LIBS_SKIP=1 to build without them)" >&2
        exit 1
    fi
    # The compiler-runtime helpers some targets need
    # (tools/compiler-rt-compat.c) join libtcc1.a before the
    # libraries are built: the libraries' undefined-symbol
    # audit counts libtcc1's definitions as provided.
    libtcc1_add_compat "$TRIPLE" "$DIST" "$XTCC"
    bash "$ROOT/tools/build_default_libs.sh" --tcc "$XTCC" \
        --triple "$TRIPLE" --family "$FAMILY" --dist "$DIST"
}

# -------------------------------------------------------------------
# Single-source target content
# -------------------------------------------------------------------
# Target-side content - the sysroot headers, libtcc1.a and
# runmain.o, the bundled default libraries and their licenses,
# the crt and link stubs - is built exactly once per target, by
# the dist builders in this script, into build/dist/<triple>.
# Every other build that ships a target's files (the host
# variants below, the cross-host builds, the macOS bundle build,
# the Android package) stages them from that one build instead
# of compiling them again, so a target's files are
# byte-identical in every host package of a release.
#
# TINYC_TARGET_CONTENT names the directory holding the
# per-target dists to stage from; it defaults to this build's
# own build/dist. CI points it at the one build's output on the
# machines that only test.

tinyc_target_content_dir() {
    echo "${TINYC_TARGET_CONTENT:-$ROOT/build/dist}"
}

# ensure_target_content <triple>
ensure_target_content() {
    local TRIPLE=$1 D
    D=$(tinyc_target_content_dir)
    if [ ! -f "$D/$TRIPLE/manifest.json" ]; then
        echo "error: single-source target content for $TRIPLE" \
             "not found in $D" >&2
        echo "build the target dists first (./build.sh), or set" \
             "TINYC_TARGET_CONTENT to their directory" >&2
        exit 1
    fi
}

# stage_target_tree <triple> <dst-dist>
# Copy the target's include/ and lib/ trees from the
# single-source dist into <dst-dist>; the caller's bin/ and
# manifest.json stay its own.
stage_target_tree() {
    local TRIPLE=$1 DST=$2 D
    D=$(tinyc_target_content_dir)
    ensure_target_content "$TRIPLE"
    rm -rf "$DST/include" "$DST/lib"
    cp -r "$D/$TRIPLE/include" "$DST/include"
    cp -r "$D/$TRIPLE/lib" "$DST/lib"
    echo "  staged target content: $TRIPLE <- $D/$TRIPLE"
}

# stage_target_tree_win <triple> <dst-dist>
# The Windows-host variant layout: libtcc1.a and runmain.o sit
# in lib/tcc/lib/ (where the PE {B} lookup reads them), the
# family trees keep their single-source relative paths.
stage_target_tree_win() {
    local TRIPLE=$1 DST=$2 D CDIST TREE LIBTCC1_REL
    D=$(tinyc_target_content_dir)
    ensure_target_content "$TRIPLE"
    CDIST=$D/$TRIPLE
    rm -rf "$DST/include" "$DST/lib"
    mkdir -p "$DST/lib/tcc"
    cp -r "$CDIST/include" "$DST/include"
    cp -r "$CDIST/lib/tcc/include" "$DST/lib/tcc/include"
    for TREE in include-libc libc lib; do
        if [ -d "$CDIST/lib/tcc/$TREE" ]; then
            cp -r "$CDIST/lib/tcc/$TREE" "$DST/lib/tcc/$TREE"
        fi
    done
    mkdir -p "$DST/lib/tcc/lib"
    if [ "$TRIPLE" != wasm32-wasi ]; then
        LIBTCC1_REL=$(python3 -c \
            "import json,sys; print(json.load(open(sys.argv[1]))['libtcc1'])" \
            "$CDIST/manifest.json")
        cp "$CDIST/$LIBTCC1_REL" "$DST/lib/tcc/lib/libtcc1.a"
        case $TRIPLE in
            *-none)
                # The none targets have no runmain.o (nothing
                # hosted runs there); their extra link inputs are
                # the platform library and the flat start shim.
                cp "$CDIST/lib/tcc/libtinycplat.a" \
                    "$DST/lib/tcc/lib/libtinycplat.a"
                cp "$CDIST/lib/tcc/flatstart.o" \
                    "$DST/lib/tcc/lib/flatstart.o"
                ;;
            *)
                cp "$CDIST/lib/tcc/runmain.o" "$DST/lib/tcc/lib/runmain.o"
                ;;
        esac
    fi
    echo "  staged target content: $TRIPLE <- $CDIST"
}

build_one() {
    local TRIPLE=$1 CT=$2 LIBMODE=$3 TDEFS=$4 ISA=$5
    shift 5
    local DEFS=("$@")
    local DIST=$ROOT/build/dist/$TRIPLE
    local SRC=$ROOT/build/work/$TRIPLE/src

    echo "===== $TRIPLE ====="
    rm -rf "$ROOT/build/work/$TRIPLE" "$DIST"
    mkdir -p "$SRC" "$DIST/bin" "$DIST/include" "$DIST/lib/tcc/include"

    # pristine vendor copy (no build artifacts), patches, IO unit
    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$ROOT/core/tinyc_url.h" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null

    (cd "$SRC" && ./configure --prefix="$DIST" >/dev/null)

    # The family's libc headers and link inputs are staged
    # before the runtime library is rebuilt: the optimizing
    # compiles of libtcc1's objects read the staged header
    # set (opt_swap_object in tools/opt-cc.sh), exactly as
    # the default libraries' compiles do.
    case $TRIPLE in
        *-linux-gnu) add_glibc_to_dist "$DIST" "$TRIPLE" ;;
        *-android) add_android_to_dist "$DIST" "$TRIPLE" ;;
    esac

    # ---- target runtime library (libtcc1.a) ----
    # The archive's objects - the C objects and the
    # hand-written assembly objects alike - are rebuilt with
    # the target's optimizing compiler at -O3 ahead of the
    # upstream lib make (libtcc1_recompile in
    # tools/opt-cc.sh). The windows target is the exception:
    # its archive is the upstream lib make's own TCC build
    # (see tools/opt-cc.sh for the platform decision).
    local LIBTCC1_REL="lib/tcc/libtcc1.a"
    if [ "$LIBMODE" = native ]; then
        (cd "$SRC" && make -j"$(nproc)" >/dev/null)
        local HOST_CT=$HOST_ARCH
        [ "$HOST_CT" = aarch64 ] && HOST_CT=arm64
        TINYC_TARGET_DIST="$DIST" libtcc1_recompile \
            "$SRC" "native-$HOST_CT" \
            $(tinyc_libtcc1_cc "$TRIPLE")
        # The loose native-only objects the install ships next
        # to the archive (the -run entry shim, the backtrace
        # and bounds-check runtimes) get the same rebuild;
        # bcheck's objects keep debug info, which upstream's
        # BFLAGS provides for the backtrace runtime.
        local LOOSE LSRC
        for LOOSE in runmain bt-exe bt-log bcheck bcheck_run; do
            [ -f "$SRC/$LOOSE.o" ] || continue
            LSRC=lib/$LOOSE.c
            case $LOOSE in
                bcheck)
                    TINYC_TARGET_DIST="$DIST" \
                    TINYC_SWAP_EXTRA_FLAGS="-g" opt_swap_object \
                        "$SRC" unx "$SRC/tcc" "$SRC/$LSRC" \
                        "$SRC/$LOOSE.o" \
                        $(tinyc_libtcc1_cc "$TRIPLE") ;;
                bcheck_run)
                    TINYC_TARGET_DIST="$DIST" \
                    TINYC_SWAP_EXTRA_FLAGS="-g -DBCHECK_RUN" \
                        opt_swap_object "$SRC" unx "$SRC/tcc" \
                        "$SRC/lib/bcheck.c" "$SRC/$LOOSE.o" \
                        $(tinyc_libtcc1_cc "$TRIPLE") ;;
                *)
                    TINYC_TARGET_DIST="$DIST" opt_swap_object \
                        "$SRC" unx "$SRC/tcc" \
                        "$SRC/$LSRC" "$SRC/$LOOSE.o" \
                        $(tinyc_libtcc1_cc "$TRIPLE") ;;
            esac
        done
        (cd "$SRC" && make -C lib >/dev/null)
        (cd "$SRC" && make install >/dev/null)
    else
        # native build first: the cross rules need its generated files
        (cd "$SRC" && make -j"$(nproc)" >/dev/null)
        (cd "$SRC" && make "$CT-tcc" >/dev/null)
        if [ "$TRIPLE" = x86_64-w64-mingw32 ]; then
            # The windows target's runtime library stays
            # TCC-built: the upstream lib make below compiles
            # it with the cross TCC, as it does the target's
            # bundled libraries (the platform decision is in
            # tools/opt-cc.sh).
            echo "libtcc1: x86_64-win32: built with the" \
                 "target TCC (windows platform decision)"
        else
            TINYC_TARGET_DIST="$DIST" libtcc1_recompile \
                "$SRC" "$CT" $(tinyc_libtcc1_cc "$TRIPLE")
        fi
        (cd "$SRC" && make "cross-$CT" >/dev/null)
        if [ "$TRIPLE" = x86_64-w64-mingw32 ]; then
            add_win32_pthread "$SRC"
            LIBTCC1_REL="lib/tcc/win32/lib/libtcc1.a"
            mkdir -p "$DIST/lib/tcc/win32/lib" "$DIST/lib/tcc/win32/include"
            cp "$SRC/$CT-libtcc1.a" "$DIST/$LIBTCC1_REL"
            cp "$SRC"/win32/lib/*.def "$DIST/lib/tcc/win32/lib/"
            cp "$SRC"/include/*.h "$SRC/tcclib.h" "$DIST/lib/tcc/win32/include/"
            cp -r "$SRC"/win32/include/. "$DIST/lib/tcc/win32/include/"
        else
            cp "$SRC/$CT-libtcc1.a" "$DIST/lib/tcc/libtcc1.a"
            cp "$SRC"/include/*.h "$SRC/tcclib.h" "$DIST/lib/tcc/include/"
        fi
        cp "$SRC/libtcc.h" "$DIST/include/"
    fi

    # runmain.o, the support object tcc_run loads for its entry
    # shim, is target content like libtcc1.a: lib/Makefile
    # builds it only in a native lib build, so a cross dist
    # produces it here, once, with the target's optimizing
    # compiler (the opt_swap_object recipe) - or with the
    # target TCC for the windows target, like its runtime
    # library - at the position
    # the layout's consumers read: lib/tcc/ for the ELF
    # families, lib/tcc/win32/lib/ for the PE target. A native
    # dist already carries the install's copy at lib/tcc/.
    if [ "$LIBMODE" != native ]; then
        if [ "$TRIPLE" = x86_64-w64-mingw32 ]; then
            "$SRC/$CT-tcc" -B"$SRC/win32" -I"$SRC/include" \
                -I"$SRC" -c "$SRC/lib/runmain.c" \
                -o "$SRC/runmain.o"
            cp "$SRC/runmain.o" "$DIST/lib/tcc/win32/lib/runmain.o"
        else
            TINYC_TARGET_DIST="$DIST" opt_swap_object \
                "$SRC" unx "$SRC/$CT-tcc" "$SRC/lib/runmain.c" \
                "$SRC/runmain.o" $(tinyc_libtcc1_cc "$TRIPLE")
            cp "$SRC/runmain.o" "$DIST/lib/tcc/runmain.o"
        fi
    fi

    # ---- dual-form file: tcc.c is a unity build (it includes
    # libtcc.c), so one -fPIC compile plus the IO unit, linked as a
    # PIE with dynamic symbols exported, yields a file that both
    # executes and dlopens with the full libtcc API + tinyc_main.
    gcc -O3 -fPIC -pie $STACK_FLAGS -Wl,--export-dynamic \
        -o "$DIST/bin/tinyc" "$SRC/tcc.c" "$ROOT/core/tcc_io.c" $(host_url_flags) \
        -I"$SRC" -I"$ROOT/core" $TDEFS "${DEFS[@]}" -ldl -lm -lpthread
    # glibc dlopen refuses DF_1_PIE executables; clearing the bit keeps
    # execution intact and makes the same file dlopen-able.
    python3 "$ROOT/tools/clear_pie_flag.py" "$DIST/bin/tinyc"
    ln -sf tinyc "$DIST/bin/tcc"
    cp "$ROOT/core/tinyc_io.h" "$DIST/include/"

    # ---- manifest ----
    local EXTRA_JSON="" FAMILY=elf
    case $TRIPLE in
        *-android)
            EXTRA_JSON=",
  \"libc\": \"bionic headers (the bionic surface at the C/POSIX layer, plus the kernel headers its include closure pulls in) and crt objects bundled (Android NDK $ANDROID_NDK_VER sysroot); programs link the system libc.so/libm.so/libdl.so dynamically\",
  \"libc_headers\": \"lib/tcc/include-libc\",
  \"libc_lib\": \"lib/tcc/libc\",
  \"android_api\": $ANDROID_API"
            ;;
        *-linux-gnu)
            EXTRA_JSON=",
  \"libc\": \"glibc $GLIBC_VER headers and crt objects bundled; programs link the system libc.so.6/libm.so.6 dynamically\",
  \"libc_headers\": \"lib/tcc/include-libc\",
  \"libc_lib\": \"lib/tcc/libc\""
            ;;
        *-mingw32)
            FAMILY=pe
            ;;
    esac
    cat > "$DIST/manifest.json" <<EOF
{
  "name": "tinyc",
  "version": "$VER",
  "target": "$TRIPLE",
  "isa": "$ISA",
$(print_outputs $FAMILY)
  "dual_file": "bin/tinyc",
  "toolchain_include": "include",
  "libtcc1": "$LIBTCC1_REL"$EXTRA_JSON
}
EOF
    add_default_libs "$TRIPLE" "$DIST"
    echo "built: $DIST"
    file "$DIST/bin/tinyc" | sed 's/^/  /'
}

# build_none <triple> <cross-name> <target-def> <isa>
# cpu-only targets (x86_64-none, aarch64-none, riscv64-none):
# the compiler produces one thing, a headerless flat binary
# image - sections at fixed link addresses, every relocation
# resolved at link time, the first byte of the file the entry
# point.  The target's files carry no C library and no crt:
# the freestanding header set (TCC's own headers in include/,
# the project's freestanding C headers in include-libc/), the
# compiler runtime libtcc1.a like every target, the flat start
# shim flatstart.o the link places at the image base, and the
# platform library slot libtinycplat.a, linked into every flat
# image ahead of libtcc1.a.  There is no runmain.o: -run is a
# hosted convenience, and a cpu-only target's execution model
# is the loading contract, not an OS process.  The default
# libraries are not built (they are OS-flavoured).  libtcc1
# comes from the same cross build as the other ELF targets;
# its optimizing compiler is the same architecture's linux-gnu
# one (tools/opt-cc.sh), because the objects are plain ELF for
# the same CPU and the runtime sources use no OS surface.
build_none() {
    local TRIPLE=$1 CT=$2 TDEF=$3 ISA=$4
    local DIST=$ROOT/build/dist/$TRIPLE
    local SRC=$ROOT/build/work/$TRIPLE/src

    echo "===== $TRIPLE ====="
    rm -rf "$ROOT/build/work/$TRIPLE" "$DIST"
    mkdir -p "$SRC" "$DIST/bin" "$DIST/include" \
        "$DIST/lib/tcc/include" "$DIST/lib/tcc/include-libc"

    # pristine vendor copy (no build artifacts), patches, IO unit
    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$ROOT/core/tinyc_url.h" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null

    (cd "$SRC" && ./configure --prefix="$DIST" >/dev/null)

    # The freestanding C headers are staged before the runtime
    # library is rebuilt: the optimizing compiles of libtcc1's
    # objects read the staged header set, exactly as the other
    # targets' compiles read theirs.
    cp "$ROOT/freestanding-include/"*.h "$DIST/lib/tcc/include-libc/"
    # The sys/ subtree of the freestanding set (sys/types.h,
    # sys/stat.h) ships with it - the flat copy above does not
    # reach it.
    mkdir -p "$DIST/lib/tcc/include-libc/sys"
    cp "$ROOT/freestanding-include/sys/"*.h \
        "$DIST/lib/tcc/include-libc/sys/"
    # The ELF manifest face's header (tools/) ships with the
    # freestanding set: its implementation is a tools-face
    # single source like sevramfs, consumed through this
    # header.
    cp "$ROOT/tools/tinycelfman.h" "$DIST/lib/tcc/include-libc/"

    # ---- target runtime library (libtcc1.a), cross build ----
    (cd "$SRC" && make -j"$(nproc)" >/dev/null)
    (cd "$SRC" && make "$CT-tcc" >/dev/null)
    TINYC_TARGET_DIST="$DIST" libtcc1_recompile \
        "$SRC" "$CT" $(tinyc_libtcc1_cc "$TRIPLE")
    (cd "$SRC" && make "cross-$CT" >/dev/null)
    cp "$SRC/$CT-libtcc1.a" "$DIST/lib/tcc/libtcc1.a"
    cp "$SRC"/include/*.h "$SRC/tcclib.h" "$DIST/lib/tcc/include/"
    # tgmath.h is the one compiler header that cannot ship for a
    # cpu-only target: its whole content is type-generic wrappers
    # over <math.h>, and the freestanding set carries no math.h
    # (nor the complex.h its other half wraps).  A header nothing
    # on the target can resolve does not ship.
    rm -f "$DIST/lib/tcc/include/tgmath.h"
    cp "$SRC/libtcc.h" "$DIST/include/"

    # ---- dual-form file (same recipe as build_one) ----
    gcc -O3 -fPIC -pie $STACK_FLAGS -Wl,--export-dynamic \
        -o "$DIST/bin/tinyc" "$SRC/tcc.c" "$ROOT/core/tcc_io.c" $(host_url_flags) \
        -I"$SRC" -I"$ROOT/core" $TDEF -DTARGETOS_NONE=1 \
        '-DCONFIG_TCC_CRTPREFIX="{B}"' \
        '-DCONFIG_TCC_LIBPATHS="{B}"' \
        '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include:{B}/include-libc"' \
        -ldl -lm -lpthread
    python3 "$ROOT/tools/clear_pie_flag.py" "$DIST/bin/tinyc"
    ln -sf tinyc "$DIST/bin/tcc"
    cp "$ROOT/core/tinyc_io.h" "$DIST/include/"

    # ---- flat start shim and platform library slot ----
    # Both are target content compiled by the dist's own
    # compiler, so their object form is the target's by
    # construction.  The shim is a loose object (the link adds
    # it by name from the crt prefix); the platform library is
    # an archive the link joins by default, ahead of libtcc1.a.
    "$DIST/bin/tinyc" -c "$SRC/lib/flatstart.c" \
        -o "$DIST/lib/tcc/flatstart.o"
    # The archive carries the platform library's full source
    # set for this target's architecture: the arch-neutral core,
    # the per-arch units, the virtualization layer, the
    # security-monitor face and the PCIe host-bridge face (the
    # union of the sets the platform test suites stage
    # privately). A source that does not compile here fails the
    # dist build, not a user's first link.  Start objects are
    # not archive members: a unit that defines the image entry
    # (the CoVE entry stub, tinycvirt-cove-entry.s) is staged
    # as a payload's flatstart.o by the links that want it,
    # exactly as the suites stage it - archived, it would be
    # pulled into every consumer's link for the entry symbol
    # and collide with the shim the link adds by name.
    local PLAT_C="tinycplat.c tinycvirt.c tinycplat-pci.c tinycplat-ev.c
            tinycplat-heap.c tinycplat-wq.c tinycplat-stdio.c
            tinycplat-stdio-fmt.c tinycplat-cc.c tinycplat-display.c
            tinycplat-display-font.c tinycplat-input.c
            tinycvirt-svc.c tinycvirt-svc-machine.c
            tinycsha384.c tinycsnp-ld.c"
    local PLAT_S=""
    case $CT in
        x86_64)
            PLAT_C="$PLAT_C tinycplat-x86_64.c tinycvirt-x86_64.c
                    tinycvirt-pt-x86_64.c tinycplat-ev-x86_64.c
                    tinycplat-cc-x86_64.c tinycvirt-sev-x86_64.c
                    tinycvirt-svm-x86_64.c tinycvirt-tdx-x86_64.c
                    tinycvirt-sgx-x86_64.c tinycvirt-plat-x86_64.c
                    tinycvirt-svc-x86_64.c tinycvirt-svc-peer-x86_64.c
                    tinycvirt-sevsvc.c tinycvirt-tdxsvc.c
                    tinycsvc-peer-x86_64.c"
            PLAT_S="tinycplat-x86_64-ops.s tinycplat-x86_64-vectors.s
                    tinycvirt-x86_64-ops.s tinycplat-ev-x86_64-switch.s
                    tinycvirt-svm-x86_64-ops.s tinycvirt-sev-ops.s
                    tinycvirt-tdx-ops.s tinycsvc-peer-x86_64-ops.s"
            ;;
        arm64)
            PLAT_C="$PLAT_C tinycplat-aarch64.c tinycvirt-aarch64.c
                    tinycvirt-pt-aarch64.c
                    tinycsec-aarch64.c tinycsecfw-aarch64.c
                    tinycsec-fwenv-aarch64.c
                    tinycplat-ev-aarch64.c tinycplat-cc-aarch64.c
                    tinycplat-fwenv-aarch64.c
                    tinycvirt-svc-aarch64.c
                    tinycvirt-svc-peer-aarch64.c
                    tinycvirt-svc-peer1-aarch64.c
                    tinycvirt-ccasvc.c tinycsvc-peer-aarch64.c"
            PLAT_S="tinycplat-aarch64-ops.s tinycplat-aarch64-vectors.s
                    tinycvirt-aarch64-ops.s tinycvirt-aarch64-vectors.s
                    tinycsec-aarch64-ops.s tinycplat-ev-aarch64-switch.s
                    tinycplat-fwenv-aarch64-ops.s
                    tinycpipe-core.S
                    tinycsvc-peer-aarch64-ops.s"
            ;;
        riscv64)
            PLAT_C="$PLAT_C tinycplat-riscv64.c tinycvirt-riscv64.c
                    tinycvirt-pt-riscv64.c
                    tinycplat-ev-riscv64.c tinycplat-cc-riscv64.c
                    tinycvirt-svc-riscv64.c
                    tinycvirt-svc-peer-riscv64.c
                    tinycvirt-cove.c tinycvirt-covesvc.c
                    tinycsvc-peer-riscv64.c"
            PLAT_S="tinycplat-riscv64-ops.s tinycplat-riscv64-trap.s
                    tinycvirt-riscv64-ops.s tinycvirt-riscv64-trap.s
                    tinycplat-pci-riscv64.s tinycplat-ev-riscv64-switch.s
                    tinycvirt-cove-ops.s
                    tinycsvc-peer-riscv64-ops.s"
            ;;
    esac
    local PLAT_OBJS=() f xdefs sfx n
    for f in $PLAT_C $PLAT_S; do
        # The per-seat service machines (nested / peer /
        # peer1) all implement the tinycvirt-svc-int.h
        # contract under the same names; archived that way,
        # the first member would win every consumer's link
        # whatever seat the program booted in.  They are
        # compiled here under seat-suffixed names, and
        # tinycvirt-svc-machine.c - the archive's only
        # exporter of the contract names - dispatches by
        # the boot handoff.  (The test suites compile these
        # sources directly, one seat per program, and keep
        # the contract names; only the archive renames.)
        xdefs=""
        sfx=""
        case $f in
            tinycvirt-svc-peer1-*.c) sfx=peer1 ;;
            tinycvirt-svc-peer-*.c)  sfx=peer ;;
            tinycvirt-svc-x86_64.c|tinycvirt-svc-aarch64.c|tinycvirt-svc-riscv64.c)
                sfx=nested ;;
        esac
        if [ -n "$sfx" ]; then
            for n in start stop alive pump doorbell window stats; do
                xdefs="$xdefs -Dtinycvirt_svc_machine_$n=tinycvirt_svc_machine_${n}_$sfx"
            done
        fi
        "$DIST/bin/tinyc" -c "$SRC/lib/$f" $xdefs \
            -o "$SRC/plat-$f.o" \
            || fail "$f ($TRIPLE)"
        PLAT_OBJS+=("$SRC/plat-$f.o")
    done
    ar rcs "$DIST/lib/tcc/libtinycplat.a" "${PLAT_OBJS[@]}" \
        || fail "archive libtinycplat.a ($TRIPLE)"

    # ---- manifest ----
    cat > "$DIST/manifest.json" <<EOF
{
  "name": "tinyc",
  "version": "$VER",
  "target": "$TRIPLE",
  "isa": "$ISA",
$(print_outputs flat)
  "dual_file": "bin/tinyc",
  "toolchain_include": "include",
  "libtcc1": "lib/tcc/libtcc1.a",
  "libc": "none: no C library and no crt; freestanding headers only (lib/tcc/include-libc), the compiler runtime (lib/tcc/libtcc1.a), the flat start shim (lib/tcc/flatstart.o) and the platform library (lib/tcc/libtinycplat.a); output is a flat binary image whose first byte is the entry point",
  "libc_headers": "lib/tcc/include-libc",
  "platform_lib": "lib/tcc/libtinycplat.a"
}
EOF
    echo "built: $DIST"
    file "$DIST/bin/tinyc" | sed 's/^/  /'
}

# build_darwin <triple> <cross-name> <target-def> <isa>
# -------------------------------------------------------------------
# The compiler library for the flat (none) targets:
# build_flatlib <none-triple> <setjmp-suffix> <arch-gnu-triple>
#
# The dual form's library half (libtcc, the tcc_* / TCCIO API of
# libtcc.h and tinyc_io.h) exists for the hosted targets as each
# dist's lib/libtcc.a. The flat targets get the same library,
# built to run in the flat environment itself: for each none
# architecture A, twelve archives - one per compilation target
# T, exactly the hosted packages' one-compiler-per-target shape
# - land in A's dist as
#
#   lib/tcc/libtcc.a                  the archive for A-none
#                                     itself, in the slot beside
#                                     libtcc1.a / libtinycplat.a
#   lib/tcc/targets/<T>/libtcc.a      the archive for target T
#   lib/tcc/targets/<T>/sysroot/      T's target-side content
#     lib/tcc/...                     (the whole of dist T's
#                                     lib/tcc, built once in
#                                     T's own dist build - the
#                                     single-source rule - minus
#                                     a nested targets/ subtree)
#
# A flat program links the archive for the target it wants,
# sets the library path to that target's sysroot lib/tcc (the
# PE target: its lib/tcc/win32), and compiles through the same
# libtcc API as a hosted embedder. The sysroot copies make the
# flat dist carry every target's sysroot the way every hosted
# package does; the price is their size, roughly another
# hundred megabytes per none dist.
#
# How an archive is built: A's own dual-form compiler compiles
# the compiler core (the libtcc.c unity translation unit) once
# per target with that target's define set - the same defines
# the main dispatch gives the hosted dual-form of the target,
# with the hosted search-path tails (build-machine library
# directories) dropped: the {B} templates are identical, and
# the flat file face has no build-machine directories. Two
# defines are added for the flat environment itself:
# CONFIG_TCC_STATIC (the core resolves the tccdir from the
# baked CONFIG_TCCDIR and in-memory guest symbols from its
# static table - there is no dynamic loader to interrogate)
# and TINYC_FLAT_LIB (tcc_run / tcc_run_mode refuse by name:
# running a program takes a hosted process, and the flat
# environment has none). No TARGETOS_NONE is defined except
# when the target itself is a none target: it is a property
# of the target, not of the environment the library runs in.
# The URL fetch surface is not wired (no TINYC_HAVE_URL): the
# flat environment has no HTTP facility.
#
# Three objects are target-independent and built once per
# architecture: the flat TCCIO unit (core/tcc_io_flat.c,
# replacing tcc_io.c - the same constructors and helpers bound
# to the platform stdio / fd / heap faces), the support unit
# (lib/tccflatsup.c: the C library surface the platform
# library does not carry - strings, conversions with an
# exactly-rounded strtod/strtof, the compile lock's
# semaphores on the platform event objects, and named
# failures for the process-shaped calls), and the setjmp unit
# (lib/tccflatsup-<arch>.s). tccload.o is not in the archives:
# the hosted image loader's mechanism has no flat
# counterpart, and the support unit carries its entry points
# as named failures. The core is compiled against a narrow
# shadow of the flat environment's own headers - only the
# declarations whose layouts are the platform binding's own
# (stdio's FILE, errno, fcntl, unistd, dirent, sys/stat) are
# taken from the freestanding set, staged into a shadow
# directory for the step; everything else (stdlib, string,
# math, time, signal, semaphore, sys/types) comes from the
# architecture's glibc headers, whose type definitions the
# glibc declarations themselves need. core/tcc_flat_prologue.h
# is force-included with the declarations neither set carries
# in that order.
#
# Every archive is checked before it lands: its objects'
# undefined symbols must all resolve against the archive
# itself plus the architecture's libtinycplat.a and
# libtcc1.a - the two archives every flat program already
# links. Anything left over fails the build here, not a
# user's first link.
#
# The step runs after the whole matrix is built and skips,
# by name, when any dist is missing - a single-target build
# leaves the flat library out rather than half-assembling
# it. The sysroot copies are a separate final pass
# (build_flatlib_sysroots), once every architecture's
# archives exist, so a copied tree is complete regardless
# of the order the architectures were built in.

# flatlib_defs_for <target>: sets FL_DEFS to the target's
# define set, mirroring the main dispatch (see above).
flatlib_defs_for() {
    FL_DEFS=()
    case $1 in
        x86_64-linux-gnu|aarch64-linux-gnu)
            local TDEF=-DTCC_TARGET_X86_64
            [ $1 = aarch64-linux-gnu ] && TDEF=-DTCC_TARGET_ARM64
            FL_DEFS=($TDEF
                '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include-libc:{B}/include"'
                '-DCONFIG_TCC_CRTPREFIX="{B}/libc"'
                '-DCONFIG_TCC_LIBPATHS="{B}/libc:{B}"')
            ;;
        riscv64-linux-gnu)
            FL_DEFS=(-DTCC_TARGET_RISCV64
                '-DCONFIG_SYSROOT="/usr/riscv64-linux-gnu"'
                '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include-libc:{B}/include"'
                '-DCONFIG_TCC_CRTPREFIX="{B}/libc"'
                '-DCONFIG_TCC_LIBPATHS="{B}/libc:{B}"')
            ;;
        x86_64-w64-mingw32)
            FL_DEFS=(-DTCC_TARGET_X86_64 -DTCC_TARGET_PE
                "-DCONFIG_TCCDIR=\"$ROOT/build/dist/x86_64-w64-mingw32/lib/tcc/win32\"")
            ;;
        aarch64-linux-android|x86_64-linux-android)
            local TDEF=-DTCC_TARGET_ARM64
            [ $1 = x86_64-linux-android ] && TDEF=-DTCC_TARGET_X86_64
            FL_DEFS=($TDEF -DTARGETOS_ANDROID=1
                '-DCONFIG_TCC_CRTPREFIX="{B}/libc"'
                '-DCONFIG_TCC_LIBPATHS="{B}/libc:{B}"'
                "-DCONFIG_TCC_SYSINCLUDEPATHS=\"{B}/include:{B}/include-libc:{B}/include-libc/$1\""
                '-DCONFIG_TCC_ELFINTERP="/system/bin/linker64"')
            ;;
        arm64-apple-darwin|x86_64-apple-darwin)
            local TDEF=-DTCC_TARGET_ARM64
            [ $1 = x86_64-apple-darwin ] && TDEF=-DTCC_TARGET_X86_64
            FL_DEFS=($TDEF -DTCC_TARGET_MACHO
                '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include-libc:{B}/include"'
                '-DCONFIG_TCC_LIBPATHS="{B}/lib:{B}"'
                '-DCONFIG_TCC_CRTPREFIX="{B}/lib"')
            ;;
        wasm32-wasi)
            FL_DEFS=(-DTCC_TARGET_WASM32
                '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include"'
                '-DCONFIG_TCC_LIBPATHS="{B}"'
                '-DCONFIG_TCC_CRTPREFIX="{B}"')
            ;;
        x86_64-none|aarch64-none|riscv64-none)
            local TDEF=-DTCC_TARGET_X86_64
            [ $1 = aarch64-none ] && TDEF=-DTCC_TARGET_ARM64
            [ $1 = riscv64-none ] && TDEF=-DTCC_TARGET_RISCV64
            FL_DEFS=($TDEF -DTARGETOS_NONE=1
                '-DCONFIG_TCC_CRTPREFIX="{B}"'
                '-DCONFIG_TCC_LIBPATHS="{B}"'
                '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include:{B}/include-libc"')
            ;;
    esac
}

build_flatlib() {
    local A=$1 SJ=$2 GNU=$3
    local DIST=$ROOT/build/dist/$A
    local SRC=$ROOT/build/work/$A/src
    local TC="$DIST/bin/tinyc"
    local OUT=$ROOT/build/work/$A/flatlib
    local TARGETS12="x86_64-linux-gnu aarch64-linux-gnu \
        riscv64-linux-gnu x86_64-w64-mingw32 \
        aarch64-linux-android x86_64-linux-android \
        arm64-apple-darwin x86_64-apple-darwin wasm32-wasi \
        x86_64-none aarch64-none riscv64-none"
    local T
    for T in $TARGETS12; do
        if [ ! -f "$ROOT/build/dist/$T/manifest.json" ]; then
            echo "flatlib $A: skipped - dist $T not built"
            return 0
        fi
    done

    echo "===== flatlib $A ====="
    rm -rf "$OUT"
    mkdir -p "$OUT"
    # the narrow header shadow described above: the platform
    # binding's own stdio / errno / fcntl / unistd / dirent /
    # sys/stat declarations, ahead of both header sets
    mkdir -p "$OUT/shadow/sys"
    cp "$ROOT/freestanding-include/stdio.h" \
       "$ROOT/freestanding-include/errno.h" \
       "$ROOT/freestanding-include/fcntl.h" \
       "$ROOT/freestanding-include/unistd.h" \
       "$ROOT/freestanding-include/dirent.h" \
       "$OUT/shadow/"
    cp "$ROOT/freestanding-include/sys/stat.h" "$OUT/shadow/sys/"
    # <sys/types.h> is the one name both header sets claim
    # with different content; the shadow carries the bridge
    # header that serves both (core/tcc_flat_sys_types.h)
    cp "$ROOT/core/tcc_flat_sys_types.h" "$OUT/shadow/sys/types.h"
    local INCS=(-I"$SRC" -I"$ROOT/core" -I"$SRC/include"
        -I"$OUT/shadow"
        -I"$ROOT/freestanding-include"
        -I"$ROOT/vendor-glibc/$GNU/include")
    local PROLOGUE=(-include "$ROOT/core/tcc_flat_prologue.h")

    # the three target-independent objects, built once
    "$TC" -c "$ROOT/core/tcc_io_flat.c" -o "$OUT/io.o" \
        "${INCS[@]}" "${PROLOGUE[@]}" \
        || { echo "flatlib $A: tcc_io_flat.c failed" >&2; return 1; }
    "$TC" -c "$SRC/lib/tccflatsup.c" -o "$OUT/sup.o" \
        "${INCS[@]}" "${PROLOGUE[@]}" \
        || { echo "flatlib $A: tccflatsup.c failed" >&2; return 1; }
    "$TC" -c "$SRC/lib/tccflatsup-$SJ.s" -o "$OUT/setjmp.o" \
        || { echo "flatlib $A: tccflatsup-$SJ.s failed" >&2; return 1; }

    # the wasm target's core tree: the project's wasm backend
    # patches its own copy of the sources (as in build_wasm32)
    local WSRC=$OUT/wasm-src
    mkdir -p "$WSRC"
    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$WSRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" \
        "$ROOT/core/tinyc_url.h" "$WSRC/"
    python3 "$ROOT/patches/apply_patches.py" "$WSRC" >/dev/null
    cp "$ROOT/wasm-backend/src/wasm-gen.c" \
       "$ROOT/wasm-backend/src/wasm-link.c" \
       "$ROOT/wasm-backend/src/wasm-int.h" "$WSRC/"
    python3 "$ROOT/wasm-backend/patches/apply-patches.py" "$WSRC" \
        >/dev/null
    (cd "$WSRC" && ./configure \
        --prefix="$ROOT/build/dist/wasm32-wasi" >/dev/null)
    grep -q 'TCC_TARGET_C67)' "$WSRC/config.h"
    sed -i 's/|| TCC_TARGET_C67)/|| TCC_TARGET_C67 || TCC_TARGET_WASM32)/' \
        "$WSRC/config.h"
    grep -q 'TCC_TARGET_WASM32' "$WSRC/config.h"
    (cd "$WSRC" && make tccdefs_.h >/dev/null)

    local PLAT=$DIST/lib/tcc/libtinycplat.a
    local TCC1=$DIST/lib/tcc/libtcc1.a
    for T in $TARGETS12; do
        flatlib_defs_for "$T"
        local TSRC=$SRC TINCS=("${INCS[@]}")
        if [ "$T" = wasm32-wasi ]; then
            TSRC=$WSRC
            TINCS=(-I"$WSRC" -I"$ROOT/core" -I"$WSRC/include"
                -I"$OUT/shadow"
                -I"$ROOT/freestanding-include"
                -I"$ROOT/vendor-glibc/$GNU/include")
        fi
        local OBJS=("$OUT/core-$T.o" "$OUT/io.o" "$OUT/sup.o" \
            "$OUT/setjmp.o")
        "$TC" -c "$TSRC/libtcc.c" -o "$OUT/core-$T.o" \
            "${TINCS[@]}" "${PROLOGUE[@]}" \
            -DCONFIG_TCC_STATIC -DTINYC_FLAT_LIB "${FL_DEFS[@]}" \
            || { echo "flatlib $A: core for $T failed" >&2; return 1; }
        # the wasm target needs no objects beyond the unity
        # TU: libtcc.c includes wasm-gen.c / wasm-link.c
        # itself under TCC_TARGET_WASM32, as in the hosted
        # wasm build
        # undefined-symbol closure over the flat link set
        local UNDEF DEF LEFT
        UNDEF=$(nm -u "${OBJS[@]}" | awk '{print $NF}' \
            | grep -v ':$' | grep . | sort -u)
        DEF=$(nm "$PLAT" "$TCC1" "${OBJS[@]}" \
            | awk '$2=="T"||$2=="D"||$2=="B"||$2=="R"||$2=="W"||$2=="C"||$2=="A" {print $3}' \
            | sort -u)
        LEFT=$(comm -23 <(echo "$UNDEF") <(echo "$DEF"))
        if [ -n "$LEFT" ]; then
            echo "flatlib $A: target $T leaves symbols unresolved" \
                "in the flat link set:" >&2
            echo "$LEFT" >&2
            return 1
        fi
        local TDIR=$DIST/lib/tcc/targets/$T
        mkdir -p "$TDIR"
        ar rcs "$TDIR/libtcc.a" "${OBJS[@]}" \
            || { echo "flatlib $A: archive for $T failed" >&2; return 1; }
        if [ "$T" = "$A" ]; then
            cp "$TDIR/libtcc.a" "$DIST/lib/tcc/libtcc.a"
        fi
        echo "flatlib $A: $T done"
    done

    # the dist manifest names the new content, in the shape of
    # its platform_lib entry
    if ! grep -q '"compiler_lib"' "$DIST/manifest.json"; then
        sed -i 's|^  "platform_lib": "lib/tcc/libtinycplat.a"$|  "platform_lib": "lib/tcc/libtinycplat.a",\n  "compiler_lib": "lib/tcc/libtcc.a",\n  "compiler_lib_targets": "lib/tcc/targets"|' \
            "$DIST/manifest.json"
    fi
    echo "flatlib built: $DIST/lib/tcc/libtcc.a + targets/"
}

# The sysroot copies run once, after every architecture's
# archives exist: a copy of a none target's lib/tcc must
# include that target's own compiler archive (it is part of
# the shipped tree, as in the hosted sysroots), and that
# file only exists once the target's own flatlib step ran -
# copying inside the per-architecture step would make the
# result depend on the architectures' build order.
build_flatlib_sysroots() {
    local ARCHES3="x86_64-none aarch64-none riscv64-none"
    local TARGETS12="x86_64-linux-gnu aarch64-linux-gnu \
        riscv64-linux-gnu x86_64-w64-mingw32 \
        aarch64-linux-android x86_64-linux-android \
        arm64-apple-darwin x86_64-apple-darwin wasm32-wasi \
        x86_64-none aarch64-none riscv64-none"
    local A T
    for T in $TARGETS12; do
        if [ ! -f "$ROOT/build/dist/$T/manifest.json" ]; then
            echo "flatlib sysroots: skipped - dist $T not built"
            return 0
        fi
    done
    for A in $ARCHES3; do
        [ -d "$ROOT/build/dist/$A/lib/tcc/targets" ] || continue
        for T in $TARGETS12; do
            [ "$T" = "$A" ] && continue
            local TDIR=$ROOT/build/dist/$A/lib/tcc/targets/$T
            rm -rf "$TDIR/sysroot"
            mkdir -p "$TDIR/sysroot/lib"
            (cd "$ROOT/build/dist/$T/lib" && \
                tar cf - --exclude=tcc/targets tcc) \
                | (cd "$TDIR/sysroot/lib" && tar xf - --no-same-owner)
        done
        echo "flatlib sysroots: $A done"
    done
}

# Darwin targets built on a Linux host: the dual-form file is a
# Linux ELF like every other dist binary this script produces (it
# runs on the build host); only its target is Mach-O. libtcc1.a
# comes from the upstream cross target (make cross-<arch>-osx);
# its objects are ELF by upstream design (tcc.h's ELF_OBJ_ONLY:
# Mach-O builds write ELF .o files and the Mach-O writer consumes
# them at link time), the same form the macOS bundle build ships.
# The sysroot is the bundled Darwin set, staged by
# mac-test-bundle/darwin-dist.py exactly as for the macOS bundle
# build: the self-written headers in include-libc/, the .tbd link
# stubs in lib/ (Mach-O needs no crt objects). The baked search
# paths are the package paths, as in darwin-dist.py's config.h
# rewrite for the bundle build.
build_darwin() {
    local TRIPLE=$1 CT=$2 TDEF=$3 ISA=$4
    local DIST=$ROOT/build/dist/$TRIPLE
    local SRC=$ROOT/build/work/$TRIPLE/src

    echo "===== $TRIPLE ====="
    rm -rf "$ROOT/build/work/$TRIPLE" "$DIST"
    mkdir -p "$SRC" "$DIST/bin" "$DIST/include" "$DIST/lib/tcc/include"

    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$ROOT/core/tinyc_url.h" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null

    (cd "$SRC" && ./configure --prefix="$DIST" >/dev/null)
    # native build first: the cross rules need its generated files
    (cd "$SRC" && make -j"$(nproc)" >/dev/null)
    (cd "$SRC" && make "$CT-tcc" >/dev/null)
    # The archive's objects are ELF for the target CPU (the
    # Mach-O writer consumes ELF .o files), so the optimizing
    # compiler is the ELF compiler of that CPU.
    TINYC_TARGET_DIST="$DIST" libtcc1_recompile \
        "$SRC" "$CT" $(tinyc_libtcc1_cc "$TRIPLE")
    (cd "$SRC" && make "cross-$CT" >/dev/null)
    cp "$SRC/$CT-libtcc1.a" "$DIST/lib/tcc/libtcc1.a"
    cp "$SRC"/include/*.h "$SRC/tcclib.h" "$DIST/lib/tcc/include/"
    cp "$SRC/libtcc.h" "$DIST/include/"
    python3 "$ROOT/mac-test-bundle/darwin-dist.py" stage \
        "$ROOT/vendor-darwin" "$DIST" >/dev/null

    # The C11 threads and uchar surfaces (include/threads.h,
    # include/uchar.h in vendor-darwin): libSystem provides
    # neither, so vendor-darwin/lib/threads.c implements the
    # threads surface over pthread and lib/uchar.c implements
    # the conversion functions directly.  Both objects merge
    # into libtcc1.a, which every program links.
    TINYC_DARWIN_DIST="$DIST" opt_swap_object "$SRC" darwin \
        "$SRC/$CT-tcc" "$ROOT/vendor-darwin/lib/threads.c" \
        "$SRC/tinyc-darwin-threads.o" $(tinyc_libtcc1_cc "$TRIPLE")
    TINYC_DARWIN_DIST="$DIST" opt_swap_object "$SRC" darwin \
        "$SRC/$CT-tcc" "$ROOT/vendor-darwin/lib/uchar.c" \
        "$SRC/tinyc-darwin-uchar.o" $(tinyc_libtcc1_cc "$TRIPLE")
    (cd "$SRC" && ar r "$DIST/lib/tcc/libtcc1.a" \
        "tinyc-darwin-threads.o" "tinyc-darwin-uchar.o")

    # runmain.o: target content, built once here with the
    # target's optimizing compiler (see build_one). The
    # optimizing compile defines __leading_underscore, the
    # macro TCC predefines for Mach-O targets: runmain.c
    # spells the constructor/destructor array bounds through
    # it, so a TCC build references __init_array_start (two
    # underscores), the name the linker defines, while a
    # non-TCC compiler without the macro emits
    # ___init_array_start (three underscores) under
    # -fleading-underscore, which nothing defines, and -run
    # fails with unresolved references. The flag is
    # darwin-only: ELF targets must not define the macro.
    TINYC_TARGET_DIST="$DIST" opt_swap_object "$SRC" unx \
        "$SRC/$CT-tcc" "$SRC/lib/runmain.c" "$SRC/runmain.o" \
        $(tinyc_libtcc1_cc "$TRIPLE") -D__leading_underscore
    cp "$SRC/runmain.o" "$DIST/lib/tcc/runmain.o"

    gcc -O3 -fPIC -pie $STACK_FLAGS -Wl,--export-dynamic \
        -o "$DIST/bin/tinyc" "$SRC/tcc.c" "$ROOT/core/tcc_io.c" \
        -I"$SRC" -I"$ROOT/core" $TDEF -DTCC_TARGET_MACHO \
        '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include-libc:{B}/include"' \
        '-DCONFIG_TCC_LIBPATHS="{B}/lib:{B}"' \
        '-DCONFIG_TCC_CRTPREFIX="{B}/lib"' \
        -ldl -lm -lpthread
    python3 "$ROOT/tools/clear_pie_flag.py" "$DIST/bin/tinyc"
    ln -sf tinyc "$DIST/bin/tcc"
    cp "$ROOT/core/tinyc_io.h" "$DIST/include/"

    cat > "$DIST/manifest.json" <<EOF
{
  "name": "tinyc",
  "version": "$VER",
  "target": "$TRIPLE",
  "isa": "$ISA",
$(print_outputs macho)
  "dual_file": "bin/tinyc",
  "toolchain_include": "include",
  "libtcc1": "lib/tcc/libtcc1.a",
  "libc": "Darwin libc headers bundled (vendor-darwin, self-written); programs link the system libSystem.B.dylib dynamically",
  "libc_headers": "lib/tcc/include-libc",
  "libc_lib": "lib/tcc/lib"
}
EOF
    add_default_libs "$TRIPLE" "$DIST"
    echo "built: $DIST"
    file "$DIST/bin/tinyc" | sed 's/^/  /'
}

# build_wasm32
# The wasm32-wasi target: the dual-form file runs on this (Linux)
# host and targets WebAssembly, using the project's wasm backend
# (wasm-backend/): the source copy takes the project patches and
# then the backend sources + backend patches (the two sets apply
# cleanly in that order), and configure's config.h guard is
# extended with TCC_TARGET_WASM32, the same edit
# wasm-backend/build.sh makes. The target has no libtcc1.a: in
# the backend's model the runtime helpers are host-provided
# imports, so the sysroot carries headers only - the
# wasm-backend/include set (the C library declarations and the
# SIMD compatibility headers) plus TCC's builtin headers, the
# same header set the browser package's wasm32 sysroot ships.
build_wasm32() {
    local TRIPLE=wasm32-wasi
    local DIST=$ROOT/build/dist/$TRIPLE
    local SRC=$ROOT/build/work/$TRIPLE/src

    echo "===== $TRIPLE ====="
    rm -rf "$ROOT/build/work/$TRIPLE" "$DIST"
    mkdir -p "$SRC" "$DIST/bin" "$DIST/include" "$DIST/lib/tcc/include"

    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$ROOT/core/tinyc_url.h" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null
    cp "$ROOT/wasm-backend/src/wasm-gen.c" \
       "$ROOT/wasm-backend/src/wasm-link.c" \
       "$ROOT/wasm-backend/src/wasm-int.h" "$SRC/"
    python3 "$ROOT/wasm-backend/patches/apply-patches.py" "$SRC" >/dev/null

    (cd "$SRC" && ./configure --prefix="$DIST" >/dev/null)
    grep -q 'TCC_TARGET_C67)' "$SRC/config.h"
    sed -i 's/|| TCC_TARGET_C67)/|| TCC_TARGET_C67 || TCC_TARGET_WASM32)/' \
        "$SRC/config.h"
    grep -q 'TCC_TARGET_WASM32' "$SRC/config.h"
    # native build: generates the files the dual-form compile
    # needs (config.h consumers, tccdefs_.h); no cross rule is
    # used - the target runtime is not an archive (see above).
    (cd "$SRC" && make -j"$(nproc)" >/dev/null)

    cp "$ROOT"/wasm-backend/include/*.h "$DIST/lib/tcc/include/"
    cp "$SRC"/include/*.h "$SRC/tcclib.h" "$DIST/lib/tcc/include/"
    cp "$SRC/libtcc.h" "$DIST/include/"

    gcc -O3 -fPIC -pie $STACK_FLAGS -Wl,--export-dynamic \
        -o "$DIST/bin/tinyc" "$SRC/tcc.c" "$ROOT/core/tcc_io.c" $(host_url_flags) \
        -I"$SRC" -I"$ROOT/core" -DTCC_TARGET_WASM32 \
        '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include"' \
        '-DCONFIG_TCC_LIBPATHS="{B}"' \
        '-DCONFIG_TCC_CRTPREFIX="{B}"' \
        -ldl -lm -lpthread
    python3 "$ROOT/tools/clear_pie_flag.py" "$DIST/bin/tinyc"
    ln -sf tinyc "$DIST/bin/tcc"
    cp "$ROOT/core/tinyc_io.h" "$DIST/include/"

    cat > "$DIST/manifest.json" <<EOF
{
  "name": "tinyc",
  "version": "$VER",
  "target": "$TRIPLE",
  "isa": "WebAssembly MVP with SIMD128 (v128); no threads/atomics target variant",
$(print_outputs wasm)
  "dual_file": "bin/tinyc",
  "toolchain_include": "include",
  "libc": "no target libc archive: in the wasm backend's model the runtime helpers are host-provided imports; the sysroot carries the bundled headers only (wasm-backend/include and TCC's builtin headers)"
}
EOF
    echo "built: $DIST"
    file "$DIST/bin/tinyc" | sed 's/^/  /'
}

# -------------------------------------------------------------------
# Host variants: ./build.sh host [host-triple ...]
# -------------------------------------------------------------------

# build_host_linux <triple> <cross-name> <host-gcc> <target-def> <isa> <defs...>
# A Linux-host variant: the dual-form file is compiled with the
# host's cross C compiler, so the result RUNS on the host triple
# and targets it. Only the compiler body is built here; the
# target content (libtcc1.a, the sysroot, the bundled default
# libraries) is staged from the single-source dist of the same
# target (stage_target_tree).
build_host_linux() {
    local TRIPLE=$1 CT=$2 HGC=$3 TDEF=$4 ISA=$5
    shift 5
    local DEFS=("$@")
    local DIST=$ROOT/build/dist-host/$TRIPLE
    local SRC=$ROOT/build/work-host/$TRIPLE/src

    echo "===== host $TRIPLE (cross C compiler: $HGC) ====="
    rm -rf "$ROOT/build/work-host/$TRIPLE" "$DIST"
    mkdir -p "$SRC" "$DIST/bin"

    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$ROOT/core/tinyc_url.h" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null

    (cd "$SRC" && ./configure --prefix="$DIST" >/dev/null)
    # The unity compile consumes the generated tccdefs_.h;
    # nothing else is taken from a make run here.
    (cd "$SRC" && make tccdefs_.h >/dev/null)
    stage_target_tree "$TRIPLE" "$DIST"

    # URL fetch is wired when a host-flavoured archive set
    # exists for the compiler that builds this body: the build
    # host's own toolchain links the host-libs set, the aarch64
    # cross compiler links the aarch64 set. Linking the x86_64
    # archives into an aarch64 body does not work (aarch64 ld
    # rejects them with EM: 62), so the flavour must match the
    # compiler, which is what the two branches below state.
    local URL_FLAGS=""
    if [ "$HGC" = "gcc" ]; then
        URL_FLAGS=$(host_url_flags)
    elif [ "$HGC" = "aarch64-linux-gnu-gcc" ]; then
        URL_FLAGS=$(aarch64_url_flags)
    fi

    "$HGC" -O3 -fPIC -pie $STACK_FLAGS -Wl,--export-dynamic \
        -o "$DIST/bin/tinyc" "$SRC/tcc.c" "$ROOT/core/tcc_io.c" $URL_FLAGS \
        -I"$SRC" -I"$ROOT/core" "$TDEF" "${DEFS[@]}" -ldl -lm -lpthread
    python3 "$ROOT/tools/clear_pie_flag.py" "$DIST/bin/tinyc"
    ln -sf tinyc "$DIST/bin/tcc"

    local LIBC_JSON=",
  \"libc\": \"glibc $GLIBC_VER headers and crt objects bundled; programs link the system libc.so.6/libm.so.6 dynamically\",
  \"libc_headers\": \"lib/tcc/include-libc\",
  \"libc_lib\": \"lib/tcc/libc\""
    cat > "$DIST/manifest.json" <<EOF
{
  "name": "tinyc",
  "version": "$VER",
  "host": "$TRIPLE",
  "target": "$TRIPLE",
  "isa": "$ISA",
$(print_outputs elf)
  "dual_file": "bin/tinyc",
  "toolchain_include": "include",
  "libtcc1": "lib/tcc/libtcc1.a"$LIBC_JSON,
  "built_on": "$HOST_ARCH-linux-gnu host, C compiler $HGC",
  "verification": "host smoke test (native execution when the variant matches the test host, qemu-user otherwise): tests/test_hosts.sh"
}
EOF
    echo "built: $DIST"
    file "$DIST/bin/tinyc" | sed 's/^/  /'
}

# build_host_mingw [cc]
# The Windows dual-form file: an EXE with an export table (main,
# tinyc_main, tinyc_init and the tcc_* API, listed in a .def generated
# from libtcc.h). The PE entry point is tinyc_win_entry (core/
# tinyc_win.c), not mainCRTStartup: the loader calls the entry point
# with the DllMain convention when a host LoadLibrary's the EXE, and
# the dispatch forwards to mainCRTStartup only when the image is the
# process's main module; on the library path it returns at once and
# the host calls the exported tinyc_init() after loading, which runs
# the deferred CRT initialization (design doc 3.2). CONFIG_TCCDIR is
# left undefined so libtcc resolves the tcc directory from the
# executable's own location at runtime. The same recipe runs with a
# native Windows MinGW gcc (TINYC_MINGW_CC=gcc).
build_host_mingw() {
    local CC=${1:-${TINYC_MINGW_CC:-x86_64-w64-mingw32-gcc}}
    local TRIPLE=x86_64-w64-mingw32
    local DIST=$ROOT/build/dist-host/$TRIPLE
    local SRC=$ROOT/build/work-host/$TRIPLE/src

    echo "===== host $TRIPLE (C compiler: $CC) ====="
    rm -rf "$ROOT/build/work-host/$TRIPLE" "$DIST"
    mkdir -p "$SRC" "$DIST/bin" "$DIST/include" \
        "$DIST/lib/tcc/win32/lib" "$DIST/lib/tcc/win32/include"

    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$ROOT/core/tinyc_url.h" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null

    (cd "$SRC" && ./configure --prefix="$DIST" >/dev/null)
    # Windows builds resolve the tcc dir from the exe location at
    # runtime, so config.h must not define CONFIG_TCCDIR. A configure
    # run on a Linux host bakes one in (the --prefix path); strip it.
    # A configure run on a Windows host defines none (upstream marks
    # the tcc dir auto-resolved there). Either way the end state is
    # asserted, not the edit.
    python3 - "$SRC/config.h" <<'PYEOF'
import re, sys
p = sys.argv[1]
t = open(p).read()
t2 = re.sub(r'#ifndef CONFIG_TCCDIR\n#define CONFIG_TCCDIR "[^"]*"\n#endif\n', '', t)
assert '#define CONFIG_TCCDIR' not in t2, "CONFIG_TCCDIR still defined in config.h"
open(p, 'w').write(t2)
PYEOF
    # The unity compile consumes the generated tccdefs_.h; no
    # other make product is taken here. A full make is not an
    # option: on a Windows-configured tree it also links
    # libtcc.dll from $(LIBTCC_OBJ), which includes tcc_io.o,
    # whose tinyc_main_io references tinyc_main - a symbol that
    # lives in tcc.c, outside libtcc. ELF shared libraries
    # tolerate the undefined symbol (the final dual-form link
    # resolves it); PE DLLs do not, so the full make dies on a
    # Windows host. No libtcc.dll is ever shipped: the dual-form
    # exe is the product.
    (cd "$SRC" && make tccdefs_.h >/dev/null)
    # Target content (the win32 tree with libtcc1.a - pthread,
    # threads and uchar merged -, runmain.o, the .def files and
    # the bundled default libraries) is staged from the
    # single-source dist of this target.
    stage_target_tree "$TRIPLE" "$DIST"

    python3 "$ROOT/tools/gen_windows_def.py" "$SRC/libtcc.h" "$SRC/tinyc.def"
    # --image-base 0x100000000: the dual must not sit at the
    # default 0x140000000. Every 64-bit host EXE defaults to the
    # same base, and tinyc_init decides library-vs-process by
    # comparing the process image base against __ImageBase (the
    # link-time preferred base): a host that loads at 0x140000000
    # - Wine does not ASLR the main module - makes the test read
    # the dual as the main module, so tinyc_init skips its whole
    # body and returns success with the IAT unbound. 0x100000000
    # is a base no host EXE uses, so the dual usually loads at its
    # preferred base and the test reads it correctly.
    "$CC" -O3 -static $STACK_FLAGS -Wl,-e,tinyc_win_entry \
        -Wl,--image-base,0x100000000 \
        -o "$DIST/bin/tinyc.exe" "$SRC/tcc.c" "$SRC/tcc_io.c" \
        "$ROOT/core/tinyc_win.c" $(mingw_url_flags) \
        -I"$SRC" -I"$ROOT/core" \
        -DTCC_TARGET_X86_64 -DTCC_TARGET_PE \
        "$SRC/tinyc.def" -lm
    ln -sf tinyc.exe "$DIST/bin/tcc.exe"
    # Companions next to the exe, in the places libtcc actually
    # searches with CONFIG_TCCDIR undefined: the runtime tccdir {B}
    # is the exe's own directory, and the PE defaults (tcc.h) put
    # the library path at {B}/lib - libtcc1.a and the default
    # libraries' archives are looked up there by tcc_add_library,
    # runmain.o there by tcc_add_support, the .def files there
    # too (the staged set, which adds bcrypt.def to the vendored
    # files) - and the include paths at {B}/include and
    # {B}/include/winapi.
    mkdir -p "$DIST/bin/lib"
    cp "$DIST/lib/tcc/win32/lib/"*.a "$DIST/bin/lib/"
    cp "$DIST/lib/tcc/win32/lib/runmain.o" "$DIST/bin/lib/"
    cp "$DIST/lib/tcc/win32/lib/"*.def "$DIST/bin/lib/"
    cp -r "$DIST/lib/tcc/win32/include" "$DIST/bin/include"

    cat > "$DIST/manifest.json" <<EOF
{
  "name": "tinyc",
  "version": "$VER",
  "host": "$TRIPLE",
  "target": "$TRIPLE",
  "isa": "$ISA_X86_64",
$(print_outputs pe)
  "dual_file": "bin/tinyc.exe",
  "toolchain_include": "include",
  "libtcc1": "lib/tcc/win32/lib/libtcc1.a",
  "built_on": "cross C compiler $CC",
  "verification": "PE format and export table checked with objdump; execution and the LoadLibrary path are exercised on the Windows CI runner (tests/consumer/win_host_test.c)"
}
EOF
    echo "built: $DIST"
    file "$DIST/bin/tinyc.exe" | sed 's/^/  /'
}

# build_host_mingw_for <triple> <cross-name> <target-def> <isa> [extra -D flags...]
# A Windows-host dual-form PE compiler for one target triple: the
# dual-form file is a PE .exe, so it runs on Windows, but the
# compiler inside targets $TRIPLE. Same recipe as build_host_mingw
# (the native win32 variant, which stays the single source for
# x86_64-w64-mingw32), with the target defines and baked search
# paths of the Linux dist for that target family:
#   linux-gnu  gnu_defs (cross form) + CONFIG_SYSROOT
#   android    the four CONFIG_TCC_* paths of the main dispatch
#   darwin     the three CONFIG_TCC_* paths of build_darwin
#   wasm32     the three CONFIG_TCC_* paths of build_wasm32
# Only the C compiler is Windows-specific: MinGW gcc, native on the
# Windows runner or the x86_64-w64-mingw32 cross compiler on Linux
# (TINYC_MINGW_CC). The PE file is statically linked; the .exe
# needs no DLL beyond the system ones. The target content is
# staged from the single-source dist of the target
# (stage_target_tree_win); the only make product taken from this
# tree is the generated tccdefs_.h. One deliberate divergence
# from build_host_mingw: the .def export list is filtered to the
# symbols the compiled objects actually define, because a cross
# compiler does not define the -run support (see the note at the
# PE compile step below).
#
# The dist lands in build/dist-host/<triple>/ with the same
# internal layout as build/dist/<triple>/ (bin/tinyc.exe,
# include/, lib/tcc/...), plus bin/ companions (bin/lib,
# bin/include, and the family's include-libc/libc/lib trees) so
# the .exe also works when run directly: the baked paths are
# package-relative ({B}/...), and {B} is the directory holding
# the .exe.
#
# One cross-target link-time condition, identical on every host:
# linking a hosted executable for a linux-gnu target needs the
# target's runtime libc (libc.so.6) findable through the baked
# lib paths - on Linux that is the cross sysroot's lib directory,
# which Windows does not have. On the Windows host, the three
# linux-gnu targets compile to object and link freestanding
# programs; linking a hosted linux-gnu executable needs a sysroot
# that supplies libc.so.6. The darwin targets link against the
# bundled .tbd stubs, the android targets against the bundled
# bionic stubs, wasm32 needs no libc, and the win32 target links
# against msvcrt.dll - those six link fully on Windows.
build_host_mingw_for() {
    local TRIPLE=$1 CT=$2 TDEF=$3 ISA=$4
    shift 4
    local DEFS=("$@")
    local CC=${TINYC_MINGW_CC:-x86_64-w64-mingw32-gcc}
    local DIST=$ROOT/build/dist-host/$TRIPLE
    local SRC=$ROOT/build/work-host/$TRIPLE/src
    local LIBTCC1_LINE COMP

    echo "===== host-win $TRIPLE (C compiler: $CC) ====="
    rm -rf "$ROOT/build/work-host/$TRIPLE" "$DIST"
    mkdir -p "$SRC" "$DIST/bin" "$DIST/include" \
        "$DIST/lib/tcc/include" "$DIST/lib/tcc/lib"

    # Fresh source tree, same preparation as build_host_mingw.
    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$ROOT/core/tinyc_url.h" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null

    (cd "$SRC" && ./configure --prefix="$DIST" >/dev/null)
    # Windows builds resolve the tcc dir from the exe location at
    # runtime, so config.h must not define CONFIG_TCCDIR. A configure
    # run on a Linux host bakes one in (the --prefix path); strip it.
    # A configure run on a Windows host defines none (upstream marks
    # the tcc dir auto-resolved there). Either way the end state is
    # asserted, not the edit.
    python3 - "$SRC/config.h" <<'PYEOF'
import re, sys
p = sys.argv[1]
t = open(p).read()
t2 = re.sub(r'#ifndef CONFIG_TCCDIR\n#define CONFIG_TCCDIR "[^"]*"\n#endif\n', '', t)
assert '#define CONFIG_TCCDIR' not in t2, "CONFIG_TCCDIR still defined in config.h"
open(p, 'w').write(t2)
PYEOF

    # The dual-form compile consumes the generated tccdefs_.h;
    # no other make product is taken here. A full make is not an
    # option: on a Windows-configured tree it also links
    # libtcc.dll from $(LIBTCC_OBJ), which includes tcc_io.o,
    # whose tinyc_main_io references tinyc_main - a symbol that
    # lives in tcc.c, outside libtcc. ELF shared libraries
    # tolerate the undefined symbol (the final dual-form link
    # resolves it); PE DLLs do not, so the full make dies on a
    # Windows host. No libtcc.dll is ever shipped: the dual-form
    # exe is the product. wasm32 also merges the backend sources
    # into this tree, as build_wasm32 does.
    if [ "$TRIPLE" = wasm32-wasi ]; then
        cp "$ROOT/wasm-backend/src/wasm-gen.c" \
           "$ROOT/wasm-backend/src/wasm-link.c" \
           "$ROOT/wasm-backend/src/wasm-int.h" "$SRC/"
        python3 "$ROOT/wasm-backend/patches/apply-patches.py" "$SRC" >/dev/null
        grep -q 'TCC_TARGET_C67)' "$SRC/config.h"
        sed -i 's/|| TCC_TARGET_C67)/|| TCC_TARGET_C67 || TCC_TARGET_WASM32)/' \
            "$SRC/config.h"
        grep -q 'TCC_TARGET_WASM32' "$SRC/config.h"
    fi
    (cd "$SRC" && make tccdefs_.h >/dev/null)
    # Target content (libtcc1.a, runmain.o, the family sysroot
    # trees, the bundled default libraries) is staged from the
    # single-source dist of this target, in this variant's
    # layout (stage_target_tree_win).
    stage_target_tree_win "$TRIPLE" "$DIST"

    # The dual-form PE compiler itself. The export list is derived
    # from libtcc.h, but a cross compiler does not define the -run
    # support: tccrun.c is compiled only for a native compiler (the
    # target's code cannot run on the host CPU), so tcc_run (except
    # the wasm32 stub), tcc_relocate, _tcc_setjmp and
    # tcc_set_backtrace_func are undefined here. The ELF cross dists
    # ship the same way - their dual-form files simply lack those
    # symbols - but a PE link fails on an undefined export, so the
    # .def is filtered to the symbols the compiled objects actually
    # define. (The native win32 recipe needs no filter: every
    # exported name is defined there.)
    python3 "$ROOT/tools/gen_windows_def.py" "$SRC/libtcc.h" "$SRC/tinyc.def"
    "$CC" -O3 $STACK_FLAGS -c "$SRC/tcc.c" -I"$SRC" -I"$ROOT/core" \
        $TDEF "${DEFS[@]}" $(mingw_url_defines) -o "$SRC/tcc.o"
    "$CC" -O3 $STACK_FLAGS -c "$ROOT/core/tcc_url.c" -I"$SRC" -I"$ROOT/core" \
        $(mingw_url_defines) -o "$SRC/tcc_url.o"
    "$CC" -O3 $STACK_FLAGS -c "$SRC/tcc_io.c" -I"$SRC" -I"$ROOT/core" \
        $TDEF "${DEFS[@]}" -o "$SRC/tcc_io.o"
    "$CC" -O3 $STACK_FLAGS -c "$ROOT/core/tinyc_win.c" -I"$SRC" -I"$ROOT/core" \
        $TDEF "${DEFS[@]}" -o "$SRC/tinyc_win.o"
    NM=${TINYC_MINGW_NM:-${CC%gcc}nm}
    "$NM" --defined-only "$SRC/tcc.o" "$SRC/tcc_io.o" "$SRC/tinyc_win.o" \
        | python3 -c 'import sys; print("\n".join(sorted({l.split()[-1] for l in sys.stdin if len(l.split()) >= 3})))' \
        > "$SRC/defined.txt"
    python3 - "$SRC/tinyc.def" "$SRC/defined.txt" <<'PYEOF'
import sys
defp, definedp = sys.argv[1], sys.argv[2]
defined = set(open(definedp).read().split())
out, dropped = ["EXPORTS"], []
for line in open(defp):
    name = line.strip()
    if not name or name == "EXPORTS":
        continue
    if name in defined:
        out.append("    " + name)
    else:
        dropped.append(name)
open(defp, "w").write("\n".join(out) + "\n")
if dropped:
    print("gen_windows_def: dropped %d undefined exports for this target: %s"
          % (len(dropped), ", ".join(dropped)), file=sys.stderr)
PYEOF
    "$CC" -O3 -static $STACK_FLAGS -Wl,-e,tinyc_win_entry \
        -Wl,--image-base,0x100000000 \
        -o "$DIST/bin/tinyc.exe" "$SRC/tcc.o" "$SRC/tcc_io.o" "$SRC/tinyc_win.o" \
        "$SRC/tcc_url.o" $(mingw_url_libs) \
        "$SRC/tinyc.def" -lm
    ln -sf tinyc.exe "$DIST/bin/tcc.exe"

    # Companions next to the exe, in the places libtcc actually
    # searches with CONFIG_TCCDIR undefined: the runtime tccdir {B}
    # is the exe's own directory, and the baked paths are
    # package-relative ({B}/...), so the family's include/lib trees
    # are mirrored under bin/. libtcc1.a and runmain.o are looked up
    # at {B}/lib.
    mkdir -p "$DIST/bin/include"
    cp "$DIST/lib/tcc/include/"*.h "$DIST/bin/include/"
    for COMP in include-libc libc lib; do
        if [ -d "$DIST/lib/tcc/$COMP" ]; then
            cp -r "$DIST/lib/tcc/$COMP" "$DIST/bin/"
        fi
    done

    # Manifest. wasm32 carries the no-libc note of build_wasm32
    # instead of a libtcc1 path; the none targets carry the flat
    # outputs and the platform library fields of build_none.
    if [ "$TRIPLE" != "wasm32-wasi" ]; then
        LIBTCC1_LINE="  \"libtcc1\": \"lib/tcc/lib/libtcc1.a\","
    else
        LIBTCC1_LINE="  \"libc\": \"no target libc archive: in the wasm backend's model the runtime helpers are host-provided imports; the sysroot carries the bundled headers only (wasm-backend/include and TCC's builtin headers)\","
    fi
    local OUTPUTS_FLAT=0 NONE_LINES=""
    case $TRIPLE in
        *-none)
            OUTPUTS_FLAT=1
            NONE_LINES="  \"libc\": \"none: no C library and no crt; freestanding headers only (lib/tcc/include-libc), the compiler runtime (lib/tcc/lib/libtcc1.a), the flat start shim (lib/tcc/lib/flatstart.o) and the platform library (lib/tcc/lib/libtinycplat.a); output is a flat binary image whose first byte is the entry point\",
  \"libc_headers\": \"lib/tcc/include-libc\",
  \"platform_lib\": \"lib/tcc/lib/libtinycplat.a\","
            ;;
    esac
    cat > "$DIST/manifest.json" <<EOF
{
  "name": "tinyc",
  "version": "$VER",
  "host": "x86_64-w64-mingw32",
  "target": "$TRIPLE",
  "isa": "$ISA",
$(if [ $OUTPUTS_FLAT = 1 ]; then print_outputs flat; else print_outputs pe; fi)
  "dual_file": "bin/tinyc.exe",
  "toolchain_include": "include",
$LIBTCC1_LINE
$NONE_LINES
  "built_on": "MinGW cross C compiler $CC",
  "verification": "PE format and export table checked with objdump; per-target compile smoke is exercised on the Windows CI runner (see HOST-CROSS-BUILDS.md)"
}
EOF
    echo "built: $DIST"
    file "$DIST/bin/tinyc.exe" | sed 's/^/  /'
}

# build_host_for <triple> <cross-name> <target-def> <isa>
# A Linux host variant is built with the plain host compiler when
# its CPU is the build host's CPU; otherwise with the <triplet>-gcc
# cross compiler and a /usr/<triplet> sysroot. Either way the baked
# search paths are the package paths (gnu_defs): the bundled glibc
# headers and crt objects, plus the system library directory that
# carries the runtime shared libraries on the machine the variant
# runs on (/usr/lib/<triplet> natively, the cross sysroot's lib
# directory for a cross-built variant).
build_host_for() {
    local H=$1 CT=$2 TDEF=$3 ISA=$4
    if [ "${H%%-*}" = "$HOST_ARCH" ]; then
        # Native: the dual-form file is compiled with the host
        # compiler. Leaving the search paths to configure would
        # bake the build host's header and crt directories instead
        # of the package paths.
        gnu_defs "/usr/lib/$H"
        build_host_linux "$H" "$CT" gcc "$TDEF" "$ISA" \
            "${GNU_DEFS[@]}"
    else
        gnu_defs "/usr/$H/lib"
        build_host_linux "$H" "$CT" "$H-gcc" "$TDEF" "$ISA" \
            "-DCONFIG_SYSROOT=\"/usr/$H\"" \
            "${GNU_DEFS[@]}"
    fi
}

if [ "${1:-}" = "host" ]; then
    shift
    HOSTS=${@:-"aarch64-linux-gnu x86_64-w64-mingw32"}
    for H in $HOSTS; do
        case $H in
            x86_64-linux-gnu)
                build_host_for "$H" x86_64 "-DTCC_TARGET_X86_64" "$ISA_X86_64"
                ;;
            aarch64-linux-gnu)
                build_host_for "$H" arm64 "-DTCC_TARGET_ARM64" "$ISA_ARM64"
                ;;
            x86_64-w64-mingw32)
                build_host_mingw
                ;;
            *)
                echo "unknown host triple: $H" >&2
                exit 1
                ;;
        esac
    done
    echo "host build done"
    exit 0
fi

# -------------------------------------------------------------------
# Cross-host bodies: ./build.sh crosshost <linux-host-triple>
# -------------------------------------------------------------------
# build_crosshost_one <host> <host-gcc> <triple> <target-def> <isa> <defs...>
# One compiler body for <host> targeting <triple>: the dual-form
# file is compiled with the host's cross C compiler (so it runs
# on the host), and the target content is staged from the
# single-source dist of the target. The dist lands in
# build/dist-crosshost/<host>/<triple>/, a per-target dist whose
# manifest is the single-source manifest plus the host fields.
build_crosshost_one() {
    local HOST_TRIPLE=$1 HGC=$2 TRIPLE=$3 TDEF=$4 ISA=$5
    shift 5
    local DEFS=("$@")
    local CDIST=$ROOT/build/dist-crosshost/$HOST_TRIPLE/$TRIPLE
    local SRC=$ROOT/build/work-crosshost/$HOST_TRIPLE-$TRIPLE/src

    echo "===== crosshost $HOST_TRIPLE x $TRIPLE (C compiler: $HGC) ====="
    rm -rf "$ROOT/build/work-crosshost/$HOST_TRIPLE-$TRIPLE" "$CDIST"
    mkdir -p "$SRC" "$CDIST/bin"

    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C vendor-tinycc . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$ROOT/core/tinyc_url.h" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null

    (cd "$SRC" && ./configure --prefix="$CDIST" >/dev/null)
    if [ "$TRIPLE" = wasm32-wasi ]; then
        cp "$ROOT/wasm-backend/src/wasm-gen.c" \
           "$ROOT/wasm-backend/src/wasm-link.c" \
           "$ROOT/wasm-backend/src/wasm-int.h" "$SRC/"
        python3 "$ROOT/wasm-backend/patches/apply-patches.py" "$SRC" >/dev/null
        grep -q 'TCC_TARGET_C67)' "$SRC/config.h"
        sed -i 's/|| TCC_TARGET_C67)/|| TCC_TARGET_C67 || TCC_TARGET_WASM32)/' \
            "$SRC/config.h"
        grep -q 'TCC_TARGET_WASM32' "$SRC/config.h"
    fi
    (cd "$SRC" && make tccdefs_.h >/dev/null)
    stage_target_tree "$TRIPLE" "$CDIST"

    # The crosshost host is aarch64-linux-gnu (the only host the
    # dispatch below builds), so the aarch64 host-flavoured URL
    # archives match the compiler and the hooks are wired in.
    local URL_FLAGS=""
    if [ "$HOST_TRIPLE" = "aarch64-linux-gnu" ]; then
        URL_FLAGS=$(aarch64_url_flags)
    fi

    "$HGC" -O3 -fPIC -pie $STACK_FLAGS -Wl,--export-dynamic \
        -o "$CDIST/bin/tinyc" "$SRC/tcc.c" "$ROOT/core/tcc_io.c" $URL_FLAGS \
        -I"$SRC" -I"$ROOT/core" $TDEF "${DEFS[@]}" -ldl -lm -lpthread
    python3 "$ROOT/tools/clear_pie_flag.py" "$CDIST/bin/tinyc"
    ln -sf tinyc "$CDIST/bin/tcc"

    python3 - "$CDIST" "$HOST_TRIPLE" <<'PYEOF'
import json, os, sys
cdist, host = sys.argv[1], sys.argv[2]
src_dir = os.environ.get("TINYC_TARGET_CONTENT") or \
    os.path.join(os.path.dirname(os.path.dirname(
        os.path.dirname(cdist))), "dist")
target = os.path.basename(cdist)
with open(os.path.join(src_dir, target, "manifest.json")) as f:
    mf = json.load(f)
mf["host"] = host
mf["built_on"] = "cross C compiler build on the single-source build host"
mf["verification"] = "host smoke test on the host platform (native execution): the platform CI job runs this body and the programs it compiles"
out = {"name": mf.pop("name"), "version": mf.pop("version"),
       "host": mf.pop("host"), "target": mf.pop("target")}
out.update(mf)
with open(os.path.join(cdist, "manifest.json"), "w") as f:
    json.dump(out, f, indent=2)
    f.write("\n")
PYEOF
    echo "built: $CDIST"
    file "$CDIST/bin/tinyc" | sed 's/^/  /'
}

# build_crosshost_linux <host-triple> <host-gcc>
# The full body set for one Linux host: one dist per target,
# each body compiled with the host's cross C compiler. The
# baked search paths are the target's own (the main dispatch's
# set for that target).
build_crosshost_linux() {
    local H=$1 HGC=$2 T
    for T in $ALL; do
        case $T in
            x86_64-linux-gnu|aarch64-linux-gnu|riscv64-linux-gnu)
                gnu_defs "/usr/$T/lib"
                build_crosshost_one "$H" "$HGC" "$T" \
                    "$(case $T in
                        x86_64-*) echo -DTCC_TARGET_X86_64 ;;
                        aarch64-*) echo -DTCC_TARGET_ARM64 ;;
                        riscv64-*) echo -DTCC_TARGET_RISCV64 ;;
                    esac)" \
                    "$(case $T in
                        x86_64-*) echo "$ISA_X86_64" ;;
                        aarch64-*) echo "$ISA_ARM64" ;;
                        riscv64-*) echo "$ISA_RISCV64" ;;
                    esac)" \
                    "-DCONFIG_SYSROOT=\"/usr/$T\"" \
                    "${GNU_DEFS[@]}"
                ;;
            x86_64-w64-mingw32)
                build_crosshost_one "$H" "$HGC" "$T" \
                    "-DTCC_TARGET_X86_64 -DTCC_TARGET_PE" "$ISA_X86_64" \
                    "-DCONFIG_TCCDIR=\"$ROOT/build/dist-crosshost/$H/$T/lib/tcc/win32\""
                ;;
            aarch64-linux-android|x86_64-linux-android)
                build_crosshost_one "$H" "$HGC" "$T" \
                    "$(case $T in
                        aarch64-*) echo "-DTCC_TARGET_ARM64 -DTARGETOS_ANDROID=1" ;;
                        x86_64-*) echo "-DTCC_TARGET_X86_64 -DTARGETOS_ANDROID=1" ;;
                    esac)" \
                    "$(case $T in
                        aarch64-*) echo "$ISA_ARM64" ;;
                        x86_64-*) echo "$ISA_X86_64" ;;
                    esac)" \
                    "-DCONFIG_TCC_CRTPREFIX=\"{B}/libc\"" \
                    "-DCONFIG_TCC_LIBPATHS=\"{B}/libc:{B}\"" \
                    "-DCONFIG_TCC_SYSINCLUDEPATHS=\"{B}/include:{B}/include-libc:{B}/include-libc/$T\"" \
                    '-DCONFIG_TCC_ELFINTERP="/system/bin/linker64"'
                ;;
            arm64-apple-darwin|x86_64-apple-darwin)
                build_crosshost_one "$H" "$HGC" "$T" \
                    "$(case $T in
                        arm64-*) echo "-DTCC_TARGET_ARM64 -DTCC_TARGET_MACHO" ;;
                        x86_64-*) echo "-DTCC_TARGET_X86_64 -DTCC_TARGET_MACHO" ;;
                    esac)" \
                    "$(case $T in
                        arm64-*) echo "$ISA_ARM64" ;;
                        x86_64-*) echo "$ISA_X86_64" ;;
                    esac)" \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include-libc:{B}/include"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}/lib:{B}"' \
                    '-DCONFIG_TCC_CRTPREFIX="{B}/lib"'
                ;;
            wasm32-wasi)
                build_crosshost_one "$H" "$HGC" "$T" \
                    "-DTCC_TARGET_WASM32" \
                    "WebAssembly MVP with SIMD128 (v128); no threads/atomics target variant" \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}"' \
                    '-DCONFIG_TCC_CRTPREFIX="{B}"'
                ;;
            x86_64-none|aarch64-none|riscv64-none)
                build_crosshost_one "$H" "$HGC" "$T" \
                    "$(case $T in
                        x86_64-*) echo "-DTCC_TARGET_X86_64 -DTARGETOS_NONE=1" ;;
                        aarch64-*) echo "-DTCC_TARGET_ARM64 -DTARGETOS_NONE=1" ;;
                        riscv64-*) echo "-DTCC_TARGET_RISCV64 -DTARGETOS_NONE=1" ;;
                    esac)" \
                    "$(case $T in
                        x86_64-*) echo "$ISA_X86_64" ;;
                        aarch64-*) echo "$ISA_ARM64" ;;
                        riscv64-*) echo "$ISA_RISCV64" ;;
                    esac)" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include:{B}/include-libc"'
                ;;
        esac
    done
}

if [ "${1:-}" = "crosshost" ]; then
    shift
    CHOST=${1:-aarch64-linux-gnu}
    case $CHOST in
        aarch64-linux-gnu)
            build_crosshost_linux "$CHOST" aarch64-linux-gnu-gcc
            ;;
        *)
            echo "unknown crosshost host triple: $CHOST" >&2
            exit 1
            ;;
    esac
    echo "crosshost build done"
    exit 0
fi

# -------------------------------------------------------------------
# Windows host, all targets: ./build.sh host-win [target-triple ...]
# -------------------------------------------------------------------
if [ "${1:-}" = "host-win" ]; then
    shift
    HOSTS=${@:-"$ALL"}
    for H in $HOSTS; do
        case $H in
            x86_64-w64-mingw32)
                # The native triple keeps its proven recipe.
                build_host_mingw
                ;;
            x86_64-linux-gnu)
                gnu_defs "/usr/x86_64-linux-gnu/lib" ";"
                build_host_mingw_for "$H" x86_64 "-DTCC_TARGET_X86_64" "$ISA_X86_64" \
                    '-DCONFIG_SYSROOT="/usr/x86_64-linux-gnu"' \
                    "${GNU_DEFS[@]}"
                ;;
            aarch64-linux-gnu)
                gnu_defs "/usr/aarch64-linux-gnu/lib" ";"
                build_host_mingw_for "$H" arm64 "-DTCC_TARGET_ARM64" "$ISA_ARM64" \
                    '-DCONFIG_SYSROOT="/usr/aarch64-linux-gnu"' \
                    "${GNU_DEFS[@]}"
                ;;
            riscv64-linux-gnu)
                gnu_defs "/usr/riscv64-linux-gnu/lib" ";"
                build_host_mingw_for "$H" riscv64 "-DTCC_TARGET_RISCV64" "$ISA_RISCV64" \
                    '-DCONFIG_SYSROOT="/usr/riscv64-linux-gnu"' \
                    "${GNU_DEFS[@]}"
                ;;
            aarch64-linux-android)
                build_host_mingw_for "$H" arm64 "-DTCC_TARGET_ARM64 -DTARGETOS_ANDROID=1" "$ISA_ARM64" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}/libc"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}/libc;{B};{B}/lib"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include;{B}/include-libc;{B}/include-libc/aarch64-linux-android"' \
                    '-DCONFIG_TCC_ELFINTERP="/system/bin/linker64"'
                ;;
            x86_64-linux-android)
                build_host_mingw_for "$H" x86_64 "-DTCC_TARGET_X86_64 -DTARGETOS_ANDROID=1" "$ISA_X86_64" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}/libc"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}/libc;{B};{B}/lib"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include;{B}/include-libc;{B}/include-libc/x86_64-linux-android"' \
                    '-DCONFIG_TCC_ELFINTERP="/system/bin/linker64"'
                ;;
            arm64-apple-darwin)
                build_host_mingw_for "$H" arm64-osx "-DTCC_TARGET_ARM64 -DTCC_TARGET_MACHO" "$ISA_ARM64" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}/lib"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}/lib;{B}"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include;{B}/include-libc"'
                ;;
            x86_64-apple-darwin)
                build_host_mingw_for "$H" x86_64-osx "-DTCC_TARGET_X86_64 -DTCC_TARGET_MACHO" "$ISA_X86_64" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}/lib"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}/lib;{B}"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include;{B}/include-libc"'
                ;;
            wasm32-wasi)
                build_host_mingw_for "$H" "" "-DTCC_TARGET_WASM32" "WebAssembly MVP with SIMD128 (v128); no threads/atomics target variant" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include"'
                ;;
            x86_64-none)
                build_host_mingw_for "$H" x86_64 "-DTCC_TARGET_X86_64 -DTARGETOS_NONE=1" "$ISA_X86_64" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}/lib"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}/lib"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include;{B}/include-libc"'
                ;;
            aarch64-none)
                build_host_mingw_for "$H" arm64 "-DTCC_TARGET_ARM64 -DTARGETOS_NONE=1" "$ISA_ARM64" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}/lib"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}/lib"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include;{B}/include-libc"'
                ;;
            riscv64-none)
                build_host_mingw_for "$H" riscv64 "-DTCC_TARGET_RISCV64 -DTARGETOS_NONE=1" "$ISA_RISCV64" \
                    '-DCONFIG_TCC_CRTPREFIX="{B}/lib"' \
                    '-DCONFIG_TCC_LIBPATHS="{B}/lib"' \
                    '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include;{B}/include-libc"'
                ;;
            *)
                echo "unknown host-win target: $H" >&2
                exit 1
                ;;
        esac
    done
    echo "host-win build done"
    exit 0
fi

# build_glibc <triple> <cross-name> <target-def> <isa>
# linux-gnu targets: native mode when the target CPU is the build
# host's CPU, cross mode otherwise; both modes bundle the target's
# glibc headers and crt objects (see add_glibc_to_dist) and bake
# the package search paths (gnu_defs).
build_glibc() {
    local TRIPLE=$1 CT=$2 TDEF=$3 ISA=$4
    if [ "${TRIPLE%%-*}" = "$HOST_ARCH" ]; then
        gnu_defs "/usr/lib/$TRIPLE"
        build_one "$TRIPLE" "" native "" "$ISA" \
            "${GNU_DEFS[@]}"
    else
        gnu_defs "/usr/$TRIPLE/lib"
        build_one "$TRIPLE" "$CT" cross "$TDEF" "$ISA" \
            "-DCONFIG_SYSROOT=\"/usr/$TRIPLE\"" \
            "${GNU_DEFS[@]}"
    fi
}

for TRIPLE in $TRIPLES; do
    case $TRIPLE in
        x86_64-linux-gnu)
            build_glibc "$TRIPLE" x86_64 "-DTCC_TARGET_X86_64" "$ISA_X86_64"
            ;;
        aarch64-linux-gnu)
            build_glibc "$TRIPLE" arm64 "-DTCC_TARGET_ARM64" "$ISA_ARM64"
            ;;
        riscv64-linux-gnu)
            gnu_defs "/usr/riscv64-linux-gnu/lib"
            build_one "$TRIPLE" riscv64 cross "-DTCC_TARGET_RISCV64" "$ISA_RISCV64" \
                '-DCONFIG_SYSROOT="/usr/riscv64-linux-gnu"' \
                "${GNU_DEFS[@]}"
            ;;
        x86_64-w64-mingw32)
            DIST_W=$ROOT/build/dist/$TRIPLE
            build_one "$TRIPLE" x86_64-win32 cross \
                "-DTCC_TARGET_X86_64 -DTCC_TARGET_PE" "$ISA_X86_64" \
                "-DCONFIG_TCCDIR=\"$DIST_W/lib/tcc/win32\""
            ;;
        aarch64-linux-android)
            build_one "$TRIPLE" arm64 cross \
                "-DTCC_TARGET_ARM64 -DTARGETOS_ANDROID=1" "$ISA_ARM64" \
                "-DCONFIG_TCC_CRTPREFIX=\"{B}/libc\"" \
                "-DCONFIG_TCC_LIBPATHS=\"{B}/libc:{B}\"" \
                '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include:{B}/include-libc:{B}/include-libc/aarch64-linux-android"' \
                '-DCONFIG_TCC_ELFINTERP="/system/bin/linker64"'
            ;;
        x86_64-linux-android)
            # native mode only when the build host is x86_64: the
            # native make produces the host CPU's libtcc1.a, so on
            # any other host this target needs the cross build to
            # get an x86_64 libtcc1.a.
            if [ "$HOST_ARCH" = x86_64 ]; then
                X64_ANDROID_MODE=native X64_ANDROID_CT=""
            else
                X64_ANDROID_MODE=cross X64_ANDROID_CT=x86_64
            fi
            build_one "$TRIPLE" "$X64_ANDROID_CT" "$X64_ANDROID_MODE" \
                "-DTCC_TARGET_X86_64 -DTARGETOS_ANDROID=1" "$ISA_X86_64" \
                "-DCONFIG_TCC_CRTPREFIX=\"{B}/libc\"" \
                "-DCONFIG_TCC_LIBPATHS=\"{B}/libc:{B}\"" \
                '-DCONFIG_TCC_SYSINCLUDEPATHS="{B}/include:{B}/include-libc:{B}/include-libc/x86_64-linux-android"' \
                '-DCONFIG_TCC_ELFINTERP="/system/bin/linker64"'
            ;;
        arm64-apple-darwin)
            build_darwin "$TRIPLE" arm64-osx "-DTCC_TARGET_ARM64" "$ISA_ARM64"
            ;;
        x86_64-apple-darwin)
            build_darwin "$TRIPLE" x86_64-osx "-DTCC_TARGET_X86_64" "$ISA_X86_64"
            ;;
        wasm32-wasi)
            build_wasm32
            ;;
        x86_64-none)
            build_none "$TRIPLE" x86_64 "-DTCC_TARGET_X86_64" "$ISA_X86_64"
            ;;
        aarch64-none)
            build_none "$TRIPLE" arm64 "-DTCC_TARGET_ARM64" "$ISA_ARM64"
            ;;
        riscv64-none)
            build_none "$TRIPLE" riscv64 "-DTCC_TARGET_RISCV64" "$ISA_RISCV64"
            ;;
        *)
            echo "unknown triple: $TRIPLE" >&2
            exit 1
            ;;
    esac
done

# The flat compiler libraries assemble last: they consume
# every target's finished dist (see build_flatlib).
case " $TRIPLES " in
    *" x86_64-none "*)
        build_flatlib x86_64-none x86_64 x86_64-linux-gnu ;;
esac
case " $TRIPLES " in
    *" aarch64-none "*)
        build_flatlib aarch64-none aarch64 aarch64-linux-gnu ;;
esac
case " $TRIPLES " in
    *" riscv64-none "*)
        build_flatlib riscv64-none riscv64 riscv64-linux-gnu ;;
esac
case " $TRIPLES " in
    *" x86_64-none "*|*" aarch64-none "*|*" riscv64-none "*)
        build_flatlib_sysroots ;;
esac

echo "matrix build done"
