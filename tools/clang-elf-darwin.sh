#!/bin/bash
# clang-elf-darwin.sh - clang as the optimizing compiler for
# the darwin targets on a macOS host.
#
# The darwin archives (libtcc1.a and the default libraries)
# hold ELF objects: TCC's object format is ELF on every
# target, and the Mach-O writer converts ELF objects when it
# writes the executable. An optimizing build for a darwin
# target therefore needs an ELF-targeting compiler for the
# same CPU. The gcc cross compilers that serve on Linux do
# not exist on a Mac; the host clang targets ELF with
# -target <cpu>-linux-gnu (the caller supplies the -target
# and the platform-macro flags, exactly as for the gcc form
# in tools/opt-cc.sh).
#
# One part of the gcc form clang cannot reproduce: gcc's
# -fleading-underscore. TCC's darwin objects carry the
# Mach-O underscore prefix on every C symbol, and the
# archives' consumers match names exactly, so the objects
# must carry it too. clang has no such flag, so after every
# successful -c compile this wrapper renames the object's
# global symbols to the prefixed spelling, with the LLVM
# objcopy's --redefine-syms (the map is built from the
# object's own global symbol list, so locals - the aarch64
# mapping symbols included - are never touched).
#
# The binutils the rename needs (an ELF-reading nm and an
# objcopy) are located next to clang, through xcrun (the
# Xcode toolchain ships both), in a Homebrew LLVM prefix,
# among the versioned LLVM tools (llvm-nm-18 and kin), among
# the GNU cross binutils (<triple>-nm / <triple>-objcopy),
# or on PATH. A candidate counts only when it can read the
# object at hand: the x86_64 host objcopy, for one, refuses
# aarch64 objects outright. --tinyc-probe runs the whole
# mechanism once on a scratch object - compile, rename,
# re-read - and reports whether it works on this machine;
# tools/opt-cc.sh only resolves a darwin target to this
# wrapper when the probe passes.
#
# Invocation forms:
#   clang-elf-darwin.sh --tinyc-probe
#       Exit 0 when clang plus the rename mechanism work.
#   clang-elf-darwin.sh <clang arguments...>
#       Compile invocations (with -c) are forwarded to
#       clang and the output object is renamed as above.
#       Anything else (the -print-* queries the build
#       scripts make of a compiler command) is forwarded
#       to clang unchanged.

set -u

_tool_candidates() { # <nm|objcopy> -- candidate names, best first
    local base=$1 clangbin cand
    clangbin=$(command -v clang 2>/dev/null) || clangbin=""
    [ -n "$clangbin" ] && echo "$(dirname "$clangbin")/llvm-$base"
    # The Android NDK's LLVM tools: the build environment
    # always has the NDK (the android targets need it), and
    # its llvm-objcopy is the one that can rewrite the
    # relocations naming a mapping symbol.
    if [ -n "${ANDROID_NDK_HOME:-}" ]; then
        local ndkbin
        for ndkbin in "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin; do
            [ -d "$ndkbin" ] && echo "$ndkbin/llvm-$base"
        done
    fi
    if command -v xcrun >/dev/null 2>&1; then
        cand=$(xcrun -f "llvm-$base" 2>/dev/null)
        [ -n "$cand" ] && echo "$cand"
    fi
    echo "/opt/homebrew/opt/llvm/bin/llvm-$base"
    echo "/usr/local/opt/llvm/bin/llvm-$base"
    local v
    for v in 20 19 18 17 16 15 14; do
        echo "llvm-$base-$v"
    done
    echo "aarch64-linux-gnu-$base"
    echo "x86_64-linux-gnu-$base"
    echo "llvm-$base"
    echo "$base"
}

_find_llvm_tool() { # <nm|objcopy> -- echoes a path or nothing
    local cand
    while read -r cand; do
        if command -v "$cand" >/dev/null 2>&1; then
            command -v "$cand"
            return 0
        fi
    done < <(_tool_candidates "$1")
    return 1
}

# _find_tool_for <nm|objcopy> <obj> -- the first candidate
# that exists and can read <obj> (nm), or, for objcopy, the
# first that exists in the same directory as a working nm
# or under a matching name; echoes a path or nothing.
_find_tool_for() { # <nm|objcopy> <obj>
    local base=$1 obj=$2 cand
    if [ "$base" = nm ]; then
        while read -r cand; do
            command -v "$cand" >/dev/null 2>&1 || continue
            if "$(command -v "$cand")" -g "$obj" \
                    >/dev/null 2>&1; then
                command -v "$cand"
                return 0
            fi
        done < <(_tool_candidates nm)
        return 1
    fi
    while read -r cand; do
        if command -v "$cand" >/dev/null 2>&1; then
            command -v "$cand"
            return 0
        fi
    done < <(_tool_candidates objcopy)
    return 1
}

