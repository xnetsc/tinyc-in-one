# Optimizing-compiler resolution and libtcc1 rebuild helpers
# for the code the packages bundle but TCC does not itself
# compile well: the default libraries (libcurl, PCRE2, mbedTLS)
# and the C objects of libtcc1.a. That code is linked into user
# programs, so it is built with the target's optimizing C
# compiler at -O3; TCC's code generation has no optimization
# passes and would leave it at O0 quality. Sourced by build.sh
# and tools/build_default_libs.sh (build_default_libs.sh also
# documents the arrangement).
#
#   tinyc_opt_cc <triple>
#       Echoes the optimizing compiler command for the triple
#       (the compiler plus any target-selection flags), or
#       nothing when this machine has none. TINYC_LIBS_CC
#       overrides the mapping wholesale.
#
#   tinyc_libtcc1_cc <triple>
#       Same, for libtcc1's C objects. One difference: the
#       darwin archives hold ELF objects by upstream design
#       (the Mach-O writer consumes ELF .o files at link
#       time), so the darwin entries resolve to the ELF
#       compiler of the same CPU, not to a Mach-O compiler.
#
# Mapping, first match wins. A clang -target form is the
# fallback when the named compiler is absent: the linux-gnu
# gcc crosses do not exist on a macOS runner, but its clang
# targets every triple.
#   *-linux-gnu     <triple>-gcc; gcc when it targets the
#                   triple; clang -target <triple>
#   *-linux-android the NDK's <triple><api>-clang (the api
#                   level comes from TINYC_ANDROID_API,
#                   default 30, the level build.sh uses; the
#                   NDK is found on PATH or under
#                   $ANDROID_NDK_HOME / $ANDROID_NDK_ROOT);
#                   clang -target <triple><api>
#   *-w64-mingw32   none. TCC's object format is ELF on every
#                   target, PE included - the PE writer
#                   converts ELF objects when it writes the
#                   executable - while compilers for Windows
#                   targets emit COFF, which neither TCC's
#                   archiver (tcctools.c reads ELF members
#                   only) nor its linker accepts. The target's
#                   bundled code therefore stays TCC-built.
#   *-apple-darwin  the ELF compiler of the same CPU, never
#                   a Mach-O compiler, for the same reason:
#                   the darwin archives hold ELF objects.
#                   The compiler is the same-CPU ELF gcc
#                   where one exists; on a macOS host, which
#                   has none, it is the host clang behind
#                   tools/clang-elf-darwin.sh (an ELF -target
#                   form plus a symbol-prefix rename - clang
#                   has no -fleading-underscore), gated on
#                   that wrapper's probe of the LLVM
#                   binutils the rename needs. For the
#                   libraries the compiler also gets the
#                   target's platform macros (__APPLE__
#                   defined, the Linux ones removed): the
#                   library sources select their platform
#                   code by those macros, and the set matches
#                   what the shipped compiler itself
#                   predefines for the target.

_tinyc_ndk_clang() { # <triple> <api>
    local want="$1$2-clang" base cand
    if command -v "$want" >/dev/null 2>&1; then
        command -v "$want"
        return 0
    fi
    local bases=("${ANDROID_NDK_HOME:-}" "${ANDROID_NDK_ROOT:-}" \
                 "${NDK_HOME:-}")
    # The CI jobs hand the build TINYC_NDK_SYSROOT, which
    # points inside the NDK tree; its root is the NDK home.
    case ${TINYC_NDK_SYSROOT:-} in
        */toolchains/*) bases+=("${TINYC_NDK_SYSROOT%%/toolchains/*}") ;;
    esac
    for base in "${bases[@]}"; do
        [ -n "$base" ] || continue
        for cand in "$base"/toolchains/llvm/prebuilt/*/bin/"$want"; do
            if [ -x "$cand" ]; then
                echo "$cand"
                return 0
            fi
        done
    done
    return 1
}

