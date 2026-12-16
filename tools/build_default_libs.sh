#!/bin/bash
# Build the bundled default libraries (libcurl, PCRE2, mbedTLS,
# libpqc, libtinycoro) for one native target and stage them
# into its dist sysroot.
#
# Usage: build_default_libs.sh --tcc <target-tcc> --triple <triple>
#          --family <linux-gnu|android|darwin|windows> --dist <dist>
#
# The libraries are linked into user programs, so they are
# compiled with the target's optimizing C compiler at -O3
# (tinyc_opt_cc in tools/opt-cc.sh: the gcc cross compilers
# for the linux-gnu triples, the NDK clang for android, an
# ELF-targeting compiler carrying the target's platform
# macros for darwin), not with TCC - TCC's code generation has
# no optimization passes and would leave the library code at
# O0 quality. The windows family is the exception, by
# platform decision, and is compiled with the target TCC:
# the ELF compilers for the MS x64 convention (gcc -mabi=ms)
# use the LP64 data model while the shipped Win32 headers
# assume LLP64, and the compilers that do use LLP64 for
# Windows targets emit COFF, which neither TCC's archiver
# nor its linker reads. For every other family, a target
# with no working optimizing compiler on the build machine
# fails this build instead of falling back to the target TCC.
# For arm64-apple-darwin the optimizing compiler is clang
# with -target arm64-apple-darwin-elf, whose calling
# convention is the Darwin one - variadic arguments on the
# stack in both directions, a char* va_list - where the
# AAPCS64 compilers (the Linux gcc cross, a clang-linux-gnu
# form) emit variadic arguments in registers with a 24-byte
# va_list struct, so a library object built with the Linux
# ABI misreads every variadic call TCC-compiled code makes
# into it (curl's curl_easy_setopt read its option value
# from x2, which the caller never set). The compilation still uses
# the target's own staged headers (-nostdinc plus the staged
# set and the compiler's builtin headers), so the objects see
# exactly the macro environment a program compiled by the
# shipped compiler sees, plus the library-build defines
# (HAVE_CONFIG_H and the like) and the family configuration
# in libs-config/<family>/.
#
# <target-tcc> is a TCC binary that runs on this machine and
# compiles for the target (in build.sh, the per-target cross
# compiler from the target's work tree). For the windows
# family it compiles the libraries; for every other family
# it is the archiver (archive() below): TCC's -ar writes the
# archive index its own linker reads, and the objects inside
# are the optimizing compiler's.
#
# Self-containment of the optimizing build: -fno-stack-protector
# and -D_FORTIFY_SOURCE=0 keep the objects free of the build
# compiler's hardening runtime (no __stack_chk_* or *_chk
# references), and no flag that would pull in a compiler
# runtime beyond the target libc/libm is used. After the
# build, audit_undefined() lists every archive's undefined
# symbols and fails the build if a hardening or libgcc-only
# symbol appears. The one hardening face compatible with
# that contract is on: -fstack-clash-protection's page-by-
# page frame probes are plain prologue instructions that
# reference nothing, so the audit still passes while a
# frame too large for its stack faults on the guard page
# instead of writing past it. Compilers without clash code
# generation for a target accept the flag and emit no
# probes (gcc for riscv64) or drop it with a warning (the
# NDK clang for aarch64-android); the objects are unchanged
# there.
#
# Staged results, per family layout:
#   headers  curl/, pcre2.h, pcre2posix.h, mbedtls/, psa/
#            -> the dist's libc header directory (the win32
#               include directory for the windows family)
#   archives libcurl.a libpcre2.a libpcre2-posix.a
#            libmbedtls.a libmbedx509.a libmbedcrypto.a
#            libpqc.a libtinycoro.a
#            -> the dist's library search directory (libc/ for
#               linux-gnu and android, lib/ for darwin, win32/lib
#               for windows), next to the crt objects and stubs
#   license files next to the archives.
#
# Work files land in build/work-libs/<triple>/; the per-library
# compile logs stay there for diagnosis.
set -e
cd "$(dirname "$0")/.."
ROOT=$PWD

TCC="" TRIPLE="" FAMILY="" DIST=""
while [ $# -gt 0 ]; do
    case $1 in
        --tcc) TCC=$2; shift 2 ;;
        --triple) TRIPLE=$2; shift 2 ;;
        --family) FAMILY=$2; shift 2 ;;
        --dist) DIST=$2; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 1 ;;
    esac
done
[ -n "$TCC" ] && [ -n "$TRIPLE" ] && [ -n "$FAMILY" ] && [ -n "$DIST" ] || {
    echo "usage: build_default_libs.sh --tcc X --triple T --family F --dist D" >&2
    exit 1
}
CFG=$ROOT/libs-config/$FAMILY
WORK=$ROOT/build/work-libs/$TRIPLE

