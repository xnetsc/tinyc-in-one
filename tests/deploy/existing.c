/* existing.c - the "existing system" payload of the UEFI
 * deployment fixture: a flat program the pre-existing
 * EFI/BOOT/BOOTX64.EFI stub loads from its own payload.bin.
 * It announces itself and spins; the harness kills qemu once
 * the marker lands.  Under the coexist policy this is what
 * must still boot afterwards; under overwrite its file is
 * what must be found renamed to PAYLOAD.BAK.
 */
#include "tinycplat.h"

int main(void)
{
    tinycplat_console_bringup(0);
    tinycplat_puts("EXISTING-OK\n");
    for (;;)
        tinycplat_cpu_halt();
    return 0;
}