_tinyc_cc_for() { # <triple> <for-libtcc1:0|1>
    local triple=$1 libtcc1=$2 api cc
    if [ -n "${TINYC_LIBS_CC:-}" ]; then
        echo "$TINYC_LIBS_CC"
        return 0
    fi
    case $triple in
        *-linux-gnu)
            if command -v "$triple-gcc" >/dev/null 2>&1; then
                echo "$triple-gcc"
            elif [ "$(gcc -dumpmachine 2>/dev/null)" = "$triple" ]; then
                echo "gcc"
            elif command -v clang >/dev/null 2>&1; then
                echo "clang -target $triple"
            fi
            ;;
        *-linux-android)
            api=${TINYC_ANDROID_API:-30}
            if cc=$(_tinyc_ndk_clang "$triple" "$api"); then
                echo "$cc"
            elif command -v clang >/dev/null 2>&1; then
                echo "clang -target $triple$api"
            fi
            ;;
        *-w64-mingw32)
            # No optimizing compiler: see the header (ELF-only
            # object consumption vs COFF producers).
            ;;
        *-apple-darwin)
            # ELF objects of the same CPU (see header), with
            # the Mach-O underscore prefix on every C symbol:
            # TCC's darwin objects carry it, and the archives'
            # consumers match names exactly. GCC prefixes
            # with -fleading-underscore; clang has no
            # equivalent flag for an ELF target, so on a
            # macOS host - which has no ELF gcc - the prefix
            # comes from tools/clang-elf-darwin.sh instead:
            # clang with an ELF -target, renaming the
            # object's global symbols after each compile.
            # The wrapper is offered only when its probe
            # passes on this machine; where neither compiler
            # form is available the target's bundled code
            # stays TCC-built.
            local arch=${triple%%-*}
            [ "$arch" = arm64 ] && arch=aarch64
            local elfcc=""
            if command -v "$arch-linux-gnu-gcc" >/dev/null 2>&1; then
                elfcc="$arch-linux-gnu-gcc"
            elif [ "$(gcc -dumpmachine 2>/dev/null)" = "$arch-linux-gnu" ]; then
                elfcc="gcc"
            fi
            # -fno-plt on top of the prefix: TCC's Mach-O
            # writer binds extern calls through the GOT, the
            # way TCC's own objects call; a direct CALL26/JUMP26
            # to an undefined extern from an archive member is
            # a relocation it cannot place (val=0 failures).
            if [ -n "$elfcc" ]; then
                if [ "$libtcc1" = 1 ]; then
                    echo "$elfcc -fleading-underscore -fno-plt"
                else
                    echo "$elfcc -D__APPLE__ -U__linux__ -U__linux -U__gnu_linux__ -fleading-underscore -fno-plt"
                fi
                return 0
            fi
            [ "$(uname -s)" = Darwin ] || return 0
            local wrap
            wrap="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/clang-elf-darwin.sh"
            [ -x "$wrap" ] || return 0
            "$wrap" --tinyc-probe >/dev/null 2>&1 || return 0
            if [ "$libtcc1" = 1 ]; then
                echo "$wrap -target $arch-linux-gnu -fno-plt"
            else
                echo "$wrap -target $arch-linux-gnu -D__APPLE__ -U__linux__ -U__linux -U__gnu_linux__ -fno-plt"
            fi
            ;;
    esac
}

tinyc_opt_cc()     { _tinyc_cc_for "$1" 0; }
tinyc_libtcc1_cc() { _tinyc_cc_for "$1" 1; }

