/* display.c - acceptance payload for the display basics
 * surface (tinycplat-display.h).
 *
 * One bare program per architecture, written purely against
 * the C surface.  It finds qemu's standard VGA (1234:1111) on
 * the PCIe bus, then deliberately interleaves the layers:
 *
 *   layer 1 only: attach by hand, program a 320x200x32 mode
 *   register by register, draw two pixels and read them back;
 *
 *   layer 2: open() at 640x480 (the attach is kept, the mode
 *   is re-established because it differs), draw the test
 *   pattern with the geometry primitives, scroll it up by 16
 *   rows and print two text lines with the built-in font;
 *
 *   layer 1 again: read the pattern back pixel by pixel
 *   through get_pixel and assert every expected colour.
 *
 * The harness then takes a qemu screendump of the result and
 * asserts the same pixels on the captured frame - the
 * payload's own readback proves the writes landed in the
 * framebuffer, the screendump proves the device scans them
 * out.
 *
 * On success the payload prints DISP-DRAWN and spins (the
 * harness quits qemu after the screendump).  Failing steps
 * print DISP-FAIL with a code and return it:
 *   10 page tables (x86)  11 console     12 pci bring-up
 *   13 scan               14 vga missing 15 attach
 *   16 layer-1 mode       17 open        18 pattern readback
 */

#include "tinycplat.h"
#include "tinycplat-pci.h"
#include "tinycplat-display.h"

#define COL_BG     0x00102040u  /* dark blue */
#define COL_RED    0x00FF0000u
#define COL_GREEN  0x0000FF00u
#define COL_YELLOW 0x00FFFF00u
#define COL_MAGENTA 0x00FF00FFu
#define COL_WHITE  0x00FFFFFFu
#define COL_CYAN   0x0000FFFFu

int __disp_rc;

