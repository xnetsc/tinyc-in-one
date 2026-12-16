# Optimizing-compiler resolution and libtcc1 rebuild helpers
# for the code the packages bundle but TCC does not itself
# compile well: the default libraries (libcurl, PCRE2, mbedTLS)
# and the objects of libtcc1.a. That code is linked into user
# programs, so it is built with the target's optimizing C
# compiler at -O3; TCC's code generation has no optimization
# passes and would leave it at O0 quality. The windows target
# is the one exception, by platform decision: its bundled code
# is built with the target TCC. No optimizing compiler can
# build it - the ELF compilers for the MS x64 convention
# (gcc -mabi=ms) use the LP64 data model while the shipped
# Win32 headers assume LLP64, and the compilers that do use
# LLP64 for Windows targets emit COFF, which neither TCC's
# archiver nor its linker reads. Every other target's bundled
# code is built with its optimizing compiler, and a target
# with no working optimizing compiler on the build machine
# fails the build instead of falling back to a TCC build.
# Sourced by build.sh and
# tools/build_default_libs.sh (build_default_libs.sh also
# documents the arrangement).
#
#   tinyc_opt_cc <triple>
#       Echoes the optimizing compiler command for the triple
#       (the compiler plus any target-selection flags), or
#       nothing when this machine has none. TINYC_LIBS_CC
#       overrides the mapping wholesale.
#
#   tinyc_libtcc1_cc <triple>
#       Same, for libtcc1's objects. One difference: the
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
#   *-w64-mingw32   none. The windows target's bundled code
#                   is built with the target TCC (see the
#                   header note): TCC's object format is ELF
#                   on every target, PE included, and no
#                   optimizing compiler produces LLP64 ELF
#                   objects for the MS x64 convention.
#   *-apple-darwin  the ELF compiler of the same CPU, never
#                   a Mach-O compiler, for the same reason:
#                   the darwin archives hold ELF objects.
#                   For the libraries of arm64-apple-darwin
#                   the compiler is clang with -target
#                   arm64-apple-darwin-elf, through the
#                   symbol-rename wrapper
#                   tools/clang-elf-darwin.sh: that triple
#                   carries the Darwin calling convention -
#                   variadic arguments on the stack in both
#                   directions and a char* va_list - which
#                   the AAPCS64 compilers get wrong, and the
#                   target's platform macros (__APPLE__ and
#                   __MACH__ predefined, the Linux ones
#                   absent), while the wrapper adds the
#                   Mach-O underscore prefix clang cannot
#                   emit for an ELF target (its
#                   __USER_LABEL_PREFIX__ for the triple is
#                   empty). Everywhere else the compiler is
#                   the same-CPU ELF gcc where one exists;
#                   on a macOS host, which has none, it is
#                   the host clang behind
#                   tools/clang-elf-darwin.sh (an ELF -target
#                   form plus a symbol-prefix rename - clang
#                   has no -fleading-underscore), gated on
#                   that wrapper's probe of the binutils the
#                   rename needs. For the libraries (not
#                   libtcc1) the gcc form also gets the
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
        *-none)
            # A cpu-only target's runtime objects are built by
            # the same architecture's linux-gnu optimizing
            # compiler: the objects are plain ELF for the same
            # CPU, and the freestanding runtime sources use no
            # OS surface, so the compiler choice is the linux-gnu
            # one, resolved by the case below.
            _tinyc_cc_for "${triple%-none}-linux-gnu" "$libtcc1"
            ;;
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
            # For the runtime library on x86_64 the compiler
            # must use the 80-bit long double model TCC itself
            # implements for the CPU: clang's Android model is
            # the 128-bit quad float, whose libcalls (__addtf3
            # and kin) nothing in the target's link provides
            # and whose layout the TCC-built code does not
            # share. The bundled libraries keep the platform
            # model - no long double crosses their interfaces.
            local ldflag=""
            if [ "$libtcc1" = 1 ] && [ "$triple" = x86_64-linux-android ]; then
                ldflag=" -mlong-double-80"
            fi
            if cc=$(_tinyc_ndk_clang "$triple" "$api"); then
                echo "$cc$ldflag"
            elif command -v clang >/dev/null 2>&1; then
                echo "clang -target $triple$api$ldflag"
            fi
            ;;
        *-w64-mingw32)
            # No optimizing compiler is offered for the
            # windows target; its bundled code is built with
            # the target TCC (see the header note).
            ;;
        *-apple-darwin)
            # ELF objects of the same CPU (see header), with
            # the Mach-O underscore prefix on every C symbol:
            # TCC's darwin objects carry it, and the archives'
            # consumers match names exactly. GCC prefixes
            # with -fleading-underscore; clang has no
            # equivalent flag for an ELF target, so where the
            # prefix does not come from gcc it comes from
            # tools/clang-elf-darwin.sh instead: clang with an
            # ELF -target, renaming the object's global
            # symbols after each compile. The wrapper is
            # offered only when its probe passes on this
            # machine.
            local arch=${triple%%-*}
            [ "$arch" = arm64 ] && arch=aarch64
            local wrap
            wrap="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/clang-elf-darwin.sh"
            if [ "$arch" = aarch64 ] && [ "$libtcc1" = 0 ]; then
                # The arm64 darwin libraries take the clang
                # arm64-apple-darwin-elf form (see header):
                # the gcc AAPCS64 form misreads every
                # variadic call TCC-compiled code makes into
                # them. Gated on clang, on the wrapper's
                # probe, and on an empty compile through the
                # wrapper with the target itself; with no
                # such compiler the target is not offered
                # one at all (the build then fails, it does
                # not fall back to the AAPCS64 form).
                # -fno-optimize-sibling-calls on top of
                # -fno-plt: with -fno-plt clang calls externs
                # through the GOT except for tail calls,
                # which stay direct JUMP26 branches, and
                # TCC's Mach-O writer cannot place a JUMP26
                # to an undefined extern (it creates import
                # stubs for CALL26 and GOT references only).
                # Sibling-call optimization off keeps every
                # extern call in a placeable form; the code
                # stays -O3, only the call shape changes.
                if command -v clang >/dev/null 2>&1 && \
                   [ -x "$wrap" ] && \
                   "$wrap" --tinyc-probe >/dev/null 2>&1; then
                    local ptmp
                    ptmp=$(mktemp -d)
                    if printf '' | "$wrap" \
                            -target arm64-apple-darwin-elf \
                            -fno-plt -fno-optimize-sibling-calls \
                            -x c -c - -o "$ptmp/p.o" \
                            >/dev/null 2>&1 && [ -s "$ptmp/p.o" ]; then
                        rm -rf "$ptmp"
                        echo "$wrap -target arm64-apple-darwin-elf -fno-plt -fno-optimize-sibling-calls"
                        return 0
                    fi
                    rm -rf "$ptmp"
                fi
                return 0
            fi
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
# libtcc1 object rebuild.
#
# Upstream's lib/Makefile compiles libtcc1's sources with the
# just-built TCC. The functions in those objects (the integer
# and soft-float helpers, the atomics and va_list support) run
# inside every program the shipped compiler links, so they are
# rebuilt here with the target's optimizing compiler at -O3:
# the C objects through opt_swap_object and the assembly
# objects (alloca.S, atomic.S, alloca-bt.S, chkstk.S) through
# opt_swap_asm_object, which assembles a temporary copy of the
# source with the optimizing compiler's driver and appends an
# .ident carrying the same compiler identification string the
# compiler's C output carries in .comment (an assembler run
# writes no .comment of its own).
#
# opt_swap_object <SRC> <incmode> <TCCBIN> <source> <dest.o> <cc...>
# opt_swap_asm_object <SRC> <incmode> <TCCBIN> <source> <dest.o> <cc...>
#   Compiles <source> with <cc...> (the -O3 flag set below) and
#   with <TCCBIN> (upstream lib/Makefile's flags for the
#   family), and installs the optimizing build at <dest.o>
#   only when its defined global symbols cover the TCC
#   build's, with the same type letters, every additional
#   symbol stays inside TCC's own __tcc_ namespace, it
#   references none of the compiler-runtime symbols the
#   shipped sysroots do not provide (stack-protector and
#   _FORTIFY_SOURCE entry points, the libgcc wide-integer
#   helpers, the aarch64 outline atomics), and every undefined
#   reference it adds over the TCC build's is provided by the
#   target's libc/libm (plus _GLOBAL_OFFSET_TABLE_, which
#   TCC's own GOT construction defines at link time). The
#   provider set is read from the target's own files -
#   linux-gnu: the compiler sysroot's libc.so.6/libm.so.6
#   dynamic symbols; android: the staged bionic libc/libm/
#   libdl stubs in the dist; windows: the export lists of the
#   win32 .def files - and the swap log names every added
#   reference it admits on that basis. For darwin no provider
#   file is read and the added set must be empty, as before.
#   That undefined-set rule is part of the contract: a
#   spelling drift there is invisible to the defined-symbol
#   comparison. A non-TCC compiler compiling runmain.c for a
#   Mach-O target emits ___init_array_start (three
#   underscores) where TCC's __leading_underscore macro
#   spells __init_array_start (two), the name the linker
#   defines - so the swapped object would fail -run with
#   unresolved references while every defined symbol still
#   matches. A rejection, a missing optimizing compiler or a
#   failed optimizing compile fails the build: the TCC object
#   is never installed in its place. When the TCC reference
#   build itself fails, <dest.o> is left untouched - for a
#   libtcc1 member the upstream make then compiles it with
#   TCC as before, and fails there if the source is at fault
#   - and a warning is echoed.
#   <incmode> is unx or win (the two XFLAGS families of
#   lib/Makefile) or darwin (the staged darwin headers
#   build_darwin compiles against, passed via
#   $TINYC_DARWIN_DIST). $TINYC_SWAP_EXTRA_FLAGS, when set,
#   is added to both compiles (the native bounds-check
#   objects: -g, and -DBCHECK_RUN for bcheck_run.o).
#
# libtcc1_recompile <SRC> <CT> <cc...>
#   Applies opt_swap_object / opt_swap_asm_object to every C
#   and assembly object of the libtcc1 set for cross target
#   <CT> (x86_64, x86_64-osx, x86_64-win32, arm64, arm64-osx,
#   riscv64), or for a native set named native-x86_64 /
#   native-arm64, writing $SRC/lib/<CT-><name>.o (unprefixed
#   for a native set) ahead of the upstream lib make, which
#   then assembles the archive from them unchanged (object
#   names and order are upstream's). For a native set the
#   objects already exist (the full make ran first); the
#   caller re-runs the lib make after this to reassemble the
#   archive, and loose native-only objects (runmain.o and
#   friends) are the caller's own opt_swap_object calls.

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