# ----------------------------------------------------------------
# libtcc1 C-object rebuild.
#
# Upstream's lib/Makefile compiles libtcc1's C sources with the
# just-built TCC. The functions in those objects (the integer
# and soft-float helpers, the atomics and va_list support) run
# inside every program the shipped compiler links, so they are
# rebuilt here with the target's optimizing compiler at -O3.
# The assembly objects (alloca.S, atomic.S, alloca-bt.S,
# chkstk.S) are hand-written source, not compiler output, and
# stay exactly as upstream assembles them.
#
# opt_swap_object <SRC> <incmode> <TCCBIN> <source> <dest.o> <cc...>
#   Compiles <source> with <cc...> (the -O3 flag set below) and
#   with <TCCBIN> (upstream lib/Makefile's flags for the
#   family), and installs the optimizing build at <dest.o>
#   only when its defined global symbols cover the TCC
#   build's, with the same type letters, every additional
#   symbol stays inside TCC's own __tcc_ namespace, it
#   introduces no undefined reference the TCC build does
#   not already have (except _GLOBAL_OFFSET_TABLE_, which
#   TCC's own GOT construction defines at link time), and
#   it references none of the compiler-runtime symbols the
#   shipped sysroots do not provide (stack-protector and
#   _FORTIFY_SOURCE entry points, the libgcc wide-integer
#   helpers, the aarch64 outline atomics) - which is
#   exactly the surface upstream's own gcc build of these
#   sources produces (lib/Makefile's usegcc mode: under a
#   non-TCC compiler, builtin.c compiles its __tcc_builtin_*
#   fallbacks and stdatomic.c its __tcc_atomic_* names plus
#   __atomic_* aliases, none of which TCC's build emits and
#   none of which anything outside libtcc1 references).
#   The undefined set is part of the contract: a spelling
#   drift there is invisible to the defined-symbol comparison.
#   A non-TCC compiler compiling runmain.c for a Mach-O target
#   emits ___init_array_start (three underscores) where TCC's
#   __leading_underscore macro spells __init_array_start (two),
#   the name the linker defines - so the swapped object would
#   fail -run with unresolved references while every defined
#   symbol still matches. A rejection here only costs the -O3
#   build of that object: the TCC object is installed instead.
#   Otherwise the TCC build is installed. Either way the
#   outcome is echoed. <incmode> is unx or win (the two
#   XFLAGS families of lib/Makefile) or darwin (the staged
#   darwin headers build_darwin compiles against, passed via
#   $TINYC_DARWIN_DIST). $TINYC_SWAP_EXTRA_FLAGS, when set,
#   is added to both compiles (the native bounds-check
#   objects: -g, and -DBCHECK_RUN for bcheck_run.o). When the
#   TCC reference build itself fails, <dest.o> is left
#   untouched - for a libtcc1 member the upstream make then
#   compiles it with TCC as before - and a warning is echoed.
#
# libtcc1_recompile <SRC> <CT> <cc...>
#   Applies opt_swap_object to every C object of the libtcc1
#   set for cross target <CT> (x86_64, x86_64-osx,
#   x86_64-win32, arm64, arm64-osx, riscv64), or for a native
#   set named native-x86_64 / native-arm64, writing
#   $SRC/lib/<CT-><name>.o (unprefixed for a native set) ahead
#   of the upstream lib make, which then assembles the
#   archive from them unchanged (object names and order are
#   upstream's). For a native set the objects already exist
#   (the full make ran first); the caller re-runs the lib
#   make after this to reassemble the archive, and loose
#   native-only objects (runmain.o and friends) are the
#   caller's own opt_swap_object calls.

# The code generation model is the compiler's default
# (position-independent): absolute-addressed data references
# from optimizing-compiler objects are what TCC's linker
# resolves least reliably - with -fno-pic -fno-pie the
# aarch64 libcurl build read its allocator table through an
# address 0x310 bytes away from the table's linked location
# and crashed in curl_global_init, while the default model,
# which reaches externs through the GOT, links and runs
# correctly. The same flags therefore apply to the runtime
# objects here and to the default libraries.
# -fno-strict-aliasing as in the libraries' flags (see
# tools/build_default_libs.sh): vendored C that type-puns
# must not meet a TBAA-exploiting optimizer.
# -fstack-clash-protection is the one stack-hardening face
# these objects can carry: its page-by-page frame probes are
# plain instructions in the prologue and reference nothing,
# so the self-containment audit below (which rejects any
# __stack_chk_* reference) still passes, and a frame too
# large for the stack it runs on faults on the guard page
# instead of writing past it. The canary face stays off
# (-fno-stack-protector): __stack_chk_fail/__stack_chk_guard
# are precisely the references the audit rejects, so an
# object carrying them would be swapped back out. Compilers
# without clash code generation for a target accept the
# flag and emit no probes (gcc for riscv64), or drop it
# with a warning (the NDK clang for aarch64-android); the
# objects are unchanged there.
TINYC_LIBTCC1_COPT="-O3 -fno-stack-protector -fstack-clash-protection -D_FORTIFY_SOURCE=0 -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-strict-aliasing"

