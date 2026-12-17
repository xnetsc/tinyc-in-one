/* marker.c - a bootable identity token: a UEFI
 * application that writes its marker (-DMARKER) to the
 * serial line and shuts the machine down.  The suite
 * builds it four times - the two "Linux" loaders, the
 * rescue loader and the deployed unit - and a boot
 * leg's verdict is which marker the firmware's choice
 * printed. */
#include "efi_min.h"

#ifndef MARKER
#define MARKER "MARKER"
#endif

EFI_STATUS efi_main(EFI_HANDLE image,
                    EFI_SYSTEM_TABLE *st)
{
    (void)image;
    serial_puts(MARKER "\r\n");
    st->RuntimeServices->ResetSystem(2, 0, 0, 0);
    return 0;
}
