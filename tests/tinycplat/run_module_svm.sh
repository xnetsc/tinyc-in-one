#!/bin/bash
# Route A of the SVM ladder: the kernel-module carrier.
#
# Builds the tc164svm module against the running kernel,
# loads it, and runs the virtsvmrun payload on the runner's
# own CPU at ring 0 - EFER.SVME and VMRUN execute on the
# machine itself, no hypervisor anywhere in the path.
#
# Exit: 0 = PASS (the payload ran the full launch loop);
#       1 = the carrier engaged and the run failed;
#       2 = the carrier is unavailable in this environment,
#           with the deciding fact printed (kernel headers
#           absent and not installable, module loading
#           refused, no huge pages) - the ladder names it and
#           moves on; it is not a payload verdict.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
MOD=$TD/svm-module
WORK=$ROOT/build/svm164
SUDO=
[ "$(id -u)" -ne 0 ] && SUDO="sudo -n"

. "$TD/svm_stage.sh"

KBUILD=/lib/modules/$(uname -r)/build
if [ ! -d "$KBUILD" ]; then
    echo "svm-module: kernel build dir $KBUILD absent; trying to install headers"
    if command -v apt-get >/dev/null && $SUDO true 2>/dev/null; then
        $SUDO apt-get update -qq >/dev/null 2>&1
        $SUDO apt-get install -y -qq "linux-headers-$(uname -r)" >/dev/null 2>&1
    fi
fi
if [ ! -d "$KBUILD" ]; then
    echo "svm-module: UNAVAILABLE (no kernel headers for $(uname -r), and installing them did not provide any)"
    exit 2
fi

svm_build_stage || { echo "svm-module: stage build failed"; exit 1; }

echo "svm-module: building tc164svm.ko against $KBUILD"
if ! make -C "$KBUILD" M="$MOD" modules >"$WORK/module-build.log" 2>&1; then
    sed 's/^/    /' "$WORK/module-build.log" | tail -30
    echo "svm-module: module build failed"
    exit 1
fi
gcc -O2 -Wall -o "$WORK/svm-runner" "$MOD/runner.c" \
    || { echo "svm-module: runner build failed"; exit 1; }

# one huge page for the payload region, plus headroom
cur=$(cat /proc/sys/vm/nr_hugepages 2>/dev/null || echo 0)
if [ "$cur" -lt 4 ]; then
    echo 8 | $SUDO tee /proc/sys/vm/nr_hugepages >/dev/null 2>&1
fi
if ! grep -q "HugePages_Free:\s*[1-9]" /proc/meminfo; then
    echo "svm-module: UNAVAILABLE (no free huge pages after asking for 8)"
    exit 2
fi

$SUDO rmmod tc164svm 2>/dev/null
if ! $SUDO insmod "$MOD/tc164svm.ko" 2>"$WORK/insmod.log"; then
    sed 's/^/    /' "$WORK/insmod.log"
    echo "svm-module: UNAVAILABLE (insmod refused: $(cat "$WORK/insmod.log"))"
    exit 2
fi
echo "svm-module: module loaded; running the payload at ring 0"
$SUDO "$WORK/svm-runner" "$SVM_STAGE_CC" "$TD/virtsvmrun.c" \
    2>&1 | tee "$WORK/module-run.log"
rc=${PIPESTATUS[0]}
# the kernel's own account of the run: if the payload run
# oopsed in the ioctl, the oops text is the evidence - print
# the tail of the kernel log either way
echo "svm-module: kernel log tail after the run:"
$SUDO dmesg 2>/dev/null | tail -50 | sed 's/^/    dmesg: /' || true
$SUDO rmmod tc164svm 2>/dev/null
if [ $rc -eq 0 ]; then
    echo "svm-module: PASS (route A - direct, runner ring 0, no hypervisor)"
    exit 0
fi
echo "svm-module: FAIL (carrier engaged, runner rc=$rc)"
exit 1
