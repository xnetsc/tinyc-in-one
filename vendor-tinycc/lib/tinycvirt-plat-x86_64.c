/* tinycvirt-plat-x86_64.c - CPUID platform query (see
 * tinycvirt-plat.h).  Vendor string from leaf 0 first; the
 * capability bits are then read only from that vendor's
 * leaves, so an Intel bit can never be set by an AMD leaf's
 * coincidental layout or the other way round. */
#include "tinycvirt-plat.h"
#include "tinycvirt.h" /* TINYCVIRT_E_INVAL */

static void cpuid(uint32_t leaf, uint32_t subleaf,
                  uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d)
{
    __asm__ volatile("cpuid"
                     : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                     : "a"(leaf), "c"(subleaf));
}

int tinycvirt_plat_query(struct tinycvirt_plat_info *info)
{
    uint32_t a, b, c, d;
    uint32_t vb, vc, vd;

    if (!info)
        return TINYCVIRT_E_INVAL;

    cpuid(0, 0, &a, &b, &c, &d);
    info->max_leaf = a;
    /* Leaf 0 returns the vendor string in EBX, EDX, ECX.
     * Keep those registers in vb / vc / vd: the next leaf
     * overwrites them, and the two vendors differ in what
     * Fn8000_0000 returns there - AMD repeats the vendor
     * string, Intel returns zeroes - so comparing the live
     * registers after that call reads the wrong leaf's data
     * on Intel and the right one on AMD only by accident. */
    vb = b;
    vc = c;
    vd = d;
    ((uint32_t *)info->vendor_str)[0] = b;
    ((uint32_t *)info->vendor_str)[1] = d;
    ((uint32_t *)info->vendor_str)[2] = c;
    info->vendor_str[12] = '\0';
    info->caps = 0;

    cpuid(0x80000000u, 0, &a, &b, &c, &d);
    info->max_ext_leaf = a;

    if (vb == 0x756e6547u && vd == 0x49656e69u && vc == 0x6c65746eu) {
        /* "GenuineIntel" */
        info->vendor = TINYCVIRT_VENDOR_INTEL;
        cpuid(1, 0, &a, &b, &c, &d);
        if (c & (1u << 5))
            info->caps |= TINYCVIRT_CAP_VMX;
        if (info->max_leaf >= 7) {
            cpuid(7, 0, &a, &b, &c, &d);
            if (b & (1u << 2))
                info->caps |= TINYCVIRT_CAP_SGX;
            if (c & (1u << 30))
                info->caps |= TINYCVIRT_CAP_SGX_LC;
        }
        if (info->max_leaf >= 0x21u) {
            /* Leaf 0x21 is the TDX enumeration leaf: the
             * signature "IntelTDX    " comes back in EBX,
             * ECX, EDX in that order (leaf 0's string uses
             * EBX, EDX, ECX instead).  This is enumeration
             * only; it says nothing about a loaded SEAM
             * module. */
            cpuid(0x21u, 0, &a, &b, &c, &d);
            if (b == 0x65746e49u && c == 0x5844546cu &&
                d == 0x20202020u)
                info->caps |= TINYCVIRT_CAP_TDX;
        }
    } else if (vb == 0x68747541u && vd == 0x69746e65u && vc == 0x444d4163u) {
        /* "AuthenticAMD" */
        info->vendor = TINYCVIRT_VENDOR_AMD;
        if (info->max_ext_leaf >= 0x80000001u) {
            cpuid(0x80000001u, 0, &a, &b, &c, &d);
            if (c & (1u << 2))
                info->caps |= TINYCVIRT_CAP_SVM;
        }
        if ((info->caps & TINYCVIRT_CAP_SVM)
            && info->max_ext_leaf >= 0x8000000au) {
            /* Fn8000_000A: EDX[0] is nested paging, EBX is
             * the number of ASIDs; the SVM backend needs
             * both before it can run a guest.  The leaf is
             * decoded only when SVM itself is present - a
             * hypervisor can hide the SVM bit while leaving
             * the leaf readable, and nested paging must not
             * be reported on its own there. */
            cpuid(0x8000000au, 0, &a, &b, &c, &d);
            if ((d & (1u << 0)) && b != 0)
                info->caps |= TINYCVIRT_CAP_SVM_NPT;
        }
        if (info->max_ext_leaf >= 0x8000001fu) {
            cpuid(0x8000001fu, 0, &a, &b, &c, &d);
            if (a & (1u << 0))
                info->caps |= TINYCVIRT_CAP_SME;
            if (a & (1u << 1))
                info->caps |= TINYCVIRT_CAP_SEV;
            if (a & (1u << 3))
                info->caps |= TINYCVIRT_CAP_SEV_ES;
            if (a & (1u << 4))
                info->caps |= TINYCVIRT_CAP_SEV_SNP;
        }
    } else {
        info->vendor = TINYCVIRT_VENDOR_OTHER;
    }
    return 0;
}

