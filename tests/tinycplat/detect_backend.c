/* Detection-state harness for the CI detection leg: a host
 * program (built with the host compiler, not the flat one)
 * that links the platform query translation units directly
 * and prints what the unified x86 face's selection sees on
 * the machine it runs on.  The workflow compares the printed
 * selection against the runner's own /proc/cpuinfo vendor
 * and flags - Intel with VMX must select the VMX backend,
 * AMD with SVM and nested paging must select SVM, a machine
 * with neither must be refused by name (a negative probe).
 */
#include <stdio.h>
#include "tinycvirt.h"
#include "tinycvirt-plat.h"

int main(void)
{
    struct tinycvirt_plat_info info;
    int rc = tinycvirt_plat_query(&info);
    int be;

    if (rc != 0) {
        printf("detect: plat_query failed rc=%d\n", rc);
        return 1;
    }
    be = tinycvirt_x86_backend_probe();
    printf("detect: vendor=%d caps=0x%x backend_probe=%d\n",
           (int)info.vendor, info.caps, be);
    return 0;
}