# _tinyc_write_provided <SRC> <incmode> <nm> <outfile> <cc...>
# Writes the names the target's libc/libm provide (see the
# contract above) to <outfile>, one per line, sorted. Where
# no provider file exists for the family (darwin), or none
# of the family's files can be read, the outfile stays
# empty and the caller applies the strict rule (no added
# undefined reference admitted) and says so.
_tinyc_write_provided() {
    local SRC=$1 incmode=$2 nm=$3 out=$4
    shift 4
    local CC=("$@")
    : > "$out"
    case $incmode in
        win)
            awk '/^EXPORTS/{e=1; next} e && NF {print $1}' \
                "$SRC"/win32/lib/*.def 2>/dev/null | \
                sed 's/@.*//' | sort -u > "$out" || true
            ;;
        unx)
            local dist=${TINYC_TARGET_DIST:-} f got=0
            if [ -n "$dist" ]; then
                # The android dists stage the bionic link
                # stubs themselves; read those when they are
                # ELF files nm can read (the linux-gnu dists
                # stage libc.so as a linker script instead,
                # which nm rejects, and fall through to the
                # compiler-sysroot files below).
                for f in "$dist/lib/tcc/libc/libc.so" \
                         "$dist/lib/tcc/libc/libm.so" \
                         "$dist/lib/tcc/libc/libdl.so"; do
                    if [ -f "$f" ] && \
                       "$nm" -D --defined-only "$f" \
                           >/dev/null 2>&1; then
                        "$nm" -D --defined-only "$f" \
                            2>/dev/null | awk '{print $NF}' | \
                            sed 's/@.*//' >> "$out"
                        got=1
                    fi
                done
            fi
            if [ "$got" = 0 ] && [ "${#CC[@]}" -gt 0 ]; then
                local lib
                for lib in libc.so.6 libm.so.6; do
                    f=$("${CC[@]}" -print-file-name=$lib \
                        2>/dev/null)
                    if [ -n "$f" ] && [ -f "$f" ] && \
                       [ "$f" != "$lib" ]; then
                        "$nm" -D --defined-only "$f" \
                            2>/dev/null | awk '{print $NF}' | \
                            sed 's/@.*//' >> "$out"
                    fi
                done
            fi
            sort -u -o "$out" "$out"
            ;;
        darwin)
            ;;
    esac
}

