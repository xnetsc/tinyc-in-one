/* riscv64 SBI surface test: the payload runs under
 * OpenSBI (qemu -bios default, which hands over in HS mode)
 * and exercises the library's SBI call surface - the
 * transport CoVE rides.  The base extension must answer,
 * probing the base extension itself must report present, an
 * unimplemented extension id must come back
 * SBI_ERR_NOT_SUPPORTED, and the run ends with the SRST
 * system-reset extension shutting the machine down (qemu
 * exits 0).  Prints VIRTSBI-OK before the shutdown.
 */
#include "tinycvirt.h"

int main(void)
{
    long v;

    tinycplat_console_bringup(0);

    v = tinycvirt_rv_sbi_spec_version();
    if (v <= 0)
        return 11;                  /* an error, or version 0 */
    v = tinycvirt_rv_sbi_probe_extension(TINYCVIRT_RV_SBI_BASE);
    if (v != 1)
        return 12;
    if (tinycvirt_rv_sbi_call(0x7FFFFFFFul, 0, 0, 0, 0, 0, 0, 0)
            .error != -2)
        return 13;                  /* SBI_ERR_NOT_SUPPORTED */

    tinycplat_puts("VIRTSBI-OK\n");
    tinycvirt_rv_sbi_call(TINYCVIRT_RV_SBI_SRST, 0, 0, 0, 0, 0, 0, 0);
    return 14;                      /* shutdown does not return */
}
