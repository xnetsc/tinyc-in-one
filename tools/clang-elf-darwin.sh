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
# Xcode toolchain ships both), in a Homebrew LLVM prefix, or
# on PATH. --tinyc-probe runs the whole mechanism once on a
# scratch object - compile, rename, re-read - and reports
# whether it works on this machine; tools/opt-cc.sh only
# resolves a darwin target to this wrapper when the probe
# passes, and keeps the target's bundled code TCC-built
# where it does not.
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

_find_llvm_tool() { # <nm|objcopy> -- echoes a path or nothing
    local name="llvm-$1" cand clangbin
    clangbin=$(command -v clang 2>/dev/null) || clangbin=""
    local cands=()
    [ -n "$clangbin" ] && cands+=("$(dirname "$clangbin")/$name")
    if command -v xcrun >/dev/null 2>&1; then
        cand=$(xcrun -f "$name" 2>/dev/null)
        [ -n "$cand" ] && cands+=("$cand")
    fi
    cands+=("/opt/homebrew/opt/llvm/bin/$name"
            "/usr/local/opt/llvm/bin/$name"
            "$name")
    for cand in "${cands[@]}"; do
        if command -v "$cand" >/dev/null 2>&1; then
            command -v "$cand"
            return 0
        fi
    done
    return 1
}

_probe() {
    command -v clang >/dev/null 2>&1 || return 1
    local nm oc tmp
    nm=$(_find_llvm_tool nm) || return 1
    oc=$(_find_llvm_tool objcopy) || return 1
    tmp=$(mktemp -d) || return 1
    printf 'int tinyc_probe_sym(void) { return 0; }\n' > "$tmp/p.c"
    clang -target x86_64-linux-gnu -c "$tmp/p.c" -o "$tmp/p.o" \
        >/dev/null 2>&1 || { rm -rf "$tmp"; return 1; }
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

nm=$(_find_llvm_tool nm) || {
    echo "clang-elf-darwin: no ELF-reading llvm-nm reachable" \
         "for the symbol rename of $out" >&2
    exit 1
}
oc=$(_find_llvm_tool objcopy) || {
    echo "clang-elf-darwin: no llvm-objcopy reachable" \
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
    if ! "$oc" --redefine-syms "$tmp/map" "$out"; then
        echo "clang-elf-darwin: symbol rename failed for $out" >&2
        rm -rf "$tmp"
        exit 1
    fi
fi
rm -rf "$tmp"
exit 0
