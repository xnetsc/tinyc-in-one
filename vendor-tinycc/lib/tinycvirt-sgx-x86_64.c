/* tinycvirt-sgx-x86_64.c - SGX presentation for the x86_64
 * virtualization face: the CPUID probe and the EPC leaf
 * decoding are real; the guest binding validates and reports
 * the environment honestly (see tinycvirt-sgx.h for the
 * evidence level of this surface). */
#include "tinycvirt-sgx.h"

int tinycvirt_x86_sgx_decode_epc_leaf(unsigned eax, unsigned ebx,
                                      unsigned ecx, unsigned edx,
                                      struct tinycvirt_sgx_epc_section *out)
{
    if (!out)
        return TINYCVIRT_E_INVAL;
    if ((eax & 0xfu) != TINYCVIRT_SGX_EPC_LEAF_TYPE)
        return TINYCVIRT_E_INVAL;
    out->base = ((unsigned long)(ebx & 0xfffffu) << 32)
              | ((unsigned long)(eax & 0xfffff000u));
    out->size = ((unsigned long)(edx & 0xfffffu) << 32)
              | ((unsigned long)(ecx & 0xfffff000u));
    return 0;
}

#if defined(__x86_64__)
static void sgx_cpuid(unsigned leaf, unsigned subleaf,
                      unsigned *a, unsigned *b, unsigned *c, unsigned *d)
{
    __asm__ volatile("cpuid"
                     : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                     : "a"(leaf), "c"(subleaf));
}
#endif

int tinycvirt_x86_sgx_probe(struct tinycvirt_sgx_caps *caps)
{
#if defined(__x86_64__)
    struct tinycvirt_plat_info plat;
    unsigned a, b, c, d;
    int i;

    if (!caps)
        return TINYCVIRT_E_INVAL;
    for (i = 0; i < (int)sizeof(*caps); i++)
        ((unsigned char *)caps)[i] = 0;

    /* Vendor first (tinycvirt-plat.h): SGX is Intel's, and
     * the refusal names that - TINYCVIRT_E_VENDOR - apart
     * from an Intel machine that merely lacks SGX. */
    tinycvirt_plat_query(&plat);
    if (plat.vendor != TINYCVIRT_VENDOR_INTEL)
        return TINYCVIRT_E_VENDOR;

    sgx_cpuid(0, 0, &a, &b, &c, &d);
    if (a < 0x12u)
        return TINYCVIRT_E_NODEV;
    sgx_cpuid(7, 0, &a, &b, &c, &d);
    caps->sgx_present = !!(b & TINYCVIRT_SGX_CPUID7_EBX_SGX);
    caps->sgx_lc = !!(c & TINYCVIRT_SGX_CPUID7_ECX_SGX_LC);
    if (!caps->sgx_present)
        return TINYCVIRT_E_NODEV;

    sgx_cpuid(0x12, 0, &a, &b, &c, &d);
    caps->features = a;
    caps->misc_lo = b;
    sgx_cpuid(0x12, 1, &a, &b, &c, &d);
    caps->attrs_lo = ((unsigned long)b << 32) | a;
    caps->attrs_hi = ((unsigned long)d << 32) | c;
    for (i = 0; i < TINYCVIRT_SGX_MAX_EPC_SECTIONS; i++) {
        struct tinycvirt_sgx_epc_section s;
        sgx_cpuid(0x12, 2 + i, &a, &b, &c, &d);
        if (tinycvirt_x86_sgx_decode_epc_leaf(a, b, c, d, &s) != 0)
            break;
        caps->sections[caps->n_sections++] = s;
    }
    return 0;
#else
    (void)caps;
    return TINYCVIRT_E_NODEV;
#endif
}

/* The binding surface: argument and environment validation
 * is real; the EPT wiring and the ENCLS emulation behind the
 * forward land with the VT-x true-run environment (the same
 * missing environment the whole x86 face names), and until
 * then a present-hardware bind reports TINYCVIRT_E_STATE
 * rather than pretending a guest was given an EPC. */
struct tinycvirt_sgx_vm {
    struct tinycvirt_vm *vm;
    unsigned long guest_base;
    unsigned long size;
};

int tinycvirt_x86_sgx_vm_bind(struct tinycvirt_vm *vm,
                              const struct tinycvirt_sgx_caps *caps,
                              int host_section,
                              unsigned long guest_base,
                              unsigned long size,
                              struct tinycvirt_sgx_vm **out)
{
    if (!vm || !caps || !out)
        return TINYCVIRT_E_INVAL;
#if defined(__x86_64__)
    {
        /* Caps can be caller-assembled; the vendor refusal
         * is checked here too, not only in the probe. */
        struct tinycvirt_plat_info plat;
        tinycvirt_plat_query(&plat);
        if (plat.vendor != TINYCVIRT_VENDOR_INTEL)
            return TINYCVIRT_E_VENDOR;
    }
#endif
    if (!caps->sgx_present)
        return TINYCVIRT_E_NODEV;
    if (host_section < 0 || host_section >= caps->n_sections)
        return TINYCVIRT_E_INVAL;
    if ((guest_base & 0xffful) || (size & 0xffful) || size == 0
        || size > caps->sections[host_section].size)
        return TINYCVIRT_E_INVAL;
    return TINYCVIRT_E_STATE;   /* named above: no VT-x run
                                   environment yet */
}

int tinycvirt_x86_sgx_vm_unbind(struct tinycvirt_sgx_vm *sgx_vm)
{
    (void)sgx_vm;
    return TINYCVIRT_E_STATE;
}

enum tinycvirt_exit_decision
tinycvirt_x86_sgx_encls_forward(struct tinycvirt_vm *vm,
                                struct tinycvirt_exit *exit)
{
    (void)vm; (void)exit;
    return TINYCVIRT_EXIT_TERMINATE;
}

int tinycvirt_x86_sgx_present(struct tinycvirt_vm *vm,
                              const struct tinycvirt_sgx_options *opts,
                              struct tinycvirt_sgx_vm **out)
{
    struct tinycvirt_sgx_caps caps;
    int rc, i, best = -1;

    if (!vm || !out)
        return TINYCVIRT_E_INVAL;
    rc = tinycvirt_x86_sgx_probe(&caps);
    if (rc != 0)
        return rc;
    for (i = 0; i < caps.n_sections; i++)
        if (best < 0 || caps.sections[i].size > caps.sections[best].size)
            best = i;
    if (best < 0)
        return TINYCVIRT_E_NODEV;
    return tinycvirt_x86_sgx_vm_bind(
        vm, &caps, best,
        opts ? opts->guest_base : 0,
        (opts && opts->size) ? opts->size : caps.sections[best].size,
        out);
}
