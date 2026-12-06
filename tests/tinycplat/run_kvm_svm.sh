#!/bin/bash
# Route B of the SVM ladder: the bare-KVM carrier.
#
# Links the virtsvmrun payload at the carrier's load base and
# runs it as an L1 guest on the host's own KVM through the
# ioctl carrier (kvm_svm_run.c) - the payload's EFER.SVME and
# VMRUN execute through KVM's nested SVM on the machine's
# real AMD hardware; qemu is nowhere in the path.
#
# Exit: 0 = PASS; 1 = the carrier engaged and the run failed;
#       2 = the carrier reports SVM is not exposed to guests
#           (a setup fact, named by the carrier itself).
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/svm164

. "$TD/svm_stage.sh"
svm_build_stage || { echo "svm-bare-kvm: stage build failed"; exit 1; }

"$SVM_STAGE_CC" "$TD/virtsvmrun.c" -Wl,-Ttext=0x100000 \
    -o "$WORK/virtsvmrun.bin" \
    || { echo "svm-bare-kvm: payload link failed"; exit 1; }
gcc -O2 -Wall -o "$WORK/kvm_svm_run" "$TD/kvm_svm_run.c" \
    || { echo "svm-bare-kvm: carrier build failed"; exit 1; }

echo "svm-bare-kvm: running the payload as an L1 guest (nested SVM via host KVM)"
SUDO="sudo -n"
$SUDO true 2>/dev/null || SUDO=""
$SUDO "$WORK/kvm_svm_run" "$WORK/virtsvmrun.bin" 2>&1 | tee "$WORK/kvm-run.log"
rc=${PIPESTATUS[0]}
if [ $rc -eq 0 ]; then
    echo "svm-bare-kvm: PASS (route B - bare KVM carrier, no qemu)"
    exit 0
fi
if [ $rc -eq 2 ]; then
    echo "svm-bare-kvm: carrier reports SVM not exposed to guests (rc=2)"
    exit 2
fi
echo "svm-bare-kvm: FAIL (carrier engaged, rc=$rc)"
exit 1
