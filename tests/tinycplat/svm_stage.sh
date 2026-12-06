# Shared stage builder for the SVM ladder scripts
# (run_svm_launch.sh and its routes).  Builds the same
# x86_64-none stage run_tests.sh builds - the tree's own
# compiler plus libtinycplat.a with the platform library's
# full TU set, the AMD faces included - into build/svm164/.
# Sourced, not executed: provides svm_build_stage, which sets
# SVM_STAGE_CC to the stage compiler's path.
SVM_ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)

svm_build_stage() {
    # separate local statements: expansions in one local
    # command all see the pre-command values, so a chained
    # stage="$work/..." would read an unset work under set -u
    local work="$SVM_ROOT/build/svm164"
    local stage="$work/stage"
    local sroot="$stage/x86_64"
    local cc="$stage/tcc-x86_64-none"
    local objs="" f
    SVM_STAGE_CC="$cc"
    if [ -x "$cc" ] && [ -f "$sroot/lib/libtinycplat.a" ]; then
        return 0
    fi
    mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
        "$work/obj"
    (cd "$SVM_ROOT/vendor-tinycc" && ./configure >/dev/null 2>&1)
    if [ ! -f "$SVM_ROOT/vendor-tinycc/tccdefs_.h" ]; then
        (cd "$SVM_ROOT/vendor-tinycc" && make tccdefs_.h >/dev/null 2>&1)
    fi
    gcc -O2 -w -o "$cc" "$SVM_ROOT/vendor-tinycc/tcc.c" \
        -I"$SVM_ROOT/vendor-tinycc" \
        -DTCC_TARGET_X86_64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$sroot\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread || return 1
    cp "$SVM_ROOT"/vendor-tinycc/include/*.h \
       "$SVM_ROOT/vendor-tinycc/tcclib.h" "$sroot/include/"
    cp "$SVM_ROOT"/freestanding-include/*.h "$sroot/include-libc/"
    (cd "$SVM_ROOT/vendor-tinycc" && make cross-x86_64-none >/dev/null 2>&1) \
        || return 1
    cp "$SVM_ROOT/vendor-tinycc/x86_64-none-libtcc1.a" \
        "$sroot/lib/libtcc1.a" || return 1
    "$cc" -c "$SVM_ROOT/vendor-tinycc/lib/flatstart.c" \
        -o "$sroot/lib/flatstart.o" || return 1
    for f in tinycplat tinycplat-x86_64 tinycvirt tinycvirt-x86_64 \
             tinycvirt-plat-x86_64 tinycvirt-sev-x86_64 \
             tinycvirt-svm-x86_64 tinycsnp-ld tinycsha384; do
        "$cc" -c "$SVM_ROOT/vendor-tinycc/lib/$f.c" \
            -o "$work/obj/$f.o" -I"$SVM_ROOT/vendor-tinycc/lib" \
            || return 1
        objs="$objs $work/obj/$f.o"
    done
    for f in tinycplat-x86_64-ops tinycplat-x86_64-vectors \
             tinycvirt-x86_64-ops tinycvirt-sev-ops \
             tinycvirt-svm-x86_64-ops; do
        "$cc" -c "$SVM_ROOT/vendor-tinycc/lib/$f.s" \
            -o "$work/obj/$f.o" || return 1
        objs="$objs $work/obj/$f.o"
    done
    ar rcs "$sroot/lib/libtinycplat.a" $objs || return 1
    return 0
}