_tinyc_nm_for() { # <cc...> -- echoes an nm that reads the objects
    local cc=$1 cand
    case $cc in
        *gcc) cand="${cc%gcc}nm"; command -v "$cand" >/dev/null 2>&1 && { echo "$cand"; return; } ;;
    esac
    cand="$(dirname "$cc")/llvm-nm"
    [ -x "$cand" ] && { echo "$cand"; return; }
    # The objects are ELF on every target; a macOS host's
    # system nm reads Mach-O only, so there the ELF-reading
    # nm is the Xcode toolchain's (through xcrun) or a
    # Homebrew LLVM's.
    if command -v xcrun >/dev/null 2>&1; then
        cand=$(xcrun -f llvm-nm 2>/dev/null)
        [ -n "$cand" ] && [ -x "$cand" ] && { echo "$cand"; return; }
    fi
    for cand in /opt/homebrew/opt/llvm/bin/llvm-nm \
                /usr/local/opt/llvm/bin/llvm-nm; do
        [ -x "$cand" ] && { echo "$cand"; return; }
    done
    command -v llvm-nm >/dev/null 2>&1 && { command -v llvm-nm; return; }
    echo nm
}

_tinyc_global_syms() { # <nm> <obj> -- "name type" lines
    "$1" -g --defined-only "$2" 2>/dev/null | \
        awk 'NF >= 3 {print $NF, $(NF-1)}' | sort -u
}

_tinyc_undef_syms() { # <nm> <obj> -- undefined symbol names
    "$1" -u "$2" 2>/dev/null | awk '{print $NF}' | sort -u
}