. "$ROOT/tools/opt-cc.sh"
# _tinyc_opt_cc_runnable <triple> -- the optimizing compiler
# command for the triple when this machine has one that
# actually runs and compiles, else nothing. tinyc_opt_cc
# only checks the binary exists: the linux-arm64 runner's
# NDK clang is an x86_64 binary, which it cannot execute
# (binfmt without the x86_64 loader; qemu exits 255), and
# the first unguarded use of such a compiler kills this
# script under set -e before any library is built. The
# probes are a --version run and an empty compile with the
# full command (which is also what exercises a wrapper
# command end to end). A compiler that fails either probe
# is no compiler here, and the build then fails: the
# bundled libraries are never built with the target TCC.
_tinyc_opt_cc_runnable() {
    local ccstr cc0 tmp
    ccstr=$(tinyc_opt_cc "$1")
    [ -n "$ccstr" ] || return 0
    cc0=${ccstr%% *}
    "$cc0" --version >/dev/null 2>&1 || return 0
    tmp=$(mktemp -d) || return 0
    if printf '' | $ccstr -x c -c - -o "$tmp/p.o" \
            >/dev/null 2>&1 && [ -s "$tmp/p.o" ]; then
        echo "$ccstr"
    fi
    rm -rf "$tmp"
    return 0
}
# OPT_MODE=1 builds with the target's optimizing compiler;
# OPT_MODE=0 builds with the target TCC, in the compile
# environment this script has always used for it. The
# windows family is OPT_MODE=0 by platform decision (see
# the header comment). Every other family is OPT_MODE=1,
# and a triple with no runnable optimizing compiler on this
# machine fails the build here, naming the triple, because
# the target content is built exactly once, on the
# single-source build machine.
OPT_MODE=1
if [ "$FAMILY" = windows ]; then
    OPT_MODE=0
    OCC=("$TCC")
    OPTFLAGS=()
    BUILTIN_INC=""
    echo "default libs for $TRIPLE: compiler: target TCC" \
         "(the windows family is built with the target TCC" \
         "by platform decision)"
else
    OCC_STR=$(_tinyc_opt_cc_runnable "$TRIPLE")
    if [ -z "$OCC_STR" ]; then
        echo "error: no runnable optimizing compiler for" \
             "$TRIPLE on this machine; its default libraries" \
             "cannot be built (they are never built with the" \
             "target TCC)" >&2
        exit 1
    fi
    OCC=($OCC_STR)
    # The optimizing flag set: -O3, with the self-containment
    # guards above. The code generation model is the
    # compiler's default (position-independent): with
    # absolute (-fno-pic -fno-pie) code, TCC's linker
    # misresolves data references in optimizing-compiler
    # objects - the aarch64 libcurl build read its allocator
    # table through an address 0x310 bytes away from the
    # table's linked location and crashed inside
    # curl_global_init, and the darwin build produced
    # absolute relocations the Mach-O writer cannot place -
    # while the default model, which reaches externs through
    # the GOT, links and runs correctly on both. Unwind
    # tables are dropped; TCC has no use for them.
    # -fno-strict-aliasing: the bundled sources type-pun in
    # places (mbedTLS gcm.c reads byte storage through
    # uint64_t in its BE macros); TCC does no TBAA so the
    # punning was inert there, while -O3's FRE pass exploits
    # it and computes a wrong GHASH on riscv64 (measured:
    # the AES-GCM tag vector fails at -O3, passes at -O2
    # and at -O3 -fno-strict-aliasing). The flag keeps
    # every other -O3 optimization; it is the standard
    # setting for building this class of C with GCC.
    OPTFLAGS=(-O3 -fno-stack-protector -fstack-clash-protection
              -D_FORTIFY_SOURCE=0
              -fno-asynchronous-unwind-tables -fno-unwind-tables
              -fno-strict-aliasing)
    case $TRIPLE in
        # darwin: extern data must go through the GOT. Mach-O
        # x86_64 executables link at 0x100000000, so a direct
        # PC32 reference to an undefined DLL data symbol is
        # out of the 32-bit range: TCC's darwin backend stubs
        # only PLT32 calls, leaves the first such reference
        # unrelocated (the link prints "relocation '2' out
        # of range" yet exits 0 with a corrupt binary) and
        # retargets later ones at a stub slot that was never
        # emitted. The shipped libcurl carried 10 of these
        # (the stdio pointers ___stdinp/___stdoutp/___stderrp
        # in cookie, doh, formdata, mprintf, setopt, url);
        # -fPIC routes the accesses through the GOT, which
        # the backend resolves. -fPIE does not help: it
        # keeps direct accesses for copy-relocated data.
        # (Separate case: arm64-apple-darwin also matches
        # arm64-* below and needs both flags.)
        *-apple-darwin) OPTFLAGS+=(-fPIC) ;;
    esac
    case $TRIPLE in
        # The aarch64 outline-atomics helpers (__aarch64_*)
        # are a libgcc surface the shipped sysroots do not
        # provide; the compilers emit the inline sequences
        # instead, like TCC itself does.
        aarch64-*|arm64-*) OPTFLAGS+=(-mno-outline-atomics) ;;
    esac
    # The compiler's builtin header directory (stdarg.h,
    # stddef.h and their kin), located now and searched in
    # SYSINCFLAGS below.
    BUILTIN_INC=""
    case ${OCC[0]} in
        *clang*)
            _rd=$("${OCC[0]}" -print-resource-dir 2>/dev/null)
            [ -n "$_rd" ] && [ -d "$_rd/include" ] && \
                BUILTIN_INC="$_rd/include"
            ;;
        *)
            _inc=$("${OCC[0]}" -print-file-name=include 2>/dev/null)
            [ -n "$_inc" ] && [ -d "$_inc" ] && BUILTIN_INC="$_inc"
            ;;
    esac
    [ -n "$BUILTIN_INC" ] || {
        echo "cannot locate builtin headers of ${OCC[0]}" >&2
        exit 1
    }
    echo "default libs for $TRIPLE: compiler: $OCC_STR ${OPTFLAGS[*]}"
fi

# CPU count, portable: macOS ships no nproc(1); sysctl is the
# native way there, and Linux keeps its own tool.
if [ "$(uname -s)" = Darwin ]; then
    JOBS=$(sysctl -n hw.ncpu)
else
    JOBS=$(nproc)
fi

# File size in bytes, portable: GNU stat -c%s does not exist on
# macOS (BSD stat takes -f%z); wc -c works on every runner.
fsize() { wc -c < "$1" | tr -d '[:space:]'; }