# _tinyc_swap_gate <SRC> <incmode> <tcc.o> <opt.o> <dest.o> <tmpdir> <cc...>
# The symbol contract of the swap (see the header of this
# section): installs the optimizing object at <dest.o> and
# echoes the outcome, or fails (returns 1) naming every
# failed clause. Shared by the C and assembly swap paths.
_tinyc_swap_gate() {
    local SRC=$1 incmode=$2 tcc_o=$3 opt_o=$4 dest=$5 tmp=$6
    shift 6
    local CC=("$@")
    local name=$(basename "$dest")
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
    # Every libtcc1 member defines global symbols; an
    # empty reference list means the nm at hand cannot read
    # the objects (a Mach-O-only nm facing ELF objects), so
    # the comparison below would verify nothing. Fail
    # instead of installing an unverified object.
    if [ ! -s "$tmp/tcc.syms" ]; then
        echo "libtcc1: $name: ERROR: symbol check unavailable" \
             "(no symbols read from the TCC reference object)" >&2
        return 1
    fi
    cut -d' ' -f1 "$tmp/tcc.syms" > "$tmp/tcc.names"
    cut -d' ' -f1 "$tmp/opt.syms" > "$tmp/opt.names"
    local missing extras shared typediff foreign
    missing=$(comm -23 "$tmp/tcc.names" "$tmp/opt.names")
    extras=$(comm -13 "$tmp/tcc.names" "$tmp/opt.names")
    shared=$(comm -12 "$tmp/tcc.names" "$tmp/opt.names")
    typediff=$(echo "$shared" | while read -r s; do
        [ -z "$s" ] && continue
        [ "$(awk -v s="$s" '$1 == s' "$tmp/tcc.syms")" = \
          "$(awk -v s="$s" '$1 == s' "$tmp/opt.syms")" ] || echo "$s"
    done)
    # The __tcc_ namespace test tolerates the one leading
    # underscore darwin objects add to every C name.
    foreign=$(echo "$extras" | grep -v '^$' | grep -vE '^_?__tcc_' || true)
    # The optimizing object must not reference the compiler
    # runtime surfaces the shipped sysroots do not provide
    # (the same classes the default libraries' audit forbids,
    # plus the Mach-O underscore spellings for darwin).
    local badref
    badref=$("$nm" -u "$opt_o" 2>/dev/null | awk '{print $NF}' | \
        sed 's/^_//' | \
        grep -E '^__stack_chk_(fail|guard)$|_chk$|^__aarch64_|^__(divti3|udivti3|modti3|umodti3|multi3|powiti2)$' || true)
    # Nor may it introduce an undefined reference the TCC
    # build does not have, except _GLOBAL_OFFSET_TABLE_
    # (which TCC's GOT construction defines, tccelf.c
    # build_got) and references the target's own libc/libm
    # provides: the link closes over the target libc either
    # way, and an optimizing compiler legitimately calls the
    # libc spelling of a service TCC open-codes or reaches
    # through a sibling object (fwrite in tcov.c, the
    # pthread key calls in bcheck.c, __riscv_flush_icache in
    # armflush.c). Every reference admitted on that basis is
    # named in the swap log below.
    local newundef provided unprovided provnote=""
    _tinyc_undef_syms "$nm" "$tcc_o" > "$tmp/tcc.undef"
    _tinyc_undef_syms "$nm" "$opt_o" > "$tmp/opt.undef"
    newundef=$(comm -13 "$tmp/tcc.undef" "$tmp/opt.undef" | \
        grep -vx "_GLOBAL_OFFSET_TABLE_" || true)
    _tinyc_write_provided "$SRC" "$incmode" "$nm" \
        "$tmp/provided.txt" "${CC[@]}"
    if [ -s "$tmp/provided.txt" ]; then
        provided=$(echo "$newundef" | grep -vx '^$' | \
            comm -12 - "$tmp/provided.txt" || true)
        unprovided=$(echo "$newundef" | grep -vx '^$' | \
            comm -23 - "$tmp/provided.txt" || true)
    else
        provided=""
        unprovided=$newundef
        if [ -n "$newundef" ]; then
            provnote=" (no provider set readable for this" \
                "family; strict comparison applied)"
        fi
    fi
    if [ -z "$missing" ] && [ -z "$typediff" ] && [ -z "$foreign" ] && \
       [ -z "$badref" ] && [ -z "$unprovided" ]; then
        local msg="libtcc1: $name: optimizing compiler (-O3), symbol set verified"
        if [ -n "$extras" ]; then
            msg="libtcc1: $name: optimizing compiler (-O3); the TCC build's symbols are all present, plus: $(echo $extras)"
        fi
        if [ -n "$provided" ]; then
            msg="$msg; undefined added but provided by the target libc: $(echo $provided)"
        fi
        echo "$msg"
        cp "$opt_o" "$dest"
        return 0
    fi
    echo "libtcc1: $name: ERROR: symbol check failed" \
         "(missing: $(echo $missing);" \
         "type-changed: $(echo $typediff);" \
         "foreign extras: $(echo $foreign);" \
         "unprovidable references: $(echo $badref);" \
         "undefined added: $(echo $unprovided);" \
         "provided by libc: $(echo $provided))$provnote" >&2
    return 1
}

