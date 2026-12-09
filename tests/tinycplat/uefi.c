/* UEFI-variant acceptance payload (round 148): a flat C
 * program entered by the UEFI stub after ExitBootServices.
 *
 * Asserts, in order:
 *   - the machine state matches the entry contract, read back
 *     through layer 1 exactly the way probe.c does behind the
 *     BIOS / -kernel stubs (long mode on x86_64, EL1 on
 *     aarch64);
 *   - the image was loaded in place and the start shim did
 *     its half: a .data canary holds its initial value and a
 *     .bss array is zero;
 *   - the handoff is there and is the UEFI variant's: the
 *     memory map reads back through the platform library's
 *     access functions with a plausible usable total, and the
 *     ACPI RSDP the stub recorded points at a real RSDP (the
 *     "RSD PTR " signature);
 *   - the GOP framebuffer the stub recorded is writable
 *     through the handoff fields alone: a red block and a
 *     white block are written and read back.  The harness
 *     then proves the device scans them out (screendump).
 *
 * On success it prints UEFI-OK and spins, so the harness can
 * take the screendump; on failure it prints UEFI-FAIL <code>
 * and returns the code through the stub's exit path. */
#include "tinycplat.h"
#include "tinycvirt-svc.h"

static uint32_t data_canary = 0x14814814;
static uint32_t bss_probe[4];