opt_swap_object() {
    local SRC=$1 incmode=$2 TCCBIN=$3 source=$4 dest=$5
    shift 5
    local CC=("$@")
    local tmp opt_o tcc_o
    tmp=$(mktemp -d)
    opt_o=$tmp/opt.o
    tcc_o=$tmp/tcc.o
    local CINCS TCCFLAGS
    case $incmode in
        unx)
            CINCS=(-I"$SRC/include" -I"$SRC")
            if [ -n "${TINYC_TARGET_DIST:-}" ] && \
               [ -d "$TINYC_TARGET_DIST/lib/tcc/include-libc" ] && \
               [ "${#CC[@]}" -gt 0 ]; then
                # The optimizing compiler reads the target's
                # staged libc headers - the same set the
                # default libraries are compiled against -
                # then its own builtin headers, then TCC's.
                # Its installation's target headers are not
                # the target's: a cross compiler's sysroot is
                # a different (and on some machines partial)
                # header set than the one the product ships.
                local BI
                BI=$("${CC[0]}" -print-file-name=include 2>/dev/null)
                CINCS=(-nostdinc
                       -I"$TINYC_TARGET_DIST/lib/tcc/include-libc"
                       ${BI:+-I"$BI"}
                       -I"$SRC/include" -I"$SRC")
            fi
            TCCFLAGS=(-B"$SRC" -I"$SRC")
            ;;
        win)
            CINCS=(-I"$SRC/win32/include" -I"$SRC/win32/include/winapi" \
                   -I"$SRC/include" -I"$SRC")
            TCCFLAGS=(-B"$SRC/win32" -I"$SRC/include" -I"$SRC")
            ;;
        darwin)
            CINCS=(-I"$TINYC_DARWIN_DIST/lib/tcc/include-libc" \
                   -I"$TINYC_DARWIN_DIST/lib/tcc/include")
            TCCFLAGS=(-I"$TINYC_DARWIN_DIST/lib/tcc/include-libc" \
                      -I"$TINYC_DARWIN_DIST/lib/tcc/include")
            ;;
        *) echo "opt_swap_object: unknown incmode $incmode" >&2; return 1 ;;
    esac
    local name=$(basename "$dest")
    if ! "$TCCBIN" "${TCCFLAGS[@]}" $TINYC_SWAP_EXTRA_FLAGS \
            -c "$source" -o "$tcc_o" >"$tmp/tcc.log" 2>&1; then
        echo "libtcc1: WARNING: TCC reference build failed for" \
             "$source; $name left to the upstream build" >&2
        tail -5 "$tmp/tcc.log" >&2
        rm -rf "$tmp"
        return 0
    fi
    # aarch64 objects (by the reference object's ELF machine
    # id) get two adjustments. -mno-outline-atomics: the
    # __aarch64_* outline helpers are a libgcc surface the
    # shipped sysroots do not provide. And __arm64_clear_cache
    # is a TCC compiler builtin (tcctok.h) that TCC compiles
    # to the inline cache-flush sequence with no symbol
    # reference; the optimizing compilers' spelling of the
    # same builtin is substituted so the reference does not
    # dangle (armflush.c is its one caller in the runtime).
    local ARCHFLAGS=()
    case "$(od -An -tu1 -j18 -N2 "$tcc_o" 2>/dev/null | \
            awk '{print $1 + $2 * 256}')" in
        183) # AArch64
            ARCHFLAGS=(-mno-outline-atomics
                       '-D__arm64_clear_cache=__builtin___clear_cache')
            ;;
        243) # RISC-V: the same TCC builtin, riscv spelling
            ARCHFLAGS=('-D__riscv64_clear_cache=__builtin___clear_cache')
            ;;
    esac
    if [ "${#CC[@]}" -eq 0 ] || \
       ! "${CC[@]}" $TINYC_LIBTCC1_COPT $TINYC_SWAP_EXTRA_FLAGS \
            "${ARCHFLAGS[@]}" "${CINCS[@]}" -c "$source" -o "$opt_o" \
            >"$tmp/cc.log" 2>&1; then
        echo "libtcc1: $name: optimizing build unavailable, TCC object kept"
        [ -s "$tmp/cc.log" ] && head -3 "$tmp/cc.log"
        cp "$tcc_o" "$dest"
        rm -rf "$tmp"
        return 0
    fi
    # Darwin-bound objects are cleaned whichever include
    # mode compiled them: the osx libtcc1 members carry the
    # unx include mode, so the target is recognized by the
    # -osx- in the object name as well as by incmode.
    if [ "$incmode" = darwin ]; then
        _tinyc_darwin_objclean "${CC[0]}" "$opt_o"
    else
        case $dest in
            *-osx-*) _tinyc_darwin_objclean "${CC[0]}" "$opt_o" ;;
        esac
    fi
    local nm=$(_tinyc_nm_for "${CC[0]}")
    _tinyc_global_syms "$nm" "$tcc_o" > "$tmp/tcc.syms"
    _tinyc_global_syms "$nm" "$opt_o" > "$tmp/opt.syms"
    # Every libtcc1 C member defines global symbols; an
    # empty reference list means the nm at hand cannot read
    # the objects (a Mach-O-only nm facing ELF objects), so
    # the comparison below would verify nothing. Keep the
    # TCC object and say so.
    if [ ! -s "$tmp/tcc.syms" ]; then
        echo "libtcc1: $name: symbol check unavailable" \
             "(no symbols read from the TCC reference object)," \
             "TCC object kept"
        cp "$tcc_o" "$dest"
        rm -rf "$tmp"
        return 0
    fi
    cut -d' ' -f1 "$tmp/tcc.syms" > "$tmp/tcc.names"
    cut -d' ' -f1 "$tmp/opt.syms" > "$tmp/opt.names"
    local missing extras shared typediff foreign
    missing=$(comm -23 "$tmp/tcc.names" "$tmp/opt.names")
    extras=$(comm -13 "$tmp/tcc.names" "$tmp/opt.names")
    shared=$(comm -12 "$tmp/tcc.names" "$tmp/opt.names")
    typediff=$(echo "$shared" | while read -r s; do
        [ "$(awk -v s="$s" '$1 == s' "$tmp/tcc.syms")" = \
          "$(awk -v s="$s" '$1 == s' "$tmp/opt.syms")" ] || echo "$s"
    done)
    # The __tcc_ namespace test tolerates the one leading
    # underscore darwin objects add to every C name.
    foreign=$(echo "$extras" | grep -vE '^_?__tcc_' || true)
    # The optimizing object must not reference the compiler
    # runtime surfaces the shipped sysroots do not provide
    # (the same classes the default libraries' audit forbids,
    # plus the Mach-O underscore spellings for darwin).
    local badref
    badref=$("$nm" -u "$opt_o" 2>/dev/null | awk '{print $NF}' | \
        sed 's/^_//' | \
        grep -E '^__stack_chk_(fail|guard)$|_chk$|^__aarch64_|^__(divti3|udivti3|modti3|umodti3|multi3|powiti2)$' || true)
    # Nor may it introduce an undefined reference the TCC
    # build does not have: the link can only satisfy what the
    # TCC build needs, plus _GLOBAL_OFFSET_TABLE_, which
    # TCC's GOT construction defines (tccelf.c build_got).
    local newundef
    _tinyc_undef_syms "$nm" "$tcc_o" > "$tmp/tcc.undef"
    _tinyc_undef_syms "$nm" "$opt_o" > "$tmp/opt.undef"
    newundef=$(comm -13 "$tmp/tcc.undef" "$tmp/opt.undef" | \
        grep -vx "_GLOBAL_OFFSET_TABLE_" || true)
    if [ -z "$missing" ] && [ -z "$typediff" ] && [ -z "$foreign" ] && \
       [ -z "$badref" ] && [ -z "$newundef" ]; then
        if [ -n "$extras" ]; then
            echo "libtcc1: $name: optimizing compiler (-O3); the TCC" \
                 "build's symbols are all present, plus:" \
                 "$(echo $extras)"
        else
            echo "libtcc1: $name: optimizing compiler (-O3), symbol set verified"
        fi
        cp "$opt_o" "$dest"
    else
        echo "libtcc1: $name: symbol check failed" \
             "(missing: $(echo $missing);" \
             "type-changed: $(echo $typediff);" \
             "foreign extras: $(echo $foreign);" \
             "unprovidable references: $(echo $badref);" \
             "undefined added: $(echo $newundef)), TCC object kept"
        cp "$tcc_o" "$dest"
    fi
    rm -rf "$tmp"
}