case $FAMILY in
    windows)
        INCDIR=$DIST/lib/tcc/win32/include
        LIBDIR=$DIST/lib/tcc/win32/lib
        SYSINC=("$INCDIR/winapi" "$INCDIR")
        ;;
    darwin)
        INCDIR=$DIST/lib/tcc/include-libc
        LIBDIR=$DIST/lib/tcc/lib
        SYSINC=("$DIST/lib/tcc/include-libc" "$DIST/lib/tcc/include")
        ;;
    linux-gnu)
        INCDIR=$DIST/lib/tcc/include-libc
        LIBDIR=$DIST/lib/tcc/libc
        SYSINC=("$DIST/lib/tcc/include-libc" "$DIST/lib/tcc/include")
        ;;
    android)
        INCDIR=$DIST/lib/tcc/include-libc
        LIBDIR=$DIST/lib/tcc/libc
        SYSINC=("$DIST/lib/tcc/include" "$DIST/lib/tcc/include-libc" \
                "$DIST/lib/tcc/include-libc/$TRIPLE")
        ;;
    *) echo "unknown family: $FAMILY" >&2; exit 1 ;;
esac
if [ "$OPT_MODE" = 0 ]; then
    SYSINCFLAGS=()
    for d in "${SYSINC[@]}"; do SYSINCFLAGS+=(-I"$d"); done
else
    # -nostdinc keeps the build compiler's system headers -
    # another libc's or SDK's - out of the target's macro
    # environment. The compiler's builtin header directory
    # is searched before TCC's own header directory: TCC's
    # <stdatomic.h> declares the __atomic_* functions in a
    # form the optimizing compilers' builtin handling
    # rejects (clang reports conflicting types for
    # __atomic_is_lock_free), while the target libc's
    # directories keep their family order ahead of both.
    SYSINCFLAGS=(-nostdinc)
    for d in "${SYSINC[@]}"; do
        [ "$d" = "$DIST/lib/tcc/include" ] || SYSINCFLAGS+=(-I"$d")
    done
    # A clang building for darwin must not see TCC's
    # compiler headers at all: clang's own <stdatomic.h>
    # include_next's into the next <stdatomic.h> on the
    # search path, and TCC's declares __atomic_is_lock_free
    # in a form clang rejects (its predeclared builtin
    # carries a different type). With no TCC header behind
    # it, clang's header provides the atomics itself, and
    # its resource directory (BUILTIN_INC above) covers the
    # rest of the compiler headers. So for darwin + clang
    # the trailing TCC include below is skipped. (The gcc
    # build accepts TCC's header and is unchanged, and the
    # android clang build takes bionic's <stdatomic.h> from
    # its staged set before either.)
    DARWIN_CLANG=0
    if [ "$FAMILY" = darwin ]; then
        case $OCC_STR in
            *clang*) DARWIN_CLANG=1 ;;
        esac
    fi
    SYSINCFLAGS+=(-I"$BUILTIN_INC")
    if [ $DARWIN_CLANG = 0 ]; then
        SYSINCFLAGS+=(-I"$DIST/lib/tcc/include")
    fi
fi

rm -rf "$WORK"
mkdir -p "$WORK" "$INCDIR" "$LIBDIR"

# compile_list <logfile> <objdir> <src...> -- <flags...>
# Compiles each source with the family's build compiler
# (the optimizing compiler, or the target TCC for the
# windows family), up to $JOBS in parallel; on
# any failure, names the file in the log and fails. Objects land
# in <objdir> by basename.
#
# The parallelism is a plain shell job pool, not xargs: BSD
# xargs (macOS) will not assemble a -I command line once the
# argument carrying the replacement string - here the inline
# sh -c script with the build tree's absolute paths inlined -
# passes its 255-byte limit, and fails with "command line
# cannot be assembled, too long" before compiling anything.
compile_list() {
    local log=$1 objdir=$2
    shift 2
    local srcs=()
    while [ "$1" != -- ]; do srcs+=("$1"); shift; done
    shift
    mkdir -p "$objdir"
    : > "$log"
    local src obj pid failed=0
    local running=()
    for src in "${srcs[@]}"; do
        obj="$objdir/$(basename "${src%.*}").o"
        (
            if ! "${OCC[@]}" "${OPTFLAGS[@]}" -c "$src" -o "$obj" "$@" >>"$log" 2>&1; then
                echo "COMPILE FAILED: $src" >>"$log"
                exit 1
            fi
        ) &
        running+=($!)
        if [ "${#running[@]}" -ge "$JOBS" ]; then
            if ! wait "${running[0]}"; then failed=1; fi
            running=("${running[@]:1}")
        fi
    done
    for pid in "${running[@]}"; do
        if ! wait "$pid"; then failed=1; fi
    done
    if [ "$failed" -ne 0 ]; then
        tail -40 "$log"
        echo "library build failed (see $log)" >&2
        exit 1
    fi
}