# _tinyc_swap_cincs <SRC> <incmode> <cc...> -- sets CINCS and
# TCCFLAGS for one swap (shared by the C and assembly paths).
_tinyc_swap_cincs() {
    local SRC=$1 incmode=$2
    shift 2
    local cc0=$1
    CINCS=()
    TCCFLAGS=()
    case $incmode in
        unx)
            CINCS=(-I"$SRC/include" -I"$SRC")
            if [ -n "${TINYC_TARGET_DIST:-}" ] && \
               [ -d "$TINYC_TARGET_DIST/lib/tcc/include-libc" ]; then
                # The optimizing compiler reads the target's
                # staged libc headers - the same set the
                # default libraries are compiled against -
                # then its own builtin headers, then TCC's.
                # Its installation's target headers are not
                # the target's: a cross compiler's sysroot is
                # a different (and on some machines partial)
                # header set than the one the product ships.
                # The android sets keep the kernel headers in
                # a per-triple subdirectory (asm/ and kin),
                # which joins the search after the common
                # directory, as in build_default_libs.sh.
                local BI d
                BI=$("$cc0" -print-file-name=include 2>/dev/null)
                CINCS=(-nostdinc
                       -I"$TINYC_TARGET_DIST/lib/tcc/include-libc")
                # The per-triple subdirectory of this dist's own
                # triple only: a dist can carry another triple's
                # subdirectory as well, and a foreign CPU's kernel
                # headers must not enter the search.
                local TR3=$(basename "$TINYC_TARGET_DIST")
                if [ -d "$TINYC_TARGET_DIST/lib/tcc/include-libc/$TR3" ]; then
                    CINCS+=(-I"$TINYC_TARGET_DIST/lib/tcc/include-libc/$TR3")
                else
                    for d in "$TINYC_TARGET_DIST/lib/tcc/include-libc"/*-linux-android; do
                        [ -d "$d" ] && CINCS+=(-I"$d")
                    done
                fi
                CINCS+=(${BI:+-I"$BI"}
                        -I"$SRC/include" -I"$SRC")
                # Last in the search: the compiler's own
                # default include list, for the names the
                # staged set deliberately does not carry but
                # a runtime source itself includes (malloc.h
                # and sys/syscall.h, which bcheck.c includes
                # and the shipped header set excludes). The
                # staged set is searched first and wins every
                # name it carries; these directories only
                # supply names absent from it.
                local linc
                while read -r linc; do
                    [ -d "$linc" ] && CINCS+=(-I"$linc")
                done < <("$@" -E -v -x c /dev/null 2>&1 | \
                    sed -n '/#include <...> search starts here:/,/End of search list./p' | \
                    sed '1d;$d' | \
                    sed 's/^ *//; s/ (framework directory)$//')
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
}

