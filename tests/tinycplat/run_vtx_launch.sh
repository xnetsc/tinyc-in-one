#!/bin/bash
# The VT-x launch loop's place in the pipeline: a ladder,
# driven by probed facts - never by cpuinfo flags.
#
# The loop (VMXON -> VMCS setup -> VMLAUNCH -> the exit
# circulation) can only be verified where the machine's
# real VT-x is reachable, and the ladder names the routes
# in the order they are preferred:
#
#   A  direct: a kernel-module carrier loads the layer's
#      own source into the runner's kernel and the payload
#      VMXONs on the runner's CPU itself - no hypervisor
#      intermediation at all.  Engaged when the carrier is
#      present in the tree (tests/tinycplat/module/
#      run_module.sh) and the probe says VMX is visible to
#      the runner with FEATURE_CONTROL permitting VMXON.
#   B  bare KVM: the payload runs on the host's own KVM
#      through the ioctl carrier (run_kvm_bare.sh) - KVM
#      is the only layer between the payload and the
#      hardware, qemu is nowhere in the path.  Engaged
#      when the probe says KVM really works and its
#      supported CPUID carries the VMX bit.
#   C  neither route is reachable in this environment:
#      the loop is reported NOT VERIFIED IN THIS
#      ENVIRONMENT, with the facts that decided it, and
#      the leg exits 0 - the status is the deliverable,
#      carried in the log in words.  It is not a pass, and
#      it does not drag the data leg (leg (a), which runs
#      unconditionally before this one) down with it.
#
# When a route IS engaged, its failure fails this leg:
# an environment that offers VT-x and then breaks the
# loop is a red result, not a status.
set -u
cd "$(dirname "$0")/../.."
TD=$PWD/tests/tinycplat

echo "vtx-launch: the launch-loop ladder (A direct / B bare KVM / C named status)"

# the MSR facts need root (the msr device); take them when
# passwordless sudo is at hand, and let the probe report
# the gap in words when it is not
if command -v sudo >/dev/null && sudo -n true 2>/dev/null; then
    PROBE_OUT=$(sudo python3 "$TD/kvm_probe.py" --msr 2>&1)
else
    PROBE_OUT=$(python3 "$TD/kvm_probe.py" --msr 2>&1)
fi
echo "$PROBE_OUT" | sed 's/^/probe: /'
fact() { local v; v=$(echo "$PROBE_OUT" | grep -o "^fact $1=.*" | cut -d= -f2-); echo "${v:-unknown}"; }

# ---- route A ------------------------------------------------
if [ -x "$TD/module/run_module.sh" ] \
   && [ "$(fact vmx_visible_to_runner)" = "yes" ] \
   && [ "$(fact feature_control_vmxon_allowed)" = "yes" ]; then
    echo "vtx-launch: route A engaged (module carrier present, VMX visible to the runner)"
    if bash "$TD/module/run_module.sh"; then
        echo "vtx-launch: PASS (route A - direct, runner ring 0)"
        exit 0
    fi
    echo "vtx-launch: FAIL (route A engaged and failed)"
    exit 1
fi
if [ -x "$TD/module/run_module.sh" ]; then
    echo "vtx-launch: route A unavailable (carrier present; facts: vmx_visible_to_runner=$(fact vmx_visible_to_runner), feature_control_vmxon_allowed=$(fact feature_control_vmxon_allowed))"
else
    echo "vtx-launch: route A unavailable (no module carrier in this tree)"
fi

# ---- route B ------------------------------------------------
if [ "$(fact kvm_works)" = "yes" ] \
   && [ "$(fact vmx_in_kvm_supported_cpuid)" = "yes" ]; then
    echo "vtx-launch: route B engaged (KVM works, VMX passable to a guest)"
    LOG=$(mktemp)
    bash "$TD/run_kvm_bare.sh" 2>&1 | tee "$LOG"
    rc=${PIPESTATUS[0]}
    if [ $rc -eq 0 ] && grep -q "virtx86-bare: PASS" "$LOG"; then
        echo "vtx-launch: PASS (route B - bare KVM carrier, no qemu)"
        exit 0
    fi
    echo "vtx-launch: FAIL (route B engaged and failed, carrier rc=$rc)"
    exit 1
fi
echo "vtx-launch: route B unavailable (facts: kvm_works=$(fact kvm_works), vmx_in_kvm_supported_cpuid=$(fact vmx_in_kvm_supported_cpuid))"

# ---- route C: the named status ------------------------------
echo "vtx-launch: VT-x launch loop NOT VERIFIED IN THIS ENVIRONMENT"
echo "vtx-launch: deciding facts: cpu_vendor=$(fact cpu_vendor), cpu_model=$(fact cpu_model), vmx_visible_to_runner=$(fact vmx_visible_to_runner), kvm_works=$(fact kvm_works), vmx_in_kvm_supported_cpuid=$(fact vmx_in_kvm_supported_cpuid)"
echo "vtx-launch: the loop's scripts are in the tree and run wherever a route opens (tests/tinycplat/run_kvm_bare.sh; the qemu-carried run_kvm_virtx86.sh is the backup vehicle)"
exit 0