static int fail(int code)
{
    tinycplat_puts("UEFI-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

static uint32_t compose(uint32_t fmt, uint32_t r, uint32_t g, uint32_t b)
{
    if (fmt == TINYCPLAT_FB_RGBX8888)
        return r | (g << 8) | (b << 16) | 0xff000000u;
    return b | (g << 8) | (r << 16) | 0xff000000u; /* BGRX8888 */
}

int main(void)
{
    const struct tinycplat_bootinfo *bi;
    const struct tinycplat_boot_mem *mm;
    uint64_t n = 0, ram;

    tinycplat_console_bringup(0);

#if defined(TINYCPLAT_ARCH_X86_64)
    {
        uint64_t efer = tinycplat_rdmsr(0xC0000080);
        uint64_t cr0 = tinycplat_read_cr0();
        uint64_t cr4 = tinycplat_read_cr4();
        tinycplat_puts("UEFI-MODE efer=");
        tinycplat_print_hex(efer);
        tinycplat_puts(" cr0=");
        tinycplat_print_hex(cr0);
        tinycplat_puts(" cr4=");
        tinycplat_print_hex(cr4);
        tinycplat_puts("\n");
        if (!(efer & (1ull << 10))) return fail(11); /* LMA */
        if (!(cr0 & (1ull << 31)))  return fail(12); /* PG */
        if (!(cr4 & (1ull << 5)))   return fail(13); /* PAE */
    }
#elif defined(TINYCPLAT_ARCH_AARCH64)
    {
        uint64_t el = tinycplat_current_el();
        tinycplat_puts("UEFI-MODE el=");
        tinycplat_print_hex(el);
        tinycplat_puts("\n");
        if (el != 4) return fail(11);                /* EL1 */
    }
#endif

    if (data_canary != 0x14814814)
        return fail(21);        /* image not loaded in place */
    if (bss_probe[0] || bss_probe[1] || bss_probe[2] || bss_probe[3])
        return fail(22);        /* shim did not clear .bss */

    bi = tinycplat_bootinfo();
    if (!bi)
        return fail(23);        /* no handoff arrived */
    if (bi->variant != TINYCPLAT_BOOT_UEFI)
        return fail(24);
    if (bi->image_base == 0 || bi->image_size == 0)
        return fail(25);

    /* the service image fields: the harness places a
     * svcimg.bin beside the payload, so the stub must have
     * loaded it and described it - address nonzero, size the
     * file's, and the image header's magic at that address */
    if (bi->svc_image_base == 0 || bi->svc_image_size == 0)
        return fail(31);
    {
        const uint32_t *magic =
            (const uint32_t *)(uintptr_t)bi->svc_image_base;
        if (*magic != TINYCVIRT_SVC_IMAGE_MAGIC)
            return fail(32);
    }
    tinycplat_puts("UEFI-SVCIMG base=");
    tinycplat_print_hex(bi->svc_image_base);
    tinycplat_puts(" size=");
    tinycplat_print_dec((long)bi->svc_image_size);
    tinycplat_puts("\n");

    mm = tinycplat_boot_memmap(&n);
    if (!mm || n == 0)
        return fail(26);
    ram = tinycplat_boot_ram_bytes();
    tinycplat_puts("UEFI-BOOT memmap=");
    tinycplat_print_dec((long)n);
    tinycplat_puts(" ram=");
    tinycplat_print_hex(ram);
    tinycplat_puts(" rsdp=");
    tinycplat_print_hex(bi->acpi_rsdp);
    tinycplat_puts("\n");
    if (ram < 16ull * 1024 * 1024)
        return fail(27);
    if (bi->flags & TINYCPLAT_BOOT_F_ACPI) {
        static const char want[8] =
            { 'R', 'S', 'D', ' ', 'P', 'T', 'R', ' ' };
        const char *sig = (const char *)(uintptr_t)bi->acpi_rsdp;
        int i;
        for (i = 0; i < 8; i++)
            if (sig[i] != want[i])
                return fail(28);    /* RSDP does not point at one */
    }

    tinycplat_puts("UEFI-FBSTAT base=0x");
    tinycplat_print_hex(bi->fb_base);
    tinycplat_puts(" w=");
    tinycplat_print_dec(bi->fb_width);
    tinycplat_puts(" h=");
    tinycplat_print_dec(bi->fb_height);
    tinycplat_puts(" fmt=");
    tinycplat_print_dec(bi->fb_format);
    tinycplat_puts(" flags=0x");
    tinycplat_print_hex(bi->flags);
    tinycplat_puts("\n");
    if (!(bi->flags & TINYCPLAT_BOOT_F_FB))
        return fail(29);
    if (bi->fb_format != TINYCPLAT_FB_RGBX8888
        && bi->fb_format != TINYCPLAT_FB_BGRX8888)
        return fail(30);        /* bitmask / blt-only: named, not faked */
    tinycplat_puts("UEFI-FB w=");
    tinycplat_print_dec((long)bi->fb_width);
    tinycplat_puts(" h=");
    tinycplat_print_dec((long)bi->fb_height);
    tinycplat_puts(" pitch=");
    tinycplat_print_dec((long)bi->fb_pitch);
    tinycplat_puts(" fmt=");
    tinycplat_print_dec((long)bi->fb_format);
    tinycplat_puts("\n");
    {
        volatile uint8_t *fb = (volatile uint8_t *)(uintptr_t)bi->fb_base;
        uint32_t red = compose(bi->fb_format, 255, 0, 0);
        uint32_t white = compose(bi->fb_format, 255, 255, 255);
        uint32_t x, y, cx = bi->fb_width / 2, cy = bi->fb_height / 2;
        for (y = 16; y < 48; y++)
            for (x = 16; x < 48; x++)
                *(volatile uint32_t *)(fb + y * bi->fb_pitch + x * 4)
                    = red;
        for (y = cy - 8; y < cy + 8; y++)
            for (x = cx - 8; x < cx + 8; x++)
                *(volatile uint32_t *)(fb + y * bi->fb_pitch + x * 4)
                    = white;
        /* readback: the writes landed in the framebuffer */
        if (*(volatile uint32_t *)(fb + 20 * bi->fb_pitch + 20 * 4)
                != red)
            return fail(31);
        if (*(volatile uint32_t *)(fb + cy * bi->fb_pitch + cx * 4)
                != white)
            return fail(32);
    }

    tinycplat_puts("UEFI-OK\n");
    for (;;)
        tinycplat_cpu_halt();   /* the harness dumps the frame, then quits */
    return 0;
}