opt_swap_object() {
    local SRC=$1 incmode=$2 TCCBIN=$3 source=$4 dest=$5
    shift 5
    local CC=("$@")
    local tmp opt_o tcc_o
    tmp=$(mktemp -d)
    opt_o=$tmp/opt.o
    tcc_o=$tmp/tcc.o
    local name=$(basename "$dest")
    if [ "${#CC[@]}" -eq 0 ]; then
        echo "libtcc1: $name: ERROR: no optimizing compiler" \
             "for this target; bundled code is never" \
             "TCC-built" >&2
        rm -rf "$tmp"
        return 1
    fi
    _tinyc_swap_cincs "$SRC" "$incmode" "${CC[@]}" || { rm -rf "$tmp"; return 1; }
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
    # The windows include mode supplies the target defines
    # TCC itself predefines for the PE target: an ELF compiler
    # with the MS calling convention (-mabi=ms) predefines
    # none of them, and the win32 headers and sources select
    # their code by them.
    local MODEFLAGS=()
    if [ "$incmode" = win ]; then
        MODEFLAGS=(-D_WIN32 -DWIN32 -D__WIN32__ -D_WIN64 -D__WIN64__)
    fi
    # Two spellings of builtin.c need a temporary copy with
    # one construct adjusted (the vendored source itself is
    # not touched):
    #
    # - A clang compiling it rejects exactly one line: the
    #   __builtin_bswap64 alias declaration. Clang predeclares
    #   that builtin with the target's uint64_t spelling
    #   (unsigned long on LP64) while the source spells the
    #   alias declaration unsigned long long, and clang calls
    #   the pair conflicting types even though the two
    #   spellings denote the same type on LP64. Respell that
    #   one declaration to clang's form; the alias it defines
    #   is unchanged. (gcc accepts the source as written: its
    #   builtin uses the source's spelling.)
    #
    # - On the Mach-O targets the gcc build takes the
    #   source's GNU-as path for the ffs family: literal
    #   .globl/.set assembler lines naming __builtin_ffs and
    #   its kin. Assembler text takes no -fleading-underscore
    #   prefix, while every C symbol of the target carries
    #   one, so the aliases land one underscore short of the
    #   names the TCC build defines. Respell the names in
    #   those assembler lines with the target's prefix.
    local COMPILE_SRC=$source
    if [ "$(basename "$source")" = builtin.c ]; then
        case " ${CC[*]} " in
            *clang*)
                COMPILE_SRC=$tmp/builtin.c
                sed 's/^unsigned long long __builtin_bswap64(unsigned long long x)/unsigned long __builtin_bswap64(unsigned long x)/' \
                    "$source" > "$COMPILE_SRC"
                grep -q '^unsigned long __builtin_bswap64(unsigned long x)' \
                    "$COMPILE_SRC" || {
                    echo "libtcc1: $name: ERROR: builtin.c" \
                         "bswap64 alias line not in the expected" \
                         "form; cannot respell it for clang" >&2
                    rm -rf "$tmp"
                    return 1
                }
                ;;
            *gcc*)
                case $(basename "${TINYC_TARGET_DIST:-}") in
                    *-apple-darwin)
                        COMPILE_SRC=$tmp/builtin.c
                        sed -e 's/\.globl  __builtin_ffsll"/.globl  ___builtin_ffsll"/' \
                            -e 's/\.globl  __builtin_ffsl"/.globl  ___builtin_ffsl"/' \
                            -e 's/\.globl  __builtin_ffs"/.globl  ___builtin_ffs"/' \
                            -e 's/\.set __builtin_ffsll,__tcc_builtin_ffsll"/.set ___builtin_ffsll,___tcc_builtin_ffsll"/' \
                            -e 's/\.set __builtin_ffsl,__tcc_builtin_ffsl"/.set ___builtin_ffsl,___tcc_builtin_ffsl"/' \
                            -e 's/\.set __builtin_ffs,__tcc_builtin_ffs"/.set ___builtin_ffs,___tcc_builtin_ffs"/' \
                            "$source" > "$COMPILE_SRC"
                        grep -q '___builtin_ffs' "$COMPILE_SRC" || {
                            echo "libtcc1: $name: ERROR: builtin.c" \
                                 "ffs assembler lines not in the" \
                                 "expected form; cannot respell" \
                                 "them for the Mach-O prefix" >&2
                            rm -rf "$tmp"
                            return 1
                        }
                        ;;
                esac
                ;;
        esac
    fi
    if ! "${CC[@]}" $TINYC_LIBTCC1_COPT $TINYC_SWAP_EXTRA_FLAGS \
            "${ARCHFLAGS[@]}" "${MODEFLAGS[@]}" \
            "${CINCS[@]}" -c "$COMPILE_SRC" -o "$opt_o" \
            >"$tmp/cc.log" 2>&1; then
        echo "libtcc1: $name: ERROR: optimizing compiler" \
             "failed for $source; bundled code is never" \
             "TCC-built" >&2
        head -5 "$tmp/cc.log" >&2
        rm -rf "$tmp"
        return 1
    fi
    _tinyc_swap_gate "$SRC" "$incmode" "$tcc_o" "$opt_o" \
        "$dest" "$tmp" "${CC[@]}"
    local rc=$?
    rm -rf "$tmp"
    return $rc
}

