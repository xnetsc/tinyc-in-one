#!/bin/bash
# Route B bisect vehicle: virtx86diag.c under the bare KVM
# carrier, one build per -DVARIANT.  Diagnostic only - this
# script is not a gate and exits 0 whenever its staging
# built and every variant ran; the verdicts are in the log
# lines ("diag verdict variant=n verdict=m ...") and in the
# VMCS dumps.  Preconditions are the route B facts, probed
# exactly as run_kvm_bare.sh probes them; without nested
# VMX the leg reports NOT VERIFIED and exits 0.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/tinycplat-kvm-diag
STAGE=$WORK/stage
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }

echo "virtx86-diag (route B bisect): one VMCS field delta per variant"

PROBE_OUT=$(python3 "$TD/kvm_probe.py" 2>&1)
echo "$PROBE_OUT" | sed 's/^/probe: /'
fact() { local v; v=$(echo "$PROBE_OUT" | grep -o "^fact $1=.*" | cut -d= -f2-); echo "${v:-unknown}"; }
if [ "$(fact kvm_works)" != "yes" ] \
   || [ "$(fact vmx_in_kvm_supported_cpuid)" != "yes" ]; then
    echo "virtx86-diag: NOT VERIFIED IN THIS ENVIRONMENT" \
         "(route B preconditions unmet: kvm_works=$(fact kvm_works)," \
         "vmx_in_kvm_supported_cpuid=$(fact vmx_in_kvm_supported_cpuid)," \
         "cpu_vendor=$(fact cpu_vendor))"
    exit 0
fi
say_ok "route B preconditions hold (KVM works, VMX passable to a guest)"

mkdir -p "$WORK" "$STAGE"
sroot=$STAGE/x86_64
cc=$STAGE/tcc-x86_64-none
mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
         "$WORK/obj-x86_64"
if [ ! -f vendor-tinycc/config.h ] || [ ! -f vendor-tinycc/tccdefs_.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null \
        && make tccdefs_.h >/dev/null 2>&1) \
        || { say_fail "x86_64: vendor generated headers"; exit 1; }
fi
if [ ! -x "$cc" ]; then
    gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_X86_64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$sroot\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || { say_fail "x86_64: test compiler build"; exit 1; }
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$sroot/include/"
cp freestanding-include/*.h "$sroot/include-libc/"
(cd vendor-tinycc && make "cross-x86_64-none" >/dev/null 2>&1) \
    || { say_fail "x86_64: libtcc1 build"; exit 1; }
cp "vendor-tinycc/x86_64-none-libtcc1.a" "$sroot/lib/libtcc1.a" \
    || { say_fail "x86_64: libtcc1 stage"; exit 1; }
"$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
    || { say_fail "x86_64: flatstart build"; exit 1; }
objs=""
for f in tinycplat tinycplat-x86_64 tinycvirt tinycvirt-x86_64; do
    "$cc" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj-x86_64/$f.o" \
        -Ivendor-tinycc/lib \
        || { say_fail "x86_64: $f.c build"; exit 1; }
    objs="$objs $WORK/obj-x86_64/$f.o"
done
for f in tinycplat-x86_64-ops tinycplat-x86_64-vectors tinycvirt-x86_64-ops; do
    "$cc" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj-x86_64/$f.o" \
        || { say_fail "x86_64: $f.s build"; exit 1; }
    objs="$objs $WORK/obj-x86_64/$f.o"
done
ar rcs "$sroot/lib/libtinycplat.a" $objs \
    || { say_fail "x86_64: libtinycplat archive"; exit 1; }
say_ok "x86_64: stage built"

gcc -O2 -Wall -o "$WORK/kvm_run" "$TD/kvm_run.c" \
    || { say_fail "kvm_run: carrier build"; exit 1; }
say_ok "kvm_run: carrier built"

for v in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21; do
    bin="$WORK/x86_64-virtx86diag-v$v.bin"
    "$cc" -DVARIANT=$v "$TD/virtx86diag.c" -Wl,-Ttext=0x100000 \
        -o "$bin" 2>"$WORK/link-v$v.log" \
        || { say_fail "virtx86diag v$v: link: $(cat "$WORK/link-v$v.log")"; continue; }
    log="$WORK/diag-v$v.serial"
    timeout 120 "$WORK/kvm_run" "$bin" >"$log" 2>"$WORK/carrier-v$v.log"
    rc=$?
    echo "=== diag variant $v (carrier rc $rc) ==="
    cat "$log" 2>/dev/null
    cat "$WORK/carrier-v$v.log" 2>/dev/null | sed 's/^/carrier: /'
done

echo
echo "virtx86-diag: done (diagnostic; verdicts above)"
exit 0
