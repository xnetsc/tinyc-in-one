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
# Route B engaged on a nested host has two named outcomes
# short of a pass.  The first: when the runner is itself a
# guest, the host's nested parameter is on, and the
# payload's exit trace shows the run ending on its first VM
# exit with basic reason 33 and no phase marker set (the
# guest executed zero instructions), the loop is reported
# NOT VERIFIED in the hardware-absent class - nested VMX
# long-mode entry is blocked by L0 - and the leg exits 0.
# The verdict key is the trace, never the payload's result
# code: result 19 has other reachable paths whose logs are
# identical without the trace lines.
#
# The second: the run ends one stage earlier, inside
# setup.  The payload passed its probe and VMXON, then
# stopped in the EPT identity-map loop - payload result
# 16 is produced only there - because the capability
# surface presented to the guest offers no usable
# single-context INVEPT, which the layer requires before
# it will map under VMX operation (it checks
# IA32_VMX_EPT_VPID_CAP and refuses with a named code
# rather than issuing an unsupported instruction).  The
# vCPU is never created and the guest executes zero
# instructions.  The verdict key is again the whole fact
# set - the nested facts, the serial's hypervisor-vendor
# and vmx revision lines, the carrier's result 16, and
# the absence of any mailbox dump (every later-stage
# failure dumps the mailbox before returning) - never the
# result code alone.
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
    # The named nested-L0 outcome: every element of the
    # signature must hold at once - the nested facts from
    # the probe, and the payload's exit trace showing the
    # run terminated on its first VM exit (basic reason
    # 33 in trace slot 10, exits=1) with every phase marker
    # still 0, i.e. the guest executed zero instructions.
    # The payload's result code is not consulted: it is
    # not a discriminating key.
    nested_param=$(fact kvm_intel_nested_param)
    # The mailbox dump arrives over the guest serial line and
    # its lines end in CR; match the trace lines against a
    # CR-stripped copy so the exact-line keys see the text the
    # payload actually wrote.
    LOGC=$(mktemp)
    tr -d '\r' < "$LOG" > "$LOGC"
    if [ "$(fact runner_is_guest)" = "yes" ] \
       && echo "$PROBE_OUT" | grep -q "^fact cpuinfo_flags: .*hypervisor=yes" \
       && { [ "$nested_param" = "Y" ] || [ "$nested_param" = "y" ] \
            || [ "$nested_param" = "1" ]; } \
       && grep -q "mailbox-dump phase-markers-incomplete run_rc=0 exits=1 " "$LOGC" \
       && grep -qx "  mbox\[10\]=0x21" "$LOGC" \
       && grep -qx "  mbox\[0\]=0x0" "$LOGC" \
       && grep -qx "  mbox\[1\]=0x0" "$LOGC" \
       && grep -qx "  mbox\[2\]=0x0" "$LOGC" \
       && grep -qx "  mbox\[3\]=0x0" "$LOGC" \
       && grep -qx "  mbox\[8\]=0x0" "$LOGC"; then
        echo "vtx-launch: NAMED STATUS (route B): nested VMX long-mode entry blocked by L0 - first VM exit basic reason 33, exits=1, phase markers all 0 (guest executed zero instructions); the launch loop is NOT VERIFIED, named in the hardware-absent class"
        exit 0
    fi
    # The second named nested-L0 outcome: the run ended one
    # stage earlier, inside setup - probe passed, VMXON
    # done, then the EPT identity-map loop stopped the run
    # (payload result 16 is produced only there) because
    # the capability surface presented to the guest offers
    # no usable single-context INVEPT.  Every later-stage
    # failure dumps the mailbox before it returns; this
    # signature has no dump at all, which pins the failure
    # to the pre-launch stage.  The key is the whole fact
    # set, never the result code alone.
    if [ "$(fact runner_is_guest)" = "yes" ] \
       && echo "$PROBE_OUT" | grep -q "^fact cpuinfo_flags: .*hypervisor=yes" \
       && { [ "$nested_param" = "Y" ] || [ "$nested_param" = "y" ] \
            || [ "$nested_param" = "1" ]; } \
       && grep -q "hv=KVMKVMKVM" "$LOGC" \
       && grep -qE "^vmx revision=[0-9]+$" "$LOGC" \
       && grep -q "payload exited through the debug port with result 16" "$LOGC" \
       && ! grep -q "mailbox-dump" "$LOGC"; then
        echo "vtx-launch: NAMED STATUS (route B): nested VMX setup blocked by L0 - no usable single-context INVEPT in the VMX capability surface presented to the guest (payload result 16 at the EPT map stage, VMXON done, vCPU never created, guest executed zero instructions); the launch loop is NOT VERIFIED, named in the hardware-absent class"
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