# _tinyc_comment_string <cc...> -- the identification string
# the compiler's C output carries in its .comment section
# (read from a probe object), or its --version first line
# where no probe can be read.
_tinyc_comment_string() {
    local tmp s=""
    tmp=$(mktemp -d)
    if printf 'int tinyc_ident_probe_;\n' | \
            "$@" -x c -c - -o "$tmp/p.o" >/dev/null 2>&1; then
        s=$(readelf -p .comment "$tmp/p.o" 2>/dev/null | \
            sed -n 's/^ *\[ *[0-9][0-9]*\] *//p' | head -1)
    fi
    if [ -z "$s" ]; then
        s=$("$1" --version 2>/dev/null | head -1)
    fi
    rm -rf "$tmp"
    echo "$s" | tr -d '"'
}

opt_swap_asm_object() {
    local SRC=$1 incmode=$2 TCCBIN=$3 source=$4 dest=$5
    shift 5
    local CC=("$@")
    local tmp opt_o tcc_o
    tmp=$(mktemp -d)
    opt_o=$tmp/opt.o
    tcc_o=$tmp/tcc.o
    local name=$(basename "$dest")
    if [ "${#CC[@]}" -eq 0 ]; then
        echo "libtcc1: $name: ERROR: no optimizing compiler" \
             "for this target; bundled code is never" \
             "TCC-built" >&2
        rm -rf "$tmp"
        return 1
    fi
    _tinyc_swap_cincs "$SRC" "$incmode" "${CC[@]}" || { rm -rf "$tmp"; return 1; }
    if ! "$TCCBIN" "${TCCFLAGS[@]}" $TINYC_SWAP_EXTRA_FLAGS \
            -c "$source" -o "$tcc_o" >"$tmp/tcc.log" 2>&1; then
        echo "libtcc1: WARNING: TCC reference build failed for" \
             "$source; $name left to the upstream build" >&2
        tail -5 "$tmp/tcc.log" >&2
        rm -rf "$tmp"
        return 0
    fi
    # The assembly sources select their code by the target
    # defines the compiler driver predefines (the CPU macros)
    # plus two the PE and Mach-O targets add: _WIN32 (the
    # windows variants of alloca/atomic/chkstk, which an
    # MS-convention ELF compiler does not predefine) and
    # __leading_underscore (the darwin sources' _() name
    # macro; -fleading-underscore, a code-generation flag,
    # does not define it). The driver supplies the CPU
    # macros itself, exactly as upstream's flags rely on
    # TCC's.
    local ASMFLAGS=()
    if [ "$incmode" = win ]; then
        ASMFLAGS+=(-D_WIN32 -DWIN32 -D__WIN32__ -D_WIN64 -D__WIN64__)
    fi
    case $dest in
        *-osx-*) ASMFLAGS+=(-D__leading_underscore) ;;
    esac
    if [ "$incmode" = darwin ]; then
        ASMFLAGS+=(-D__leading_underscore)
    fi
    case "$(od -An -tu1 -j18 -N2 "$tcc_o" 2>/dev/null | \
            awk '{print $1 + $2 * 256}')" in
        183) ASMFLAGS+=(-mno-outline-atomics) ;;
    esac
    # Assemble a temporary copy carrying the compiler's
    # identification in an .ident directive: an assembler
    # run writes no .comment of its own, and the directive
    # puts the string in .comment in the same form the
    # compiler's C objects carry, so the archive audit
    # reads assembly and C members alike.
    local ident
    ident=$(_tinyc_comment_string "${CC[@]}")
    cp "$source" "$tmp/optsrc.S"
    printf '\n.ident "%s"\n' "$ident" >> "$tmp/optsrc.S"
    if ! "${CC[@]}" $TINYC_LIBTCC1_COPT \
            "${ASMFLAGS[@]}" "${CINCS[@]}" \
            -c "$tmp/optsrc.S" -o "$opt_o" \
            >"$tmp/cc.log" 2>&1; then
        echo "libtcc1: $name: ERROR: optimizing compiler" \
             "failed to assemble $source; bundled code is" \
             "never TCC-built" >&2
        head -5 "$tmp/cc.log" >&2
        rm -rf "$tmp"
        return 1
    fi
    _tinyc_swap_gate "$SRC" "$incmode" "$tcc_o" "$opt_o" \
        "$dest" "$tmp" "${CC[@]}"
    local rc=$?
    rm -rf "$tmp"
    return $rc
}

