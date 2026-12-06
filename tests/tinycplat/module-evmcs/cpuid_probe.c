/* Userspace capability probe for Hyper-V enlightened VMCS.
 *
 * Prints the Hyper-V CPUID discovery surface exactly as this
 * machine presents it to a guest, plus the current value of
 * the VP assist page MSR (read through /dev/cpu/0/msr when
 * permitted), and a verdict line computed from the same two
 * conditions KVM checks in vmx_init before it enables eVMCS:
 *
 *   CPUID 0x40000004 EAX bit 14
 *       (HV_X64_ENLIGHTENED_VMCS_RECOMMENDED), and
 *   CPUID 0x4000000A EAX low byte (the highest eVMCS version
 *   the hypervisor supports) >= 1 (KVM_EVMCS_VERSION).
 *
 * CPUID is unprivileged, so this runs as any user; the MSR
 * read needs root and the msr module - both are reported, not
 * assumed. Every line is prefixed EVMCS-PROBE so CI logs can be
 * quoted verbatim as the discovery evidence.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <cpuid.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

#define HV_MSR_VP_ASSIST_PAGE 0x40000073u
#define HV_MSR_VP_INDEX       0x40000002u

static void leaf(unsigned int l, unsigned int sl,
                 unsigned int *a, unsigned int *b,
                 unsigned int *c, unsigned int *d)
{
    __cpuid_count(l, sl, *a, *b, *c, *d);
}

static int read_msr(unsigned int msr, uint64_t *out)
{
    int fd = open("/dev/cpu/0/msr", O_RDONLY);
    ssize_t n;

    if (fd < 0)
        return -errno;
    n = pread(fd, out, 8, (off_t)msr);
    close(fd);
    if (n != 8)
        return -EIO;
    return 0;
}

int main(void)
{
    unsigned int a, b, c, d;
    unsigned int max_leaf, hints, nested;
    char sig[13];
    int hv_present, sig_ok, recommended, version, exposed;
    uint64_t msr;
    int err;

    leaf(1, 0, &a, &b, &c, &d);
    hv_present = (c >> 31) & 1;
    printf("EVMCS-PROBE cpuid.1:ECX=0x%08x hypervisor_present=%d "
           "vmx=%d\n", c, hv_present, (c >> 5) & 1);

    leaf(0x40000000, 0, &max_leaf, &b, &c, &d);
    memcpy(sig + 0, &b, 4);
    memcpy(sig + 4, &c, 4);
    memcpy(sig + 8, &d, 4);
    sig[12] = 0;
    sig_ok = strcmp(sig, "Microsoft Hv") == 0;
    printf("EVMCS-PROBE cpuid.40000000 max_leaf=0x%x "
           "signature=\"%s\" microsoft_hv=%d\n",
           max_leaf, sig, sig_ok);

    leaf(0x40000001, 0, &a, &b, &c, &d);
    printf("EVMCS-PROBE cpuid.40000001 EAX=0x%08x "
           "(interface signature)\n", a);

    leaf(0x40000003, 0, &a, &b, &c, &d);
    printf("EVMCS-PROBE cpuid.40000003 EAX=0x%08x EBX=0x%08x "
           "(feature identification / privileges)\n", a, b);

    leaf(0x40000004, 0, &hints, &b, &c, &d);
    recommended = (hints >> 14) & 1;
    printf("EVMCS-PROBE cpuid.40000004 EAX=0x%08x "
           "enlightened_vmcs_recommended=%d EBX=0x%08x "
           "ECX=0x%08x EDX=0x%08x\n", hints, recommended, b, c, d);

    leaf(0x4000000A, 0, &nested, &b, &c, &d);
    version = nested & 0xFF;
    printf("EVMCS-PROBE cpuid.4000000A EAX=0x%08x "
           "evmcs_version=%d EBX=0x%08x\n", nested, version, b);

    err = read_msr(HV_MSR_VP_ASSIST_PAGE, &msr);
    if (err == 0)
        printf("EVMCS-PROBE msr.40000073 (VP assist page) = "
               "0x%llx enable=%llu pa=0x%llx\n",
               (unsigned long long)msr,
               (unsigned long long)(msr & 1),
               (unsigned long long)(msr & ~0xFFFULL));
    else
        printf("EVMCS-PROBE msr.40000073 unreadable err=%d "
               "(needs root + msr module)\n", err);

    err = read_msr(HV_MSR_VP_INDEX, &msr);
    if (err == 0)
        printf("EVMCS-PROBE msr.40000002 (VP index) = %llu\n",
               (unsigned long long)msr);
    else
        printf("EVMCS-PROBE msr.40000002 unreadable err=%d\n",
               err);

    exposed = hv_present && sig_ok && recommended &&
              version >= 1;
    printf("EVMCS-PROBE verdict evmcs_exposed=%d "
           "(kvm conditions: recommended && version>=1)\n",
           exposed);
    return 0;
}