/* The x86 virtualization face's backend selection, as data:
 * vendor first (leaf 0), then that vendor's own capability
 * leaves - the Intel backend needs VMX, the AMD backend
 * needs SVM with nested paging and ASIDs.  A CPU of neither
 * vendor is TINYCVIRT_E_VENDOR; a CPU of the right vendor
 * without the facility is TINYCVIRT_E_NODEV.  Neither case
 * falls through to the other vendor's backend. */
int tinycvirt_x86_backend_probe(void)
{
    struct tinycvirt_plat_info info;
    int rc = tinycvirt_plat_query(&info);
    if (rc != 0)
        return rc;
    if (info.vendor == TINYCVIRT_VENDOR_INTEL) {
        if (info.caps & TINYCVIRT_CAP_VMX)
            return TINYCVIRT_X86_BACKEND_VMX;
        return TINYCVIRT_E_NODEV;
    }
    if (info.vendor == TINYCVIRT_VENDOR_AMD) {
        if ((info.caps & (TINYCVIRT_CAP_SVM | TINYCVIRT_CAP_SVM_NPT))
            == (TINYCVIRT_CAP_SVM | TINYCVIRT_CAP_SVM_NPT))
            return TINYCVIRT_X86_BACKEND_SVM;
        return TINYCVIRT_E_NODEV;
    }
    return TINYCVIRT_E_VENDOR;
}

/* The ordered confidential-computing verdict (see
 * tinycvirt-plat.h): SGX, then TDX, then SEV, stopping at
 * the first facility present.  Each step tests its own
 * vendor and its own bit from the one CPUID query, so a step
 * can only be satisfied by its own facility.  The SEV step
 * requires SEV-SNP, the facility this archive's SEV face
 * implements. */
int tinycvirt_plat_cc_probe(struct tinycvirt_cc_verdict *verdict)
{
    struct tinycvirt_plat_info info;
    int rc;

    if (!verdict)
        return TINYCVIRT_E_INVAL;
    rc = tinycvirt_plat_query(&info);
    if (rc != 0)
        return rc;
    verdict->vendor = info.vendor;
    verdict->caps = info.caps;
    verdict->sgx_found = 0;
    verdict->tdx_found = 0;
    verdict->sev_found = 0;

    if (info.vendor == TINYCVIRT_VENDOR_INTEL &&
        (info.caps & TINYCVIRT_CAP_SGX)) {
        verdict->sgx_found = 1;
        verdict->kind = TINYCVIRT_CC_SGX;
        verdict->stopped_at = TINYCVIRT_CC_SGX;
        return 0;
    }
    if (info.vendor == TINYCVIRT_VENDOR_INTEL &&
        (info.caps & TINYCVIRT_CAP_TDX)) {
        verdict->tdx_found = 1;
        verdict->kind = TINYCVIRT_CC_TDX;
        verdict->stopped_at = TINYCVIRT_CC_TDX;
        return 0;
    }
    if (info.vendor == TINYCVIRT_VENDOR_AMD &&
        (info.caps & TINYCVIRT_CAP_SEV_SNP)) {
        verdict->sev_found = 1;
        verdict->kind = TINYCVIRT_CC_SEV;
        verdict->stopped_at = TINYCVIRT_CC_SEV;
        return 0;
    }
    verdict->kind = TINYCVIRT_CC_NONE;
    verdict->stopped_at = TINYCVIRT_CC_NONE;
    return 0;
}

const char *tinycvirt_plat_cc_name(uint32_t kind)
{
    switch (kind) {
    case TINYCVIRT_CC_SGX: return "SGX";
    case TINYCVIRT_CC_TDX: return "TDX";
    case TINYCVIRT_CC_SEV: return "SEV";
    default:               return "none";
    }
}