# The C members of each libtcc1 set, mirroring lib/Makefile's
# OBJ-<target> lists (the .S members are not listed: they are
# not compiler output). Format: <object basename>|<source path
# relative to $SRC>|<incmode>. crt1w/wincrt1w are built from
# crt1.c/wincrt1.c by lib/Makefile's own rules.
_libtcc1_c_members() { # <CT>
    case $1 in
        x86_64|x86_64-osx|native-x86_64)
            echo "libtcc1|lib/libtcc1.c|unx"
            echo "stdatomic|lib/stdatomic.c|unx"
            echo "builtin|lib/builtin.c|unx"
            echo "va_list|lib/va_list.c|unx"
            [ "$1" = x86_64-osx ] || echo "dsohandle|lib/dsohandle.c|unx"
            [ "$1" = native-x86_64 ] && echo "tcov|lib/tcov.c|unx"
            ;;
        native-arm64)
            echo "lib-arm64|lib/lib-arm64.c|unx"
            echo "stdatomic|lib/stdatomic.c|unx"
            echo "builtin|lib/builtin.c|unx"
            echo "armflush|lib/armflush.c|unx"
            echo "dsohandle|lib/dsohandle.c|unx"
            echo "tcov|lib/tcov.c|unx"
            ;;
        x86_64-win32)
            echo "libtcc1|lib/libtcc1.c|win"
            echo "stdatomic|lib/stdatomic.c|win"
            echo "builtin|lib/builtin.c|win"
            echo "crt1|win32/lib/crt1.c|win"
            echo "crt1w|win32/lib/crt1.c|win"
            echo "wincrt1|win32/lib/wincrt1.c|win"
            echo "wincrt1w|win32/lib/wincrt1.c|win"
            echo "dllcrt1|win32/lib/dllcrt1.c|win"
            echo "dllmain|win32/lib/dllmain.c|win"
            echo "winex|win32/lib/winex.c|win"
            ;;
        arm64|arm64-osx|riscv64)
            echo "lib-arm64|lib/lib-arm64.c|unx"
            echo "stdatomic|lib/stdatomic.c|unx"
            echo "builtin|lib/builtin.c|unx"
            if [ "$1" != arm64-osx ]; then
                echo "armflush|lib/armflush.c|unx"
                echo "dsohandle|lib/dsohandle.c|unx"
            fi
            ;;
        *) echo "libtcc1_recompile: unknown target $1" >&2; return 1 ;;
    esac
}

