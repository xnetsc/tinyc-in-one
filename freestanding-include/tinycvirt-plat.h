/* tinycvirt-plat.h - x86_64 platform identity and capability
 * query, shared by every vendor-specific virtualization face.
 *
 * Intel SGX and AMD SEV live on the same x86_64 target, in
 * the same platform archive, behind the same headers: the
 * target is never split by vendor.  Which vendor's facilities
 * exist is a runtime fact, established here from CPUID -
 * leaf 0's vendor string first, then the vendor's own
 * capability leaves.  Vendor faces (tinycvirt-sgx.h today,
 * an SEV face in the same archive when it lands) consult
 * this query and refuse by name on the wrong vendor or a
 * missing capability; nothing degrades silently.
 *
 * Error vocabulary extends tinycvirt.h's: TINYCVIRT_E_VENDOR
 * is the wrong-vendor refusal, distinct from
 * TINYCVIRT_E_NODEV (right vendor, capability absent).
 */
#ifndef TINYCVIRT_PLAT_H
#define TINYCVIRT_PLAT_H

#include <stdint.h>

#define TINYCVIRT_E_VENDOR  (-10) /* facility is another vendor's */

enum tinycvirt_plat_vendor {
    TINYCVIRT_VENDOR_UNKNOWN = 0,
    TINYCVIRT_VENDOR_INTEL   = 1, /* "GenuineIntel" */
    TINYCVIRT_VENDOR_AMD     = 2, /* "AuthenticAMD" */
    TINYCVIRT_VENDOR_OTHER   = 3  /* a vendor string we do not know */
};

/* Capability bits, one namespace for both vendors.  A bit is
 * only ever set from its own vendor's leaves. */
#define TINYCVIRT_CAP_VMX     (1u << 0)  /* Intel VMX: CPUID.1:ECX[5] */
#define TINYCVIRT_CAP_SGX     (1u << 1)  /* Intel SGX: CPUID.7.0:EBX[2] */
#define TINYCVIRT_CAP_SGX_LC  (1u << 2)  /* SGX launch control: CPUID.7.0:ECX[30] */
#define TINYCVIRT_CAP_SVM     (1u << 8)  /* AMD SVM: CPUID.80000001:ECX[2] */
#define TINYCVIRT_CAP_SVM_NPT (1u << 13) /* AMD nested paging + ASIDs:
                                            CPUID.8000000A:EDX[0] (NP) with
                                            EBX (ASID count) nonzero */
#define TINYCVIRT_CAP_SME     (1u << 9)  /* AMD SME: CPUID.8000001F:EAX[0] */
#define TINYCVIRT_CAP_SEV     (1u << 10) /* AMD SEV: CPUID.8000001F:EAX[1] */
#define TINYCVIRT_CAP_SEV_ES  (1u << 11) /* AMD SEV-ES: CPUID.8000001F:EAX[3] */
#define TINYCVIRT_CAP_SEV_SNP (1u << 12) /* AMD SEV-SNP: CPUID.8000001F:EAX[4] */

struct tinycvirt_plat_info {
    uint32_t vendor;        /* enum tinycvirt_plat_vendor */
    char     vendor_str[13];/* leaf-0 vendor string, NUL-terminated */
    uint32_t caps;          /* TINYCVIRT_CAP_* mask */
    uint32_t max_leaf;      /* CPUID leaf 0 EAX */
    uint32_t max_ext_leaf;  /* CPUID leaf 0x80000000 EAX */
};

/* Fill *info from CPUID.  Always succeeds on x86_64 (an
 * unrecognized vendor string is TINYCVIRT_VENDOR_OTHER, not
 * an error); returns TINYCVIRT_E_INVAL for a NULL info. */
int tinycvirt_plat_query(struct tinycvirt_plat_info *info);

#endif /* TINYCVIRT_PLAT_H */
