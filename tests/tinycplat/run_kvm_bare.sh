#!/bin/bash
# Route B of the VT-x verification ladder: the virtx86kvm
# payload on the host's own KVM, driven by the bare ioctl
# carrier tests/tinycplat/kvm_run.c - no qemu anywhere in
# the path.  The payload runs as a KVM guest whose CPUID is
# KVM's supported set passed through, so its VMXON executes
# through KVM's nested VMX on the machine's real VT-x, and
# the guest it launches is the second (and last) layer.
#
# The route's preconditions are facts, probed - never read
# off cpuinfo flags: kvm_probe.py must report kvm_works=yes
# (it really created a VM and a vCPU) and
# vmx_in_kvm_supported_cpuid=yes (the VMX bit is in the set
# KVM can pass to a guest).  When the facts do not hold -
# an AMD runner, or a host that does not expose VMX - the
# leg reports its named status and exits 0: the launch loop
# is then NOT VERIFIED IN THIS ENVIRONMENT, which is a
# statement about the environment, carried in the log, not
# a silent pass and not a failure of the parts that did run.
# When the facts hold, any failure of the run itself fails
# the leg.
#
# Route A (a kernel-module carrier in the runner's own
# ring 0) is the preferred form when it exists; this route
# is the fallback the ladder defines, and either one counts
# as the launch loop verified in the CI environment.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/tinycplat-kvm-bare
STAGE=$WORK/stage
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }

echo "virtx86-bare (route B): the payload on host KVM, no qemu"

# ----------------------------------------------------------------
# preconditions: the decisive probe, facts over flags
# ----------------------------------------------------------------

PROBE_OUT=$(python3 "$TD/kvm_probe.py" 2>&1)
echo "$PROBE_OUT" | sed 's/^/probe: /'
fact() { local v; v=$(echo "$PROBE_OUT" | grep -o "^fact $1=.*" | cut -d= -f2-); echo "${v:-unknown}"; }
if [ "$(fact kvm_works)" != "yes" ] \
   || [ "$(fact vmx_in_kvm_supported_cpuid)" != "yes" ]; then
    echo "virtx86-bare: NOT VERIFIED IN THIS ENVIRONMENT" \
         "(route B preconditions unmet: kvm_works=$(fact kvm_works)," \
         "vmx_in_kvm_supported_cpuid=$(fact vmx_in_kvm_supported_cpuid)," \
         "cpu_vendor=$(fact cpu_vendor))"
    exit 0
fi
say_ok "route B preconditions hold (KVM works, VMX passable to a guest)"

# ----------------------------------------------------------------
# staging (the x86_64 half of run_tests.sh's build_stage, as
# in run_kvm_virtx86.sh)
# ----------------------------------------------------------------

mkdir -p "$WORK" "$STAGE"
sroot=$STAGE/x86_64
cc=$STAGE/tcc-x86_64-none
mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
         "$WORK/obj-x86_64"
# config.h and tccdefs_.h are generated in this tree
# (configure, and the Makefile's c2str rule - build.sh
# drives the same machinery); a fresh checkout has neither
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
say_ok "x86_64: stage built (libtinycplat.a, flatstart.o, libtcc1.a)"

"$cc" "$TD/virtx86kvm.c" -Wl,-Ttext=0x100000 \
    -o "$WORK/x86_64-virtx86kvm.bin" 2>"$WORK/link.log" \
    || { say_fail "virtx86kvm: flat link: $(cat "$WORK/link.log")"; exit 1; }
say_ok "virtx86kvm: payload linked"

gcc -O2 -Wall -o "$WORK/kvm_run" "$TD/kvm_run.c" \
    || { say_fail "kvm_run: carrier build"; exit 1; }
say_ok "kvm_run: carrier built"

# ----------------------------------------------------------------
# the run
# ----------------------------------------------------------------

log="$WORK/x86_64-virtx86kvm.serial"
timeout 120 "$WORK/kvm_run" "$WORK/x86_64-virtx86kvm.bin" \
    >"$log" 2>"$WORK/carrier.log"
rc=$?
echo "--- serial ---"
cat "$log" 2>/dev/null
echo "--- carrier ---"
cat "$WORK/carrier.log" 2>/dev/null
echo "---"
if [ $rc -ne 0 ]; then
    say_fail "virtx86kvm: carrier exit $rc (payload result or run break; see above)"
elif ! grep -q "VIRTX86KVM-OK" "$log"; then
    say_fail "virtx86kvm: marker VIRTX86KVM-OK missing"
elif ! grep -q "hv=KVMKVMKVM" "$log"; then
    say_fail "virtx86kvm: hypervisor vendor proof 'hv=KVMKVMKVM' missing"
else
    say_ok "virtx86kvm: marker VIRTX86KVM-OK, payload rc 0, hv=KVMKVMKVM"
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "virtx86-bare: PASS (route B - launch loop verified on host KVM, no qemu)"
else
    echo "virtx86-bare: FAILURES (see above)"
fi
exit $FAIL