# _tinyc_darwin_objclean <compiler> <obj...>
#
# Post-processes optimizing-compiler objects bound for a
# darwin archive: GCC emits a .note.GNU-stack section that
# TCC's Mach-O writer refuses to map, and (x86_64) an
# undefined _GLOBAL_OFFSET_TABLE_ anchor that no relocation
# references and the Mach-O writer cannot resolve. Both are
# removed with the toolchain's objcopy. Silent when no
# objcopy is at hand; the link then names the problem.
_tinyc_darwin_objclean() {
    local cc=$1
    shift
    local oc=""
    local cand
    local cands=("${cc%%gcc}objcopy" objcopy
                 "$(dirname "$cc" 2>/dev/null)/llvm-objcopy"
                 /opt/homebrew/opt/llvm/bin/llvm-objcopy
                 /usr/local/opt/llvm/bin/llvm-objcopy
                 llvm-objcopy)
    # A macOS host's objcopy sources are the same as its
    # nm's (see _tinyc_nm_for): the Xcode toolchain's or a
    # Homebrew LLVM's.
    if command -v xcrun >/dev/null 2>&1; then
        cand=$(xcrun -f llvm-objcopy 2>/dev/null)
        [ -n "$cand" ] && cands=("$cand" "${cands[@]}")
    fi
    for cand in "${cands[@]}"; do
        if command -v "$cand" >/dev/null 2>&1; then
            oc=$(command -v "$cand")
            break
        fi
    done
    [ -n "$oc" ] || return 0
    local o
    for o in "$@"; do
        "$oc" --remove-section .note.GNU-stack \
               --remove-section .comment \
               --strip-symbol _GLOBAL_OFFSET_TABLE_ "$o" 2>/dev/null || true
    done
}

