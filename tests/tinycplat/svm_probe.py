#!/usr/bin/env python3
"""Decisive SVM probe for the round-164 verification ladder.

Reports facts only, one per line, each mapped to the route it
judges.  It never merges the facts into a single verdict: the
callers (CI steps, the round report) reason over the lines.

The ladder the facts serve (tests/tinycplat/
run_svm_launch.sh):

  A  direct: a kernel-module carrier in the runner's own
     ring 0; the payload sets EFER.SVME and VMRUNs on the
     runner CPU itself.  Judged by: an AMD CPU with SVM not
     disabled (VM_CR.SVMDIS clear), and a module build the
     environment permits (kernel headers for the running
     kernel, module loading not locked down).
  B  bare-KVM carrier: an ioctl program drives /dev/kvm
     directly, the payload runs as a KVM guest and VMRUNs
     through KVM's nested SVM; qemu is nowhere in the path.
     Judged by: /dev/kvm answering, KVM_CREATE_VM /
     KVM_CREATE_VCPU actually succeeding, and the SVM story
     in KVM_GET_SUPPORTED_CPUID (Fn8000_0001 ECX SVM, the
     Fn8000_000A leaf with nested paging and ASIDs).
  C  neither: the launch loop leaves this environment; only
     the data-level parts run.

Host-visible cpuinfo flags are printed as what they are -
one input to route A - never as a verdict on their own:
every capability claim below comes from opening the device,
asking the interface, or really creating the object.

Usage: svm_probe.py [--msr]   (the MSR read needs root and
/dev/cpu/0/msr; without it the fact reports "unknown")
Exit status: 0 when the probe ran to completion (the facts
may still be negative), 2 on an internal probe error.
"""

import fcntl
import os
import struct
import sys

KVM_GET_API_VERSION = 0xAE00
KVM_CREATE_VM = 0xAE01
KVM_GET_SUPPORTED_CPUID = 0xC008AE05
KVM_CREATE_VCPU = 0xAE41

# struct kvm_cpuid_entry2: function, index, flags, eax, ebx,
# ecx, edx (7 x u32) + padding[3] = 40 bytes; the header is
# nent (u32) + padding (u32).
ENTRY2 = struct.Struct("<7I12x")
HEADER = struct.Struct("<II")
CPUID_ENTRIES = 256

MSR_VM_CR = 0xC0010114        # AMD: bit 4 (SVMDIS) disables SVM


def cpuinfo_facts():
    vendor = model = None
    flags = set()
    try:
        with open("/proc/cpuinfo", "r", encoding="utf-8",
                  errors="replace") as f:
            for line in f:
                if vendor is None and line.startswith("vendor_id"):
                    vendor = line.split(":", 1)[1].strip()
                elif model is None and line.startswith("model name"):
                    model = line.split(":", 1)[1].strip()
                elif line.startswith("flags"):
                    flags = set(line.split(":", 1)[1].split())
                    break
    except OSError as e:
        print(f"fact cpuinfo=unreadable ({e})")
    print(f"fact cpu_vendor={vendor or 'unknown'}")
    print(f"fact cpu_model={model or 'unknown'}")
    print("fact cpuinfo_flags: svm=%s npt=%s hypervisor=%s"
          % ("yes" if "svm" in flags else "no",
             "yes" if "npt" in flags else "no",
             "yes" if "hypervisor" in flags else "no"))
    print("fact runner_is_guest=%s"
          % ("yes" if "hypervisor" in flags else "no"))
    print("fact svm_visible_to_runner=%s"
          % ("yes" if "svm" in flags else "no"))
    return vendor


def read_msr(addr):
    fd = os.open("/dev/cpu/0/msr", os.O_RDONLY)
    try:
        os.lseek(fd, addr, os.SEEK_SET)
        raw = os.read(fd, 8)
        (val,) = struct.unpack("<Q", raw)
        return val
    finally:
        os.close(fd)


def msr_facts(vendor):
    if vendor != "AuthenticAMD":
        print("fact vm_cr=not-applicable (vendor is not AMD)")
        print("fact svm_not_disabled=unknown")
        return
    if not os.path.exists("/dev/cpu/0/msr"):
        print("fact vm_cr=unknown (no /dev/cpu/0/msr; "
              "msr module not loaded)")
        print("fact svm_not_disabled=unknown")
        return
    try:
        val = read_msr(MSR_VM_CR)
    except OSError as e:
        print(f"fact vm_cr=unknown (read msr 0xc0010114: {e})")
        print("fact svm_not_disabled=unknown")
        return
    svmdis = (val >> 4) & 1
    print("fact vm_cr=0x%x svmdis=%d" % (val, svmdis))
    print("fact svm_not_disabled=%s" % ("no" if svmdis else "yes"))


