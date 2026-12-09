#!/bin/bash
# The SVM launch loop's place in the pipeline: a ladder,
# driven by probed facts - never by cpuinfo flags alone.
#
# The loop (EFER.SVME -> VMCB setup -> VMRUN -> the exit
# circulation) can only be verified where the machine's real
# SVM is reachable, and the ladder names the routes in the
# order they are preferred:
#
#   A  direct: a kernel-module carrier (svm-module/) runs
#      the virtsvmrun payload on the runner's CPU itself at
#      ring 0 - no hypervisor intermediation at all.
#      Engaged when the probe says the CPU is AMD with SVM
#      visible and not disabled (VM_CR.SVMDIS clear).
#   B  bare KVM: the payload runs on the host's own KVM
#      through the ioctl carrier (kvm_svm_run.c) - KVM's
#      nested SVM is the only layer between the payload and
#      the hardware, qemu is nowhere in the path.  Engaged
#      when the probe says KVM really works and its
#      supported CPUID carries SVM with nested paging.
#   C  neither route is reachable in this environment: the
#      loop is reported NOT VERIFIED IN THIS ENVIRONMENT,
#      with the facts that decided it, and the leg exits 0 -
#      the status is the deliverable, carried in the log in
#      words.  It is not a pass, and it does not drag the
#      data leg (which runs unconditionally in the suite)
#      down with it.
#
# When a route IS engaged, its failure fails this leg: an
# environment that offers SVM and then breaks the loop is a
# red result, not a status.  A carrier that cannot be built
# or loaded at all reports its own named unavailability
# (exit 2 from the route script) and the ladder moves on.
set -u
cd "$(dirname "$0")/../.."
TD=$PWD/tests/tinycplat

echo "svm-launch: the launch-loop ladder (A direct / B bare KVM / C named status)"

# the MSR facts need root (the msr device); take them when
# passwordless sudo is at hand, and let the probe report the
# gap in words when it is not
if command -v sudo >/dev/null && sudo -n true 2>/dev/null; then
    PROBE_OUT=$(sudo python3 "$TD/svm_probe.py" --msr 2>&1)
else
    PROBE_OUT=$(python3 "$TD/svm_probe.py" --msr 2>&1)
fi
echo "$PROBE_OUT" | sed 's/^/probe: /'
fact() { local v; v=$(echo "$PROBE_OUT" | grep -o "^fact $1=.*" | cut -d= -f2-); echo "${v:-unknown}"; }

# ---- route A ------------------------------------------------
if [ "$(fact cpu_vendor)" = "AuthenticAMD" ] \
   && [ "$(fact svm_visible_to_runner)" = "yes" ] \
   && [ "$(fact svm_not_disabled)" != "no" ]; then
    echo "svm-launch: route A engaged (AMD, SVM visible to the runner, SVMDIS not set)"
    bash "$TD/run_module_svm.sh" 2>&1 | tee /tmp/tc164-route-a.log
    rc=${PIPESTATUS[0]}
    if [ $rc -eq 0 ]; then
        echo "svm-launch: PASS (route A - direct, runner ring 0)"
        exit 0
    fi
    if [ $rc -eq 2 ]; then
        echo "svm-launch: route A unavailable (carrier fact above); trying route B"
    else
        # route A engaged and failed: that is the verdict.
        # As diagnosis only, if the KVM facts allow route B,
        # run it too - whether the same payload state is
        # accepted by the kernel's own nested-SVM checks
        # separates a state error from a carrier fact.  The
        # diagnostic never changes the verdict.
        if [ "$(fact kvm_works)" = "yes" ] \
           && [ "$(fact svm_in_kvm_supported_cpuid)" = "yes" ] \
           && [ "$(fact svm_npt_in_kvm_supported_cpuid)" = "yes" ]; then
            echo "svm-launch: diagnostic - route B on the same payload:"
            bash "$TD/run_kvm_svm.sh" 2>&1 | tee /tmp/tc164-route-b-diag.log
            echo "svm-launch: diagnostic - route B rc=${PIPESTATUS[0]}"
        fi
        echo "svm-launch: FAIL (route A engaged and failed)"
        exit 1
    fi
else
    echo "svm-launch: route A unavailable (facts: cpu_vendor=$(fact cpu_vendor), svm_visible_to_runner=$(fact svm_visible_to_runner), svm_not_disabled=$(fact svm_not_disabled))"
fi

# ---- route B ------------------------------------------------
if [ "$(fact kvm_works)" = "yes" ] \
   && [ "$(fact svm_in_kvm_supported_cpuid)" = "yes" ] \
   && [ "$(fact svm_npt_in_kvm_supported_cpuid)" = "yes" ]; then
    echo "svm-launch: route B engaged (KVM works, SVM with nested paging passable to a guest)"
    bash "$TD/run_kvm_svm.sh" 2>&1 | tee /tmp/tc164-route-b.log
    rc=${PIPESTATUS[0]}
    if [ $rc -eq 0 ]; then
        echo "svm-launch: PASS (route B - bare KVM carrier, no qemu)"
        exit 0
    fi
    echo "svm-launch: FAIL (route B engaged and failed, rc=$rc)"
    exit 1
fi
echo "svm-launch: route B unavailable (facts: kvm_works=$(fact kvm_works), svm_in_kvm_supported_cpuid=$(fact svm_in_kvm_supported_cpuid), svm_npt_in_kvm_supported_cpuid=$(fact svm_npt_in_kvm_supported_cpuid))"

# ---- route C: the named status ------------------------------
echo "svm-launch: SVM launch loop NOT VERIFIED IN THIS ENVIRONMENT"
echo "svm-launch: deciding facts: cpu_vendor=$(fact cpu_vendor), cpu_model=$(fact cpu_model), svm_visible_to_runner=$(fact svm_visible_to_runner), svm_not_disabled=$(fact svm_not_disabled), kvm_works=$(fact kvm_works), svm_in_kvm_supported_cpuid=$(fact svm_in_kvm_supported_cpuid), kernel_build_dir=$(fact kernel_build_dir)"
echo "svm-launch: the loop's scripts are in the tree and run wherever a route opens (tests/tinycplat/run_svm_launch.sh)"
exit 0