# libtcc1_add_compat <triple> <dist> <tccbin>
#
# Appends the compiler-runtime helpers of
# tools/compiler-rt-compat.c to the target's libtcc1.a. On
# riscv64 the base ISA has no byte-swap instruction, so the
# optimizing compiler emits __bswapsi2/__bswapdi2 calls for
# the bundled libraries; neither the target libc nor the
# upstream libtcc1 carries those names (TCC compiles the
# builtins inline). libtcc1.a is the archive every link
# includes unconditionally, so carrying the helpers there
# means user programs resolve them with no extra -l, no
# extra file and no change of invocation. Other targets'
# compilers inline the byte swaps; nothing is appended.
libtcc1_add_compat() {
    local triple=$1 dist=$2 tccbin=$3
    case $triple in
        riscv64-*) ;;
        *) return 0 ;;
    esac
    local arc=""
    local cand
    for cand in "$dist/lib/tcc/libtcc1.a" \
                "$dist/lib/tcc/win32/lib/libtcc1.a"; do
        if [ -f "$cand" ]; then arc=$cand; break; fi
    done
    if [ -z "$arc" ]; then
        echo "libtcc1 compat: no libtcc1.a under $dist" >&2
        return 1
    fi
    local ccstr
    ccstr=$(tinyc_libtcc1_cc "$triple")
    if [ -z "$ccstr" ]; then
        echo "libtcc1 compat: no optimizing compiler for" \
             "$triple; helpers not added" >&2
        return 0
    fi
    local srcdir
    srcdir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
    local tmp
    tmp=$(mktemp -d)
    # The member name stays within the 15 characters the
    # archive readers in this toolchain handle uniformly.
    if ! $ccstr $TINYC_LIBTCC1_COPT -nostdinc \
            -c "$srcdir/compiler-rt-compat.c" \
            -o "$tmp/tcc-rt-compat.o" >"$tmp/cc.log" 2>&1; then
        echo "libtcc1 compat: compile failed for $triple" >&2
        head -3 "$tmp/cc.log" >&2
        rm -rf "$tmp"
        return 1
    fi
    # The append goes through a GNU-format ar: TCC's own
    # -ar treats the output as a fresh archive and would
    # drop the existing members (measured: the archive came
    # back holding only the new member). GNU ar inserts the
    # member and rebuilds the index; TCC reads the result
    # like any system archive.
    local ccbin=${ccstr%% *}
    local arbin=""
    local cand
    for cand in "${ccbin%%gcc}ar" \
                "$(dirname "$ccbin" 2>/dev/null)/llvm-ar" \
                llvm-ar ar; do
        if command -v "$cand" >/dev/null 2>&1; then
            arbin=$(command -v "$cand")
            break
        fi
    done
    if [ -z "$arbin" ]; then
        echo "libtcc1 compat: no ar available for $triple" >&2
        rm -rf "$tmp"
        return 1
    fi
    local before after
    before=$("$arbin" t "$arc" | wc -l)
    if ! "$arbin" rcs "$arc" "$tmp/tcc-rt-compat.o"; then
        echo "libtcc1 compat: cannot append to $arc" >&2
        rm -rf "$tmp"
        return 1
    fi
    after=$("$arbin" t "$arc" | wc -l)
    if [ "$after" -ne $((before + 1)) ]; then
        echo "libtcc1 compat: member count $before -> $after," \
             "expected +1" >&2
        rm -rf "$tmp"
        return 1
    fi
    echo "libtcc1: tcc-rt-compat.o (bswap/clz/ctz/popcount" \
         "helpers) appended to $triple libtcc1.a" \
         "($before -> $after members)"
    rm -rf "$tmp"
}

libtcc1_recompile() { # <SRC> <CT> <cc...>
    local SRC=$1 CT=$2
    shift 2
    local CC=("$@")
    if [ "${#CC[@]}" -eq 0 ]; then
        echo "libtcc1: $CT: no optimizing compiler for this target; TCC-built objects kept"
        return 0
    fi
    local TCCBIN=$SRC/tcc X=""
    case $CT in
        native-*) ;;
        *)
            TCCBIN=$SRC/$CT-tcc
            [ -x "$TCCBIN" ] || TCCBIN=$SRC/$CT-tcc.exe
            X="$CT-"
            ;;
    esac
    local line name src incmode
    _libtcc1_c_members "$CT" | while IFS='|' read -r name src incmode; do
        opt_swap_object "$SRC" "$incmode" "$TCCBIN" "$SRC/$src" \
            "$SRC/lib/$X$name.o" "${CC[@]}"
    done
}