archive() { # archive <out.a> <objdir>
    local out=$1 objdir=$2
    rm -f "$out"
    if [ "$FAMILY" = darwin ]; then
        # Strip what TCC's Mach-O writer cannot map or
        # resolve (.note.GNU-stack, the GOT anchor symbol);
        # see _tinyc_darwin_objclean in tools/opt-cc.sh.
        _tinyc_darwin_objclean "${OCC[0]}" "$objdir"/*.o
    fi
    # TCC's -ar, deliberately: it writes the archive symbol
    # index in the form TCC's own linker reads. The members
    # are the optimizing compiler's objects.
    "$TCC" -ar rcs "$out" "$objdir"/*.o
}

prepare_curl_src() {
    CURLSRC=$WORK/curl-src
    rm -rf "$CURLSRC"
    mkdir -p "$CURLSRC"
    cp -r "$ROOT/vendor-curl/lib" "$ROOT/vendor-curl/include" "$CURLSRC/"
    local p
    for p in "$ROOT"/libs-config/patches/curl-*.patch; do
        [ -f "$p" ] || continue
        # No `patch` binary: it is not on PATH on the Windows
        # runner (MSYS2 ships no patch package). The Python
        # applier needs only python3, which this script already
        # requires, and applies byte-identically to `patch`.
        (cd "$CURLSRC" && python3 "$ROOT/tools/apply_patch.py" "$p" .) || {
            echo "failed to apply $p" >&2; exit 1; }
    done
}

# ---------------- header staging ----------------
stage_headers() {
    mkdir -p "$INCDIR/curl" "$INCDIR/mbedtls" "$INCDIR/psa"
    cp "$CURLSRC"/include/curl/*.h "$INCDIR/curl/"
    if [ "$FAMILY" = windows ]; then
        # The bundled libcurl is static-only; declare its API
        # without the DLL import decoration (see gen script for
        # the PCRE2 twin of this edit).
        python3 - "$INCDIR/curl/curl.h" <<'PYEOF'
import sys
p = sys.argv[1]
t = open(p).read()
anchor = "#include \"curlver.h\""
add = ("/* The bundled libcurl is static-only, so declare its API\n"
       "   without the DLL import decoration. */\n"
       "#define CURL_STATICLIB 1\n")
