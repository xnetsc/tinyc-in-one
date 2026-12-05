#!/bin/sh
# Regression suite for the MSVC-style inline asm face (__asm { ... }
# and __asm <instruction>) on the x86_64, aarch64 and riscv64
# targets.
#
# x86_64 positive cases are compiled and run for real; each program
# checks its own results and returns nonzero on a mismatch.
# Negative cases must fail to compile, with an error that names the
# offending name and the target.  When cross compilers for the two
# RISC targets sit next to the compiler under test, the suite also
# compiles their positive cases with them, runs the riscv64 one
# under a user-mode emulator when one is on PATH, and checks that
# each RISC face rejects the other architectures' text by name
# instead of falling back to another syntax.
#
# TCC is the compiler under test, possibly with flags (the tests
# Makefile passes its $(TCC) here).

set -u
D=$(dirname "$0")
TCC=${TCC:-../tcc}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0

pos() {
    if $TCC -run "$D/$1.c" > "$TMP/out" 2> "$TMP/err"; then
        echo "ok   $1"
    else
        echo "FAIL $1 (compile or run)"
        cat "$TMP/err"
        fail=1
    fi
}

neg() {
    f=$1; shift
    if $TCC -c "$D/$f.c" -o "$TMP/x.o" > /dev/null 2> "$TMP/err"; then
        echo "FAIL $f (compiled, must not)"
        fail=1
        return
    fi
    for pat in "$@"; do
        if ! grep -q "$pat" "$TMP/err"; then
            echo "FAIL $f (error does not mention '$pat')"
            cat "$TMP/err"
            fail=1
            return
        fi
    done
    echo "ok   $f"
}

for t in block-basic single-line labels variables sizes stress \
         save-restore calls movzx gcc-coexist macros enum; do
    pos "$t"
done

# wrong-architecture text: the error names the name, its home
# architecture, and the target; nothing is silently reinterpreted
neg neg-aarch64-block "'x0' is an AArch64" "x86_64"
neg neg-aarch64-reg   "'w1' is an AArch64" "x86_64"
neg neg-aarch64-insn  "'w1' is an AArch64" "x86_64"
neg neg-riscv         "RISC-V" "x86_64"
neg neg-undef         "nosuchvar" "x86_64"
neg neg-att           "x86_64"

# codegen shape: the save/restore of the non-volatile registers a
# block writes wraps the block itself (save-restore.c writes rbx,
# r12, rsi and rdi)
if command -v objdump > /dev/null 2>&1; then
    if $TCC "$D/save-restore.c" -o "$TMP/sr" 2> "$TMP/err"; then
        objdump -d "$TMP/sr" > "$TMP/dis"
        body=$(grep -n 'mov.*\$0x3e7,%rbx' "$TMP/dis" | head -1 | cut -d: -f1)
        if [ -n "$body" ]; then
            head -n "$body" "$TMP/dis" | tail -6 | grep -q 'push.*%rbx' \
                && tail -n +"$body" "$TMP/dis" | head -8 | grep -q 'pop.*%rbx' \
                && echo "ok   save-restore-codegen" \
                || { echo "FAIL save-restore-codegen (no push/pop rbx around the block)"; fail=1; }
        else
            echo "FAIL save-restore-codegen (block instruction not found)"
            fail=1
        fi
    else
        echo "FAIL save-restore-codegen (compile)"
        cat "$TMP/err"
        fail=1
    fi
fi

# the two RISC targets: opportunistic, only when the cross
# compilers were built next to $TCC's binary
tccbin=$(echo $TCC | cut -d' ' -f1)
tccdir=$(dirname "$tccbin")

cneg() {
    cross=$1; f=$2; shift 2
    if "$tccdir/$cross" -c "$D/$f.c" -o "$TMP/x.o" > /dev/null 2> "$TMP/err"; then
        echo "FAIL $f (compiled, must not)"
        fail=1
        return
    fi
    for pat in "$@"; do
        if ! grep -q "$pat" "$TMP/err"; then
            echo "FAIL $f (error does not mention '$pat')"
            cat "$TMP/err"
            fail=1
            return
        fi
    done
    echo "ok   $f"
}

