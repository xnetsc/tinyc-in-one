/* ccprobe.c - the round-170 x86 detection leg, against one
 * pinned CPU model per build: CCPROBE_AMD for an AMD model
 * without SEV-SNP (qemu64,-svm: no SVM, hence no SNP), and
 * CCPROBE_INTEL for an Intel-vendor model (no SGX under
 * TCG, no TDX).  In both cases the convenience detection
 * must reach the named conclusion - no technology, the CPU
 * does not advertise the capability - by walking the
 * settled order (SGX, then TDX, then SEV) and finding each
 * slot empty, not by falling through to another vendor's
 * technology.  Prints CCPROBE-OK and returns 0 when the
 * conclusion matches the expectation this build was given.
 */
#include "tinycplat.h"
#include "tinycplat-cc.h"

int main(void)
{
    struct tinycplat_cc_status st;
    int rc;

    tinycplat_console_bringup(0);
    rc = tinycplat_cc_detect(&st);
    if (rc != 0)
        return 11;
    tinycplat_puts("CCPROBE tech=");
    tinycplat_print_hex(st.tech);
    tinycplat_puts(" reason=");
    tinycplat_print_hex((uint64_t)st.reason);
    tinycplat_puts(" evidence=");
    tinycplat_print_hex(st.evidence);
    tinycplat_puts("\n");
    if (st.tech != TINYCPLAT_CC_NONE)
        return 12;
    if (st.can_run != 0 || st.can_measure != 0)
        return 13;
    if (st.stack != TINYCPLAT_CC_STACK_ABSENT)
        return 14;
    if (st.reason != TINYCPLAT_CC_REASON_NO_CPU_CAP)
        return 15;
    if (st.reason_text == 0)
        return 16;
#if defined(CCPROBE_AMD)
    if (st.evidence & ((1ull << 10) | (1ull << 12)))
        return 17; /* neither SEV nor SNP was advertised */
#elif defined(CCPROBE_INTEL)
    if (st.evidence & ((1ull << 1) | (1ull << 10)))
        return 17; /* neither SGX nor SEV was advertised */
#endif
    tinycplat_puts("CCPROBE-OK\n");
    return 0;
}