assert anchor in t
t = t.replace(anchor, add + anchor, 1)
open(p, "w").write(t)
PYEOF
    fi
    cp "$CFG/pcre2/pcre2.h" "$INCDIR/pcre2.h"
    cp "$ROOT/wasm-backend/include/tinyc_mbedtls_accel.h" "$INCDIR/"
    cp "$ROOT/vendor-pcre2/src/pcre2posix.h" "$INCDIR/pcre2posix.h"
    cp "$ROOT"/vendor-mbedtls/include/mbedtls/*.h "$INCDIR/mbedtls/"
    cp "$ROOT"/vendor-mbedtls/include/psa/*.h "$INCDIR/psa/"
    # Add the PSA post-quantum surface (ML-KEM / ML-DSA identifiers
    # and entry points) to the staged psa headers. The patch only
    # adds definitions the bundled 3.6.2 headers do not have.
    python3 "$ROOT/tools/apply_patch.py" \
        "$ROOT/libs-config/patches/psa-pqc-headers.patch" "$INCDIR"
    cp "$CFG/mbedtls/mbedtls_config.h" "$INCDIR/mbedtls/mbedtls_config.h"
    cp "$ROOT/vendor-curl/COPYING" "$LIBDIR/LICENSE-curl"
    cp "$ROOT/vendor-pcre2/LICENCE.md" "$LIBDIR/LICENSE-pcre2"
    cp "$ROOT/vendor-mbedtls/LICENSE" "$LIBDIR/LICENSE-mbedtls"
    cp "$ROOT/vendor-pqc/ml-kem-768/LICENSE" "$LIBDIR/LICENSE-pqc"
    if [ "$FAMILY" = windows ]; then
        # The bundled win32 headers predate the CNG entropy API
        # mbedTLS uses on Windows; stage the minimal compat
        # headers and the bcrypt import definition (see
        # libs-config/windows/compat/).
        cp "$CFG/compat/bcrypt.h" "$CFG/compat/intsafe.h" "$INCDIR/"
        cp "$CFG/compat/bcrypt.def" "$LIBDIR/"
    fi
}

# ---------------- PCRE2 ----------------
build_pcre2() {
    local V=$ROOT/vendor-pcre2/src
    local objdir=$WORK/pcre2/obj
    local srcs=()
    local f
    for f in pcre2_auto_possess pcre2_chkdint pcre2_compile \
             pcre2_compile_class pcre2_config pcre2_context \
             pcre2_convert pcre2_dfa_match pcre2_error pcre2_extuni \
             pcre2_find_bracket pcre2_jit_compile pcre2_maketables \
             pcre2_match pcre2_match_data pcre2_newline \
             pcre2_ord2utf pcre2_pattern_info pcre2_script_run \
             pcre2_serialize pcre2_string_utils pcre2_study \
             pcre2_substitute pcre2_substring pcre2_tables \
             pcre2_ucd pcre2_valid_utf pcre2_xclass; do
        srcs+=("$V/$f.c")
    done
    srcs+=("$ROOT/libs-config/pcre2_chartables.c")
    compile_list "$WORK/pcre2.log" "$objdir" "${srcs[@]}" -- \
        -DHAVE_CONFIG_H -DPCRE2_CODE_UNIT_WIDTH=8 \
        -I"$CFG/pcre2" -I"$V" "${SYSINCFLAGS[@]}"
    archive "$LIBDIR/libpcre2.a" "$objdir"

    local pobj=$WORK/pcre2/posix
    mkdir -p "$pobj"
    if ! "${OCC[@]}" "${OPTFLAGS[@]}" -c "$V/pcre2posix.c" -o "$pobj/pcre2posix.o" \
        -DHAVE_CONFIG_H -DPCRE2_CODE_UNIT_WIDTH=8 \
        -I"$CFG/pcre2" -I"$V" "${SYSINCFLAGS[@]}" \
        >>"$WORK/pcre2.log" 2>&1; then
        tail -20 "$WORK/pcre2.log"
        echo "pcre2posix build failed" >&2
        exit 1
    fi
    archive "$LIBDIR/libpcre2-posix.a" "$pobj"
    echo "pcre2: $(fsize "$LIBDIR/libpcre2.a") + $(fsize "$LIBDIR/libpcre2-posix.a") bytes"
}

# ---------------- mbedTLS ----------------
# File groups follow upstream library/CMakeLists.txt (src_crypto,
# src_x509, src_tls). The family configuration shadows the
# upstream mbedtls_config.h through the include path.
build_mbedtls() {
    # MBEDTLS_NO_UDBL_DIVISION (passed on the compile line
    # below) is the library's own documented switch for a
    # platform with no double-width division helper: with it,
    # bignum division uses the portable limb algorithm instead
    # of an __int128 division the compiler would turn into a
    # __udivti3 call - a libgcc symbol the shipped sysroot does
    # not provide. The TCC build took the same path (it never
    # defines MBEDTLS_HAVE_UDBL either).
    # Compile from a scratch copy so the bundled-build patches in
    # libs-config/patches/ can be applied without dirtying the
    # vendored tree.
    local V=$WORK/mbedtls-src
    rm -rf "$V"
    mkdir -p "$V"
    cp -r "$ROOT/vendor-mbedtls/library" "$ROOT/vendor-mbedtls/include" "$V/"
    local p
    for p in "$ROOT"/libs-config/patches/mbedtls-*.patch; do
        [ -f "$p" ] || continue
        # Same `patch`-free rule as prepare_curl_src above.
        (cd "$V" && python3 "$ROOT/tools/apply_patch.py" "$p" .) || {
            echo "failed to apply $p" >&2; exit 1; }
    done
    # Split psa_crypto.c into a core file plus per-family
    # satellites (tools/split-psa-crypto.mjs) so the crypto
    # archive's extraction granularity follows the PSA call
    # families instead of the single translation unit. The
    # satellites join the crypto group below.
    node "$ROOT/tools/split-psa-crypto.mjs" "$V/library/psa_crypto.c" || {
        echo "failed to split psa_crypto.c" >&2; exit 1; }
    # The acceleration tier dispatcher (see
    # libs-config/tinyc_mbedtls_accel.c) joins the crypto
    # group, and its public header joins the staged include
    # set; the crypto group compiles with
    # MBEDTLS_TINYC_ACCEL_NATIVE so the dispatch-point patch
    # (mbedtls-native-accel.patch) is live. The dispatcher's
    # SIMD sources (the mbedtls_*_simd.c files next to it in
    # libs-config/) join the same group; each is empty on
    # targets whose architecture or compiler it does not
    # cover.
    cp "$ROOT/libs-config/tinyc_mbedtls_accel.c" "$V/library/"
    cp "$ROOT/libs-config/mbedtls_aes_x86_simd.c" "$V/library/"
    cp "$ROOT/libs-config/mbedtls_sha256_x86_simd.c" "$V/library/"
    cp "$ROOT/libs-config/mbedtls_aes_neon_simd.c" "$V/library/"
    cp "$ROOT/libs-config/mbedtls_sha256_neon_simd.c" "$V/library/"
    cp "$ROOT/wasm-backend/include/tinyc_mbedtls_accel.h" "$V/include/"
    local crypto="aes aesni aesce aria asn1parse asn1write base64
        bignum bignum_core bignum_mod bignum_mod_raw block_cipher
        camellia ccm chacha20 chachapoly cipher cipher_wrap
        constant_time cmac ctr_drbg des dhm ecdh ecdsa ecjpake ecp
        ecp_curves ecp_curves_new entropy entropy_poll error gcm
        hkdf hmac_drbg lmots lms md md5 memory_buffer_alloc nist_kw
        oid padlock pem pk pk_ecc pk_wrap pkcs12 pkcs5 pkparse
        pkwrite platform platform_util poly1305 psa_crypto psa_crypto_asym
        psa_crypto_sym psa_crypto_pake_api psa_crypto_key_extra
        psa_crypto_aead
        psa_crypto_cipher psa_crypto_client
        psa_crypto_driver_wrappers_no_static psa_crypto_ecp
        psa_crypto_ffdh psa_crypto_hash psa_crypto_mac
        psa_crypto_pake psa_crypto_rsa psa_crypto_se
        psa_crypto_slot_management psa_crypto_storage psa_its_file
        psa_util ripemd160 rsa rsa_alt_helpers sha1 sha256 sha512
        sha3 threading timing tinyc_mbedtls_accel
        mbedtls_aes_x86_simd mbedtls_sha256_x86_simd
        mbedtls_aes_neon_simd mbedtls_sha256_neon_simd version
        version_features"
    local x509="pkcs7 x509 x509_create x509_crl x509_crt x509_csr
        x509write x509write_crt x509write_csr"
    local tls="debug mps_reader mps_trace net_sockets ssl_cache
        ssl_ciphersuites ssl_client ssl_cookie
        ssl_debug_helpers_generated ssl_msg ssl_ticket ssl_tls
        ssl_tls12_client ssl_tls12_server ssl_tls13_keys
        ssl_tls13_server ssl_tls13_client ssl_tls13_generic"
    # The hardware crypto paths are enabled with the
    # instruction-set flags their headers key on, applied to
    # every mbedtls translation unit through the target's
    # optimizing compiler: aesni.h makes the AES-NI code
    # available only when __AES__ and __PCLMUL__ are defined
    # (and #errors the build otherwise), and the A64 crypto
    # units (aesce.c, sha256.c, sha512.c) key on
    # __ARM_FEATURE_CRYPTO. The units keep their runtime CPU
    # detection (CPUID on x86_64, getauxval on Aarch64
    # Linux/Android): a CPU without the instructions takes
    # the portable path. arm64-apple-darwin gets no Aarch64
    # flags: upstream's A64 detection exists only on Linux
    # (elsewhere it assumes support), so the darwin
    # configuration does not enable MBEDTLS_AESCE_C or the
    # A64 SHA paths at all. The windows family takes no
    # flags either: it is built with the target TCC, and its
    # configuration does not enable MBEDTLS_AESNI_C.
    local HW_FLAGS=()
    if [ "$OPT_MODE" = 1 ]; then
        case $TRIPLE in
            x86_64-*)
                HW_FLAGS=(-maes -mpclmul -msse4.1) ;;
            aarch64-*)
                case $FAMILY in
                    linux-gnu|android)
                        HW_FLAGS=(-march=armv8-a+crypto) ;;
                esac ;;
        esac
    fi
    local group name srcs f gflags
    for group in crypto x509 tls; do
        srcs=()
        for f in ${!group}; do srcs+=("$V/library/$f.c"); done
        gflags=()
        [ "$group" = crypto ] && gflags=(-DMBEDTLS_TINYC_ACCEL_NATIVE)
        compile_list "$WORK/mbedtls-$group.log" "$WORK/mbedtls/$group" \
            "${srcs[@]}" -- \
            -DMBEDTLS_NO_UDBL_DIVISION \
            -I"$CFG" -I"$V/include" -I"$V/library" "${SYSINCFLAGS[@]}" \
            "${HW_FLAGS[@]}" "${gflags[@]}"
    done
    archive "$LIBDIR/libmbedcrypto.a" "$WORK/mbedtls/crypto"
    archive "$LIBDIR/libmbedx509.a" "$WORK/mbedtls/x509"
    archive "$LIBDIR/libmbedtls.a" "$WORK/mbedtls/tls"
    echo "mbedtls: $(fsize "$LIBDIR/libmbedtls.a") + $(fsize "$LIBDIR/libmbedx509.a") + $(fsize "$LIBDIR/libmbedcrypto.a") bytes"
}

# ---------------- libcurl ----------------
# The file list is upstream's CSOURCES set (lib/Makefile.inc):
# every protocol and backend file is compiled, and the disabled
# ones are emptied by the CURL_DISABLE_* / USE_* configuration
# (the HTTP/3 and SSH backends' third-party includes sit behind
# their feature guards, so their files compile empty too).
build_curl() {
    local V=$CURLSRC
    local files
    files=$(python3 - "$V/lib/Makefile.inc" <<'PYEOF'
import sys
want = ('LIB_CFILES', 'LIB_VAUTH_CFILES', 'LIB_VTLS_CFILES',
        'LIB_VQUIC_CFILES', 'LIB_VSSH_CFILES')
out, seen = [], set()
lines = open(sys.argv[1]).read().split('\n')
i = 0
while i < len(lines):
    line = lines[i]
    if any(line.startswith(v + ' =') or line.startswith(v + '=') for v in want):
        block = line
        while block.rstrip().endswith('\\') and i + 1 < len(lines):
            i += 1
            block += '\n' + lines[i]
        for tok in block.replace('\\', ' ').split():
            if tok.endswith('.c') and tok not in seen:
                seen.add(tok)
                out.append(tok)
    i += 1
print('\n'.join(out))
PYEOF
)
    local srcs=() f
    for f in $files; do srcs+=("$V/lib/$f"); done
    # curl's configure adds -D_GNU_SOURCE to CPPFLAGS on Linux
    # (configure.ac); the glibc and bionic families take the same
    # define so the target headers expose the GNU surface the
    # configuration claims (memrchr and friends).
    local gnudef=()
    case $FAMILY in linux-gnu|android) gnudef=(-D_GNU_SOURCE) ;; esac
    compile_list "$WORK/curl.log" "$WORK/curl/obj" "${srcs[@]}" -- \
        -DBUILDING_LIBCURL -DCURL_STATICLIB -DHAVE_CONFIG_H \
        "${gnudef[@]}" \
        -I"$CFG" -I"$V/lib" -I"$V/include" "${SYSINCFLAGS[@]}"
    archive "$LIBDIR/libcurl.a" "$WORK/curl/obj"
    echo "curl: $(fsize "$LIBDIR/libcurl.a") bytes"
}

# ---------------- undefined-symbol audit ----------------
# Every undefined symbol of the eight archives is listed to
# $WORK/symbol-audit.txt with its count. The allowed set is
# the target's libc/libm plus libtcc1 (the battery links prove
# the set closes); what must never appear is the optimizing
# compiler's own runtime surface: stack-protector symbols,
# _FORTIFY_SOURCE _chk entry points, and the libgcc-only
# wide-integer helpers (the target libc provides the 64-bit
# ones through libtcc1's own set; the 128-bit ones have no
# provider in the shipped sysroot at all).
pick_nm() {
    local sample=$1 cand
    local cands=()
    case ${OCC[0]} in
        *gcc) cands+=("${OCC[0]%gcc}nm") ;;
    esac
    cands+=("$(dirname "${OCC[0]}")/llvm-nm")
    cands+=(llvm-nm)
    cands+=(/usr/lib/llvm-*/bin/llvm-nm)
    # On a macOS host the ELF-reading nm is the Xcode
    # toolchain's (through xcrun) or a Homebrew LLVM's; the
    # system nm reads Mach-O only and fails the functional
    # test below on these objects.
    if command -v xcrun >/dev/null 2>&1; then
        cand=$(xcrun -f llvm-nm 2>/dev/null)
        [ -n "$cand" ] && cands+=("$cand")
    fi
    cands+=(/opt/homebrew/opt/llvm/bin/llvm-nm
            /usr/local/opt/llvm/bin/llvm-nm)
    cands+=(nm)
    for cand in "${cands[@]}"; do
        [ -x "$(command -v "$cand" 2>/dev/null)" ] ||         [ -x "$cand" ] || continue
        if "$cand" -u "$sample" >/dev/null 2>&1; then
            echo "$cand"
            return 0
        fi
    done
    return 1
}