_probe() {
    command -v clang >/dev/null 2>&1 || return 1
    local nm oc tmp
    tmp=$(mktemp -d) || return 1
    printf 'int tinyc_probe_sym(void) { return 0; }\n' > "$tmp/p.c"
    # The probe object is an Aarch64 ELF object - the form the
    # wrapper's rename step actually works on - and the tools
    # are picked the same way the compile path picks them:
    # the first candidate that can read this object. (A
    # single-target cross objcopy cannot process another
    # CPU's objects, so probing with a host-CPU object would
    # condemn toolchains that work.)
    clang -target aarch64-linux-gnu -c "$tmp/p.c" -o "$tmp/p.o" \
        >/dev/null 2>&1 || { rm -rf "$tmp"; return 1; }
    nm=$(_find_tool_for nm "$tmp/p.o") || { rm -rf "$tmp"; return 1; }
    oc=$(_find_tool_for objcopy "$tmp/p.o") || { rm -rf "$tmp"; return 1; }
    "$nm" -g "$tmp/p.o" 2>/dev/null | grep -q ' tinyc_probe_sym$' \
        || { rm -rf "$tmp"; return 1; }
    printf 'tinyc_probe_sym _tinyc_probe_sym\n' > "$tmp/map"
    "$oc" --redefine-syms "$tmp/map" "$tmp/p.o" >/dev/null 2>&1 \
        || { rm -rf "$tmp"; return 1; }
    "$nm" -g "$tmp/p.o" 2>/dev/null | grep -q ' _tinyc_probe_sym$' \
        || { rm -rf "$tmp"; return 1; }
    rm -rf "$tmp"
    return 0
}

if [ "${1:-}" = --tinyc-probe ]; then
    _probe
    exit $?
fi

# Only -c compiles produce an object to rename; every other
# invocation is a query or a link the caller means for clang
# itself.
has_c=0 out=""
prev=""
for a in "$@"; do
    [ "$a" = -c ] && has_c=1
    if [ "$prev" = -o ]; then out=$a; fi
    case $a in -o?*) out=${a#-o} ;; esac
    prev=$a
done
if [ "$has_c" != 1 ] || [ -z "$out" ]; then
    exec clang "$@"
fi

clang "$@" || exit $?

nm=$(_find_tool_for nm "$out") || {
    echo "clang-elf-darwin: no ELF-reading nm reachable" \
         "for the symbol rename of $out" >&2
    exit 1
}
tmp=$(mktemp -d)
# The object's global symbols (defined and undefined), one
# name per line: llvm-nm prints "<addr> <type> <name>" for
# defined symbols and "<type> <name>" for undefined ones.
"$nm" -g "$out" 2>/dev/null | awk '
    NF == 2 && $1 ~ /^[A-Za-z]$/ { print $2 }
    NF == 3 && $2 ~ /^[A-Za-z]$/ { print $3 }
' | sort -u | while read -r s; do
    [ -n "$s" ] && echo "$s _$s"
done > "$tmp/map"
if [ -s "$tmp/map" ]; then
    # The objcopy must handle this object's target: try the
    # candidates in order until one applies the rename (a
    # candidate that cannot read the object fails without
    # modifying it).
    renamed=0
    while read -r oc; do
        command -v "$oc" >/dev/null 2>&1 || continue
        if "$(command -v "$oc")" --redefine-syms "$tmp/map" \
                "$out" 2>/dev/null; then
            renamed=1
            break
        fi
    done < <(_tool_candidates objcopy)
    if [ "$renamed" != 1 ]; then
        echo "clang-elf-darwin: symbol rename failed for $out" >&2
        rm -rf "$tmp"
        exit 1
    fi
fi
# AArch64 mapping symbols ($d/$x) are disassembler annotations
# with no link semantics. clang emits one for the .comment
# section, and TCC's Mach-O writer refuses to map a section
# that any symbol references, so an object whose .comment is
# kept (the optimizing compiler's marker, rotated back by the
# darwin objclean) would fail every Mach-O link. Strip them
# here, where an object-reading objcopy is already located:
# llvm objcopy rewrites the relocations that name a mapping
# symbol, the GNU one refuses those, so only llvm candidates
# are tried, and a failed strip fails the compile. The
# symbol scan needs --special-syms: GNU nm hides mapping
# symbols without it.
syms=$("$nm" --special-syms "$out" 2>/dev/null)
[ -n "$syms" ] || syms=$("$nm" "$out" 2>/dev/null)
if printf '%s\n' "$syms" | grep -q '\$[dx]'; then
    stripped=0
    while read -r oc; do
        case $oc in *llvm-objcopy*) ;; *) continue ;; esac
        command -v "$oc" >/dev/null 2>&1 || continue
        if "$(command -v "$oc")" --wildcard \
                --strip-symbol '$d*' --strip-symbol '$x*' \
                "$out" 2>/dev/null; then
            stripped=1
            break
        fi
    done < <(_tool_candidates objcopy)
    if [ "$stripped" != 1 ]; then
        echo "clang-elf-darwin: mapping-symbol strip failed for $out" >&2
        rm -rf "$tmp"
        exit 1
    fi
fi
rm -rf "$tmp"
exit 0