# The C members of each libtcc1 set, mirroring lib/Makefile's
# OBJ-<target> lists. Format: <object basename>|<source path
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

# The assembly members of each libtcc1 set, mirroring the
# same OBJ-<target> lists (COMMON_O's atomic/alloca/alloca-bt
# in every set, chkstk in the win32 set). Same format as
# _libtcc1_c_members.
_libtcc1_asm_members() { # <CT>
    case $1 in
        x86_64|x86_64-osx|native-x86_64|native-arm64|arm64|arm64-osx|riscv64)
            echo "atomic|lib/atomic.S|unx"
            echo "alloca|lib/alloca.S|unx"
            echo "alloca-bt|lib/alloca-bt.S|unx"
            ;;
        x86_64-win32)
            echo "atomic|lib/atomic.S|win"
            echo "alloca|lib/alloca.S|win"
            echo "alloca-bt|lib/alloca-bt.S|win"
            echo "chkstk|win32/lib/chkstk.S|win"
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
# removed with the toolchain's objcopy. The .comment
# identification is kept, but rotated - dumped out and
# re-added - because the writer also refuses to map the
# section while any symbol references it (aarch64 objects
# carry a section symbol, or a $d mapping symbol, inside
# .comment), and a re-added section has no symbol
# referencing it, which the writer accepts on both CPUs.
# Silent when no objcopy is at hand; the link then names
# the problem.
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
    local o tmp
    tmp=$(mktemp -d)
    for o in "$@"; do
        if "$oc" --dump-section .comment="$tmp/comment.bin" \
                "$o" 2>/dev/null && [ -s "$tmp/comment.bin" ]; then
            "$oc" --remove-section .note.GNU-stack \
                   --remove-section .comment \
                   --strip-symbol _GLOBAL_OFFSET_TABLE_ \
                   "$o" 2>/dev/null || true
            "$oc" --add-section .comment="$tmp/comment.bin" \
                   --set-section-flags .comment=readonly \
                   "$o" 2>/dev/null || true
        else
            "$oc" --remove-section .note.GNU-stack \
                   --remove-section .comment \
                   --strip-symbol _GLOBAL_OFFSET_TABLE_ \
                   "$o" 2>/dev/null || true
        fi
    done
    rm -rf "$tmp"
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
        echo "libtcc1: $CT: ERROR: no optimizing compiler" \
             "for this target; bundled code is never" \
             "TCC-built" >&2
        return 1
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
    while IFS='|' read -r name src incmode; do
        [ -n "$name" ] || continue
        opt_swap_object "$SRC" "$incmode" "$TCCBIN" "$SRC/$src" \
            "$SRC/lib/$X$name.o" "${CC[@]}" || return 1
    done < <(_libtcc1_c_members "$CT")
    while IFS='|' read -r name src incmode; do
        [ -n "$name" ] || continue
        opt_swap_asm_object "$SRC" "$incmode" "$TCCBIN" \
            "$SRC/$src" "$SRC/lib/$X$name.o" "${CC[@]}" || return 1
    done < <(_libtcc1_asm_members "$CT")
}
