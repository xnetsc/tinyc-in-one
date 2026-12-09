/* cchost.c - the round-170 detection leg on the machine
 * itself (hosted build, run by run_cc_easy.sh): this host
 * is an AMD CPU without SEV-SNP, so the convenience
 * detection must conclude, in the settled order: no SGX
 * and no TDX (Intel's), no SEV-SNP (not advertised) -
 * technology NONE, reason NO_CPU_CAP, with the capability
 * mask as the evidence.  Prints the conclusion and
 * CCHOST-OK when it matches. */
#include <stdio.h>
#include <string.h>

#include "tinycplat-cc.h"

int main(void)
{
    struct tinycplat_cc_status st;
    int rc = tinycplat_cc_detect(&st);

    if (rc != 0) {
        printf("CCHOST-FAIL detect rc=%d\n", rc);
        return 1;
    }
    printf("tech=%s can_run=%u can_measure=%u host_events=%u "
           "boundary=%u stack=%u reason=%d (%s) evidence=0x%llx\n",
           tinycplat_cc_tech_name(st.tech), st.can_run,
           st.can_measure, st.host_events, st.boundary_intercept,
           st.stack, st.reason, st.reason_text,
           (unsigned long long)st.evidence);
    if (st.tech != TINYCPLAT_CC_NONE ||
        st.reason != TINYCPLAT_CC_REASON_NO_CPU_CAP ||
        st.can_run != 0 ||
        st.stack != TINYCPLAT_CC_STACK_ABSENT) {
        printf("CCHOST-FAIL conclusion mismatch\n");
        return 1;
    }
    printf("CCHOST-OK\n");
    return 0;
}