static void die(int code, const char *what)
{
    tinycplat_puts("DISP-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts(" ");
    tinycplat_puts(what);
    tinycplat_puts("\n");
    __disp_rc = code;
}

static void out_s(const char *s) { tinycplat_puts(s); }
static void out_h(uint64_t v) { tinycplat_print_hex(v); }
static void out_d(long v) { tinycplat_print_dec(v); }
static void out_nl(void) { tinycplat_puts("\n"); }

/* ---------------------------------------------------------------- */
/* x86: same page-table extension as the PCIe payload - the boot   */
/* stub identity-maps 0..8 MiB; the BAR window lives higher.       */
/* ---------------------------------------------------------------- */
#if defined(TINYCPLAT_ARCH_X86_64)
static uint64_t pd_extra[2][512] __attribute__((aligned(4096)));

static int map_full_4g(void)
{
    uint64_t cr3 = tinycplat_read_cr3() & ~0xFFFul;
    uint64_t *pml4 = (uint64_t *)(unsigned long)cr3;
    uint64_t *pdpt, *pd;
    int i, g;
    if (!pml4[0])
        return -1;
    pdpt = (uint64_t *)(unsigned long)(pml4[0] & ~0xFFFul);
    for (g = 0; g < 4; g++) {
        if (pdpt[g]) {
            pd = (uint64_t *)(unsigned long)(pdpt[g] & ~0xFFFul);
        } else {
            if (g == 0 || g > 2)
                return -1;
            pd = pd_extra[g - 1];
            for (i = 0; i < 512; i++)
                pd[i] = 0;
            pdpt[g] = (uint64_t)(unsigned long)pd | 3;
        }
        for (i = 0; i < 512; i++) {
            uint64_t want = ((uint64_t)g << 30) +
                            ((uint64_t)i << 21) | 0x83;
            if (!pd[i])
                pd[i] = want;
        }
    }
    tinycplat_tlb_flush_all();
    return 0;
}
#endif

/* one expected pixel of the final pattern */
static int expect(unsigned x, unsigned y, uint32_t rgb, const char *what)
{
    uint32_t got = tinycplat_disp_get_pixel(x, y);
    if (got != rgb) {
        out_s("DISP-PIX-BAD ");
        out_s(what);
        out_s(" at ");
        out_d(x); out_s(","); out_d(y);
        out_s(" want="); out_h(rgb);
        out_s(" got="); out_h(got);
        out_nl();
        return -1;
    }
    return 0;
}

int main(void)
{
    struct tinycplat_pci_dev *vga;
    int n, i, rc;

    if (tinycplat_console_bringup(0) != 0)
        return 11;
    out_s("DISP-TEST\n");

#if defined(TINYCPLAT_ARCH_X86_64)
    if (map_full_4g() != 0) {
        die(10, "page tables");
        return __disp_rc;
    }
#endif

    /* PCIe host up (the display layer builds on it) */
    {
        struct tinycplat_pci_options opts;
        for (i = 0; i < (int)sizeof(opts); i++)
            ((uint8_t *)&opts)[i] = 0;
#if defined(TINYCPLAT_ARCH_X86_64)
        opts.parse_acpi = 1;
#endif
        if (tinycplat_pci_bringup(&opts) != 0) {
            die(12, "pci bringup");
            return __disp_rc;
        }
    }
    n = tinycplat_pci_scan();
    if (n <= 0) {
        die(13, "scan");
        return __disp_rc;
    }
    out_s("DISP-SCAN devices="); out_d(n); out_nl();

    vga = tinycplat_pci_find(0x1234, 0x1111, 0);
    if (!vga)
        vga = tinycplat_pci_find_class(0x03, 0);
    if (!vga) {
        die(14, "vga not found");
        return __disp_rc;
    }
    out_s("DISP-DEV ");
    out_d(vga->bus); out_s(":"); out_d(vga->dev); out_s(".");
    out_d(vga->fn);
    out_s(" bar0="); out_h(vga->bar_base[0]);
    out_s(" bar2="); out_h(vga->bar_base[2]);
    out_nl();

    /* ------------------------------------------------------ */
    /* layer 1 only: attach, hand-programmed 320x200 mode,    */
    /* pixel write + readback                                  */
    /* ------------------------------------------------------ */
    rc = tinycplat_disp_attach(vga);
    if (rc != 0) {
        die(15, "attach");
        out_s("rc="); out_d(rc); out_nl();
        return __disp_rc;
    }
    out_s("DISP-ID ");
    out_h(tinycplat_disp_vbe_id());
    out_s(" fb_bar="); out_d(tinycplat_disp_state.fb_bar);
    out_s(" mmio_bar="); out_d(tinycplat_disp_state.mmio_bar);
    out_nl();

    tinycplat_disp_mode_off();
    tinycplat_disp_set_xres(320);
    tinycplat_disp_set_yres(200);
    tinycplat_disp_set_bpp(32);
    tinycplat_disp_set_virt_width(320);
    tinycplat_disp_set_virt_height(200);
    tinycplat_disp_set_offset(0, 0);
    tinycplat_disp_mode_on(TINYCPLAT_VBE_LFB);
    tinycplat_disp_sync_mode();
    if (tinycplat_disp_state.width != 320 ||
        tinycplat_disp_state.height != 200 ||
        tinycplat_disp_state.fmt != TINYCPLAT_DISP_FMT_XRGB8888 ||
        tinycplat_disp_state.stride != 320 * 4) {
        die(16, "layer-1 mode readback");
        out_s("w="); out_d(tinycplat_disp_state.width);
        out_s(" h="); out_d(tinycplat_disp_state.height);
        out_s(" fmt="); out_d(tinycplat_disp_state.fmt);
        out_s(" stride="); out_d(tinycplat_disp_state.stride);
        out_nl();
        return __disp_rc;
    }
    tinycplat_disp_put_pixel(0, 0, COL_RED);
    tinycplat_disp_put_pixel(319, 199, COL_WHITE);
    if (tinycplat_disp_get_pixel(0, 0) != COL_RED ||
        tinycplat_disp_get_pixel(319, 199) != COL_WHITE) {
        die(16, "layer-1 pixel readback");
        return __disp_rc;
    }
    out_s("DISP-L1-OK 320 200\n");

    /* ------------------------------------------------------ */
    /* layer 2: open at 640x480 on the same attach, draw the  */
    /* pattern, scroll, print text                             */
    /* ------------------------------------------------------ */
    {
        struct tinycplat_disp_options opts;
        for (i = 0; i < (int)sizeof(opts); i++)
            ((uint8_t *)&opts)[i] = 0;
        opts.width = 640;
        opts.height = 480;
        opts.bg = COL_BG;
        rc = tinycplat_disp_open(&opts);
        if (rc != 0) {
            die(17, "open");
            out_s("rc="); out_d(rc); out_nl();
            return __disp_rc;
        }
    }
    if (tinycplat_disp_state.width != 640 ||
        tinycplat_disp_state.height != 480 ||
        tinycplat_disp_vbe_read(TINYCPLAT_VBE_XRES) != 640) {
        die(17, "open mode readback");
        return __disp_rc;
    }
    out_s("DISP-OPEN 640 480 stride=");
    out_d(tinycplat_disp_state.stride);
    out_nl();

    /* corner squares 32x32, a centre square, one lone pixel */
    tinycplat_disp_fill_rect(0, 0, 32, 32, COL_RED);
    tinycplat_disp_fill_rect(640 - 32, 0, 32, 32, COL_GREEN);
    tinycplat_disp_fill_rect(0, 480 - 32, 32, 32, COL_YELLOW);
    tinycplat_disp_fill_rect(640 - 32, 480 - 32, 32, 32, COL_MAGENTA);
    tinycplat_disp_fill_rect(320 - 8, 240 - 8, 16, 16, COL_WHITE);
    tinycplat_disp_put_pixel(100, 100, COL_CYAN);

    /* scroll everything up by one text row */
    tinycplat_disp_scroll_up(16, COL_BG);

    /* text at cell (2, 10): clear of every pattern assertion */
    tinycplat_disp_text_color(COL_WHITE, COL_BG);
    tinycplat_disp_goto(2, 10);
    tinycplat_disp_write("TINYC DISPLAY 145\nFLAT + BOCHS VBE\n");

    /* ------------------------------------------------------ */
    /* layer 1 again: read the final pattern back              */
    /* ------------------------------------------------------ */
    rc = 0;
    /* corner squares after the 16-row scroll */
    rc |= expect(16, 8, COL_RED, "tl");
    rc |= expect(640 - 17, 8, COL_GREEN, "tr");
    rc |= expect(16, 480 - 24, COL_YELLOW, "bl");
    rc |= expect(640 - 17, 480 - 24, COL_MAGENTA, "br");
    /* centre square moved up by the scroll */
    rc |= expect(320, 240 - 16, COL_WHITE, "centre-moved");
    rc |= expect(320, 240, COL_BG, "centre-vacated");
    /* the lone pixel moved too */
    rc |= expect(100, 100 - 16, COL_CYAN, "pixel-moved");
    /* untouched background and the vacated bottom band */
    rc |= expect(320, 100, COL_BG, "background");
    rc |= expect(16, 480 - 8, COL_BG, "bottom-band");
    /* text: white glyph pixels inside the first line's box */
    {
        unsigned x, y, white = 0;
        for (y = 160; y < 176; y++)
            for (x = 16; x < 16 + 136; x++)
                if (tinycplat_disp_get_pixel(x, y) == COL_WHITE)
                    white++;
        out_s("DISP-TEXT-WHITE ");
        out_d(white);
        out_nl();
        if (white < 40 || white > 1500)
            rc = -1;
    }
    if (rc != 0) {
        die(18, "pattern readback");
        return __disp_rc;
    }
    out_s("DISP-SELFTEST-OK\n");

    out_s("DISP-DRAWN 640 480\n");
    for (;;)
        tinycplat_cpu_relax();
    return 0;
}