audit_undefined() {
    local report=$WORK/symbol-audit.txt
    local archives=(libcurl.a libpcre2.a libpcre2-posix.a
                    libmbedtls.a libmbedx509.a libmbedcrypto.a libpqc.a
                    libtinycoro.a)
    local nm_bin
    if ! nm_bin=$(pick_nm "$LIBDIR/libcurl.a"); then
        echo "WARNING: no nm on this machine can read the $TRIPLE"              "objects; undefined-symbol audit deferred" >&2
        return 0
    fi
    : > "$report"
    echo "undefined-symbol audit for $TRIPLE (nm: $nm_bin)" >> "$report"
    local bad_re='^__stack_chk_(fail|guard)$|_chk$|^__aarch64_|^__(bswap|clz|ctz|popcount)(si|di)2$|^__(divti3|udivti3|modti3|umodti3|multi3|powiti2|fixsfti|fixdfti|fixunssfti|fixunsdfti|floattisf|floattidf|floatuntisf|floatuntidf)$'
    # The provided set is the target libc/libm plus libtcc1:
    # names libtcc1.a defines (its upstream members and the
    # compiler-runtime helpers appended to it) are provided
    # at every link and are subtracted before the ban list
    # below is applied.
    local tcc1_defs=""
    local tcc1_a
    for tcc1_a in "$DIST/lib/tcc/libtcc1.a" \
                  "$DIST/lib/tcc/win32/lib/libtcc1.a"; do
        if [ -f "$tcc1_a" ]; then
            tcc1_defs=$("$nm_bin" --defined-only "$tcc1_a" \
                2>/dev/null | awk '{print $NF}' | sort -u)
            break
        fi
    done
    local a syms defs bad
    for a in "${archives[@]}"; do
        # The audited set is what stays undefined after the
        # archive's own members resolve each other: nm -u
        # lists every member's references, including the ones
        # satisfied inside the same archive.
        syms=$("$nm_bin" -u "$LIBDIR/$a" 2>/dev/null |                awk '{print $NF}' | sort -u)
        defs=$("$nm_bin" --defined-only "$LIBDIR/$a" 2>/dev/null |                awk '{print $NF}' | sort -u)
        syms=$(comm -23 <(echo "$syms") <(echo "$defs"))
        if [ -n "$tcc1_defs" ]; then
            syms=$(comm -23 <(echo "$syms") <(echo "$tcc1_defs"))
        fi
        echo "== $a: $(echo "$syms" | grep -c .) undefined symbols" >> "$report"
        echo "$syms" >> "$report"
        bad=$(echo "$syms" | grep -E "$bad_re" || true)
        if [ "$FAMILY" = darwin ]; then
            # Mach-O symbol names carry one leading underscore
            # the ELF spelling does not; check that spelling
            # too.
            bad="$bad
$(echo "$syms" | sed 's/^_//' | grep -E "$bad_re" || true)"
            bad=$(echo "$bad" | sed '/^$/d' | sort -u)
        fi
        if [ "$FAMILY" = android ]; then
            # __FD_SET_chk and family are bionic's own libc
            # surface: bionic implements its fortified select
            # in libc, the staged bionic exports them, and
            # the TCC-built libraries this build replaces
            # referenced them in exactly the same way. They
            # are target libc symbols here, not a compiler
            # add-on.
            bad=$(echo "$bad" | grep -v '^__FD_\(SET\|CLR\|ISSET\)_chk$' || true)
        fi
        if [ -n "$bad" ]; then
            echo "FAIL: $a references compiler-runtime symbols:" >&2
            echo "$bad" >&2
            exit 1
        fi
    done
    echo "symbol audit: no compiler-runtime symbols in the eight archives ($TRIPLE)"
}