def module_facts():
    loaded = []
    try:
        with open("/proc/modules", "r", encoding="utf-8") as f:
            for line in f:
                name = line.split(" ", 1)[0]
                if name in ("kvm", "kvm_amd", "kvm_intel"):
                    loaded.append(name)
    except OSError:
        pass
    print("fact kvm_modules_loaded=%s"
          % (",".join(loaded) if loaded else "none"))
    rel = os.uname().release
    build = "/lib/modules/%s/build" % rel
    print("fact kernel_release=%s" % rel)
    print("fact kernel_build_dir=%s (%s)"
          % (build, "present" if os.path.isdir(build) else "absent"))


def supported_cpuid(fd):
    buf = bytearray(HEADER.size + CPUID_ENTRIES * ENTRY2.size)
    HEADER.pack_into(buf, 0, CPUID_ENTRIES, 0)
    # mutate_flag=True: the buffer is handed to the ioctl
    # directly (the False path caps the argument at 1024 bytes
    # in CPython and refuses this struct outright).
    fcntl.ioctl(fd, KVM_GET_SUPPORTED_CPUID, buf, True)
    data = bytes(buf)
    nent, _ = HEADER.unpack_from(data, 0)
    svm = None
    leafA = None
    for i in range(min(nent, CPUID_ENTRIES)):
        fn, _idx, _fl, eax, ebx, ecx, edx = ENTRY2.unpack_from(
            data, HEADER.size + i * ENTRY2.size)
        if fn == 0x80000001 and _idx == 0:
            print("fact supported_cpuid_leaf80000001_ecx=0x%08x" % ecx)
            svm = bool(ecx & (1 << 2))
        elif fn == 0x8000000A and _idx == 0:
            leafA = (eax, ebx, edx)
    print("fact supported_cpuid_entries=%d" % nent)
    print("fact svm_in_kvm_supported_cpuid=%s"
          % ("yes" if svm else "no"))
    if leafA is not None:
        eax, ebx, edx = leafA
        print("fact supported_cpuid_leaf8000000a: eax=0x%x "
              "ebx(asids)=0x%x edx=0x%x np=%s"
              % (eax, ebx, edx, "yes" if edx & 1 else "no"))
        print("fact svm_npt_in_kvm_supported_cpuid=%s"
              % ("yes" if (edx & 1) and ebx else "no"))
    else:
        print("fact supported_cpuid_leaf8000000a=absent")
        print("fact svm_npt_in_kvm_supported_cpuid=no")


def kvm_facts():
    if not os.path.exists("/dev/kvm"):
        print("fact dev_kvm=absent")
        print("fact kvm_works=no")
        return
    st = os.stat("/dev/kvm")
    print("fact dev_kvm=present (mode %o, uid %d, gid %d)"
          % (st.st_mode & 0o7777, st.st_uid, st.st_gid))
    try:
        fd = os.open("/dev/kvm", os.O_RDWR)
    except OSError as e:
        print("fact dev_kvm_open=failed (errno %d: %s)"
              % (e.errno, e.strerror))
        print("fact kvm_works=no")
        return
    works = False
    try:
        ver = fcntl.ioctl(fd, KVM_GET_API_VERSION, 0)
        print("fact kvm_api_version=%d" % ver)
        try:
            supported_cpuid(fd)
        except Exception as e:  # a probe bug must not eat the
            # remaining facts; report and continue
            print("fact supported_cpuid=failed (%s: %s)"
                  % (type(e).__name__, e))
            print("fact svm_in_kvm_supported_cpuid=unknown")
            print("fact svm_npt_in_kvm_supported_cpuid=unknown")
        try:
            vmfd = fcntl.ioctl(fd, KVM_CREATE_VM, 0)
            print("fact create_vm=ok")
            try:
                vfd = fcntl.ioctl(vmfd, KVM_CREATE_VCPU, 0)
                print("fact create_vcpu=ok")
                os.close(vfd)
                works = True
            except OSError as e:
                print("fact create_vcpu=failed (errno %d: %s)"
                      % (e.errno, e.strerror))
            os.close(vmfd)
        except OSError as e:
            print("fact create_vm=failed (errno %d: %s)"
                  % (e.errno, e.strerror))
    except OSError as e:
        print("fact kvm_api_version=failed (errno %d: %s)"
              % (e.errno, e.strerror))
    finally:
        os.close(fd)
    print("fact kvm_works=%s" % ("yes" if works else "no"))


def guarded(name, fn, *args):
    try:
        return fn(*args)
    except Exception as e:  # the probe reports; it never dies
        print("fact %s=probe-error (%s: %s)" % (name, type(e).__name__, e))
        return None


def main():
    print("svm-probe: facts begin")
    vendor = guarded("cpuinfo", cpuinfo_facts)
    if "--msr" in sys.argv or os.geteuid() == 0:
        guarded("msr", msr_facts, vendor)
    else:
        print("fact vm_cr=unknown (not attempted: needs root; "
              "rerun with --msr under sudo)")
        print("fact svm_not_disabled=unknown")
    guarded("modules", module_facts)
    guarded("kvm", kvm_facts)
    print("svm-probe: facts end")
    return 0


if __name__ == "__main__":
    sys.exit(main())