if [ -x "$tccdir/arm64-tcc" ]; then
    # x86 text fed to the aarch64 face: the rejection names the
    # x86 name and the aarch64 target
    if "$tccdir/arm64-tcc" -c "$D/block-basic.c" -o "$TMP/x.o" > /dev/null 2> "$TMP/err"; then
        echo "FAIL target-guard-arm64-tcc (compiled, must not)"
        fail=1
    elif grep -q "'eax' is an x86_64" "$TMP/err" && grep -q "aarch64" "$TMP/err"; then
        echo "ok   target-guard-arm64-tcc"
    else
        echo "FAIL target-guard-arm64-tcc (error does not name the name and the target)"
        cat "$TMP/err"
        fail=1
    fi
    if "$tccdir/arm64-tcc" -B"$tccdir" -c "$D/arm64-pos.c" -o "$TMP/x.o" > /dev/null 2> "$TMP/err"; then
        echo "ok   arm64-pos (compile)"
    else
        echo "FAIL arm64-pos (compile)"
        cat "$TMP/err"
        fail=1
    fi
    cneg arm64-tcc arm64-neg-x86reg "'eax' is an x86_64" "aarch64"
    cneg arm64-tcc arm64-neg-riscv "'addi' is a RISC-V" "aarch64"
    cneg arm64-tcc arm64-neg-undef "nosuchvar" "aarch64"
    cneg arm64-tcc arm64-neg-fpcall "contains a call" "aarch64"
    cneg arm64-tcc arm64-neg-sp "'sp'" "aarch64"
fi

if [ -x "$tccdir/riscv64-tcc" ]; then
    if "$tccdir/riscv64-tcc" -c "$D/block-basic.c" -o "$TMP/x.o" > /dev/null 2> "$TMP/err"; then
        echo "FAIL target-guard-riscv64-tcc (compiled, must not)"
        fail=1
    elif grep -q "'mov' is an x86_64" "$TMP/err" && grep -q "riscv64" "$TMP/err"; then
        echo "ok   target-guard-riscv64-tcc"
    else
        echo "FAIL target-guard-riscv64-tcc (error does not name the name and the target)"
        cat "$TMP/err"
        fail=1
    fi
    if "$tccdir/riscv64-tcc" -B"$tccdir" -nostdlib -static \
            "$D/riscv-pos.c" -o "$TMP/rvpos" > /dev/null 2> "$TMP/err"; then
        echo "ok   riscv-pos (compile)"
        # the freestanding binary needs no sysroot: run it when a
        # user-mode emulator is on PATH
        qemu=
        for q in qemu-riscv64-static qemu-riscv64; do
            if command -v "$q" > /dev/null 2>&1; then qemu=$q; break; fi
        done
        if [ -n "$qemu" ]; then
            if "$qemu" "$TMP/rvpos" > "$TMP/out" 2> "$TMP/err" \
                    && grep -q "riscv-pos-ok" "$TMP/out"; then
                echo "ok   riscv-pos (run)"
            else
                echo "FAIL riscv-pos (run)"
                cat "$TMP/out" "$TMP/err"
                fail=1
            fi
        fi
    else
        echo "FAIL riscv-pos (compile)"
        cat "$TMP/err"
        fail=1
    fi
    cneg riscv64-tcc riscv-neg-x86insn "'mov' is an x86_64" "riscv64"
    cneg riscv64-tcc riscv-neg-a64insn "'ldr' is an AArch64" "riscv64"
    cneg riscv64-tcc riscv-neg-a64reg "'w0' is an AArch64" "riscv64"
    cneg riscv64-tcc riscv-neg-undef "nosuchvar" "riscv64"
    cneg riscv64-tcc riscv-neg-fpcall "no float register survives a call" "riscv64"
    cneg riscv64-tcc riscv-neg-sp "'sp'" "riscv64"
fi

if [ "$fail" = 0 ]; then
    echo "MSVC-style asm tests: all ok"
else
    echo "MSVC-style asm tests: FAILURES"
fi
exit $fail
