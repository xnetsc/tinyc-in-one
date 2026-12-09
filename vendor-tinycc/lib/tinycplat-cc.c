/* tinycplat-cc.c - the architecture-neutral part of the
 * confidential-computing convenience face (tinycplat-cc.h):
 * the names of the technologies and the plain words for the
 * reason codes.  The detection and loading themselves are
 * per-CPU, in tinycplat-cc-<arch>.c; the interface is one. */

#include "tinycplat-cc.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


const char *tinycplat_cc_tech_name(uint32_t tech)
{
    switch (tech) {
    case TINYCPLAT_CC_SGX: return "SGX";
    case TINYCPLAT_CC_TDX: return "TDX";
    case TINYCPLAT_CC_SEV: return "SEV-SNP";
    case TINYCPLAT_CC_CCA: return "CCA";
    case TINYCPLAT_CC_TZ:  return "TrustZone";
    default:               return "none";
    }
}

const char *tinycplat_cc_reason_text(int32_t reason)
{
    switch (reason) {
    case TINYCPLAT_CC_REASON_OK:
        return "no limitation";
    case TINYCPLAT_CC_REASON_NO_TECH:
        return "this machine has no confidential-computing "
               "capability";
    case TINYCPLAT_CC_REASON_WRONG_VENDOR:
        return "the CPU is the other vendor's; this "
               "technology is not theirs";
    case TINYCPLAT_CC_REASON_NO_CPU_CAP:
        return "the CPU does not advertise the capability";
    case TINYCPLAT_CC_REASON_NO_STACK:
        return "the CPU could do it, but no manager stack "
               "is in position";
    case TINYCPLAT_CC_REASON_STACK_REFUSED:
        return "a manager stack answered, but refused the "
               "probe";
    case TINYCPLAT_CC_REASON_NO_MEASURE:
        return "it runs, but this face has no image "
               "measurement for it";
    case TINYCPLAT_CC_REASON_SERVICE_SIDE:
        return "execution lives on the service-Linux side; "
               "this program manages, it does not execute";
    case TINYCPLAT_CC_REASON_PENDING_HW:
        return "the face exists; the in-position run on "
               "real hardware is still outstanding";
    default:
        return "unknown reason";
    }
}