# The post-quantum library: the vendored FIPS 203 / FIPS 204
# parameter sets (vendor-pqc/, public domain) plus the PSA slice
# in libs-config/pqc/. Each parameter set is compiled in its own
# object directory: the sets ship same-named sources and headers
# with different contents.
build_pqc() {
    local pairs=("ml-kem-512:glue_mlkem512" "ml-kem-768:glue_mlkem768"
                 "ml-kem-1024:glue_mlkem1024" "ml-dsa-44:glue_mldsa44"
                 "ml-dsa-65:glue_mldsa65" "ml-dsa-87:glue_mldsa87")
    local pair scheme glue sdir
    # The vendored compat.h (included by the ML-KEM verify.c
    # files) selects a compiler face: its GCC face enables an
    # inline-asm optimization barrier the target TCC cannot
    # compile (and does not need: verify.c and kem.c are
    # separate translation units here, the case the barrier's
    # own comment exempts), while its MSVC face is inert for
    # the clean implementations. When the target TCC compiles
    # the vendored sources (the windows family), present the
    # MSVC face; the optimizing compilers present their own.
    local gnuc_defs=()
    if [ "$OPT_MODE" -eq 0 ]; then
        gnuc_defs=(-D_MSC_VER=1930)
    fi
    for pair in "${pairs[@]}"; do
        scheme=${pair%%:*}
        glue=${pair##*:}
        sdir=$WORK/pqc-obj-$scheme
        compile_list "$WORK/pqc-$scheme.log" "$sdir" \
            "$ROOT/vendor-pqc/$scheme"/*.c \
            "$ROOT/libs-config/pqc/$glue.c" -- \
            "${SYSINCFLAGS[@]}" \
            "${gnuc_defs[@]}" \
            -I"$INCDIR" \
            -I"$ROOT/libs-config/pqc-shim" \
            -I"$ROOT/vendor-pqc/common" \
            -I"$ROOT/vendor-pqc/$scheme" \
            -I"$ROOT/libs-config/pqc"
    done
    compile_list "$WORK/pqc-core.log" "$WORK/pqc-core" \
        "$ROOT/vendor-pqc/common/fips202.c" \
        "$ROOT/libs-config/pqc/psa_pqc.c" \
        "$ROOT/libs-config/pqc/psa_pqc_kem.c" \
        "$ROOT/libs-config/pqc/psa_pqc_dsa.c" \
        "$ROOT/libs-config/pqc/psa_pqc_export.c" -- \
        "${SYSINCFLAGS[@]}" \
        -I"$INCDIR" \
        -I"$ROOT/libs-config/pqc-shim" \
        -I"$ROOT/vendor-pqc/common" \
        -I"$ROOT/libs-config/pqc"
    # The archive spans all seven object directories (the
    # parameter sets have same-named members, so the objects
    # cannot be merged into one directory first).
    if [ "$FAMILY" = darwin ]; then
        local d
        for d in "$WORK"/pqc-obj-* "$WORK/pqc-core"; do
            _tinyc_darwin_objclean "${OCC[0]}" "$d"/*.o
        done
    fi
    rm -f "$LIBDIR/libpqc.a"
    "$TCC" -ar rcs "$LIBDIR/libpqc.a" \
        "$WORK"/pqc-obj-*/*.o "$WORK/pqc-core"/*.o
    echo "pqc: $(fsize "$LIBDIR/libpqc.a") bytes"
}

# ---------------- libtinycoro ----------------
# The ucontext coroutine surface (getcontext, setcontext,
# makecontext, swapcontext) as a bundled library, in
# libs-config/coro/.  Where the target's C library provides
# the four functions itself (glibc on the linux-gnu targets,
# libSystem on the x86_64 darwin target) the archive carries
# an empty unit and the system's implementation is the one a
# program gets.  Where it does not — bionic declares and
# exports none of them, msvcrt has no such surface, and the
# arm64 darwin system implementation keeps the machine
# context in storage an ordinarily compiled program does
# not have (see ucontext_darwin_arm64.c) — the bundled
# implementation is compiled here, and the same object is
# also appended to the target's libtcc1.a, so a program
# using <ucontext.h> links with no extra flag (the win32
# pthread precedent: pthread programs need no extra link
# flag either).
build_coro() {
    local src="$ROOT/libs-config/coro/ucontext_native.c"
    local impl=0
    case $FAMILY in
        android) src="$ROOT/libs-config/coro/ucontext_android.c"
                 impl=1 ;;
        windows) src="$ROOT/libs-config/coro/ucontext_windows.c"
                 impl=1 ;;
        darwin)
            if [ "$TRIPLE" = arm64-apple-darwin ]; then
                src="$ROOT/libs-config/coro/ucontext_darwin_arm64.c"
                impl=1
            fi
            ;;
    esac
    compile_list "$WORK/coro.log" "$WORK/coro/obj" "$src" -- \
        "${SYSINCFLAGS[@]}" -I"$INCDIR"
    archive "$LIBDIR/libtinycoro.a" "$WORK/coro/obj"
    echo "coro: $(fsize "$LIBDIR/libtinycoro.a") bytes"
    if [ "$impl" = 1 ]; then
        coro_libtcc1_append "$WORK/coro/obj"/*.o
    fi
}

# Append the coroutine object to the target's libtcc1.a
# under the fixed member name tinyc-coro.o (a rebuild over
# an existing dist replaces the member).  The append goes
# through a GNU-format ar: TCC's own -ar treats the output
# as a fresh archive and would drop the existing members
# (see libtcc1_add_compat in tools/opt-cc.sh, which appends
# the same way).
coro_libtcc1_append() {
    local obj=$1
    local arc="" cand
    for cand in "$DIST/lib/tcc/libtcc1.a" \
                "$DIST/lib/tcc/win32/lib/libtcc1.a"; do
        if [ -f "$cand" ]; then arc=$cand; break; fi
    done
    if [ -z "$arc" ]; then
        echo "coro: no libtcc1.a under $DIST" >&2
        exit 1
    fi
    local ccbin=${OCC[0]}
    local arbin=""
    for cand in "${ccbin%%gcc}ar" "${ccbin%%clang}ar" \
                "$(dirname "$ccbin")/llvm-ar" llvm-ar ar; do
        if command -v "$cand" >/dev/null 2>&1; then
            arbin=$(command -v "$cand")
            break
        fi
    done
    if [ -z "$arbin" ]; then
        echo "coro: no ar available for $TRIPLE" >&2
        exit 1
    fi
    mkdir -p "$WORK/coro/libtcc1"
    cp "$obj" "$WORK/coro/libtcc1/tinyc-coro.o"
    if ! "$arbin" rcs "$arc" "$WORK/coro/libtcc1/tinyc-coro.o"; then
        echo "coro: cannot append tinyc-coro.o to $arc" >&2
        exit 1
    fi
    if ! "$arbin" t "$arc" | grep -qx 'tinyc-coro.o'; then
        echo "coro: tinyc-coro.o not in $arc after the append" >&2
        exit 1
    fi
    echo "coro: tinyc-coro.o appended to $arc"
}

prepare_curl_src
stage_headers
build_pcre2
build_mbedtls
build_curl
build_pqc
build_coro
audit_undefined
echo "default libs staged for $TRIPLE ($FAMILY) in $DIST"
