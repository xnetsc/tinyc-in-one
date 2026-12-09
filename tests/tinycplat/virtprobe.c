/* The backend selection as data, against one pinned CPU
 * model per build: EXPECT_SVM for the suite's model pinned
 * +npt (AuthenticAMD advertising SVM, nested paging and
 * ASIDs - the selection must be the SVM backend),
 * EXPECT_NODEV for the same model with SVM removed (the
 * selection must refuse by name, not fall through to the
 * other vendor's backend).  The Intel-named
 * states run on the CI runners themselves (see
 * tests/tinycplat/run_svm_launch.sh's detection leg) and in
 * virtx86, whose model is pinned to an Intel vendor string.
 * Prints VPROBE-OK and returns 0 when the selection matches
 * the expectation this build was given.
 */
#include "tinycvirt.h"
#include "tinycvirt-plat.h"

int main(void)
{
    struct tinycvirt_plat_info info;
    int be;

    tinycplat_console_bringup(0);
    if (tinycvirt_plat_query(&info) != 0)
        return 11;
    be = tinycvirt_x86_backend_probe();
#if defined(EXPECT_SVM)
    if (info.vendor != TINYCVIRT_VENDOR_AMD)
        return 12;
    if (!(info.caps & TINYCVIRT_CAP_SVM))
        return 13;
    if (be != TINYCVIRT_X86_BACKEND_SVM)
        return 14;
#elif defined(EXPECT_NODEV)
    if (info.vendor != TINYCVIRT_VENDOR_AMD)
        return 12;
    if (info.caps & TINYCVIRT_CAP_SVM)
        return 13;
    if (be != TINYCVIRT_E_NODEV)
        return 14;
#else
#error "virtprobe needs EXPECT_SVM or EXPECT_NODEV"
#endif
    tinycplat_puts("VPROBE-OK\n");
    return 0;
}
