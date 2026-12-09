/* tinycplat-display.c - display basics of the platform library:
 * Bochs VBE (DISPI) mode control over the MMIO BAR of a PCI
 * display adapter plus drawing primitives on its linear
 * framebuffer, per tinycplat-display.h.  The mode set also
 * programs the legacy VGA datapath, reached in PCI I/O space
 * through the PCIe layer: the DISPI registers carry the
 * geometry, the legacy registers carry the gates that decide
 * whether the device scans anything out on a cold machine.
 *
 * The layering is the platform library's: layer 1 is one
 * function per device operation (DISPI register, attach step,
 * mode step, raw framebuffer write in the current format);
 * layer 2 (open / clear / fill / scroll / text console) is
 * built exclusively from layer 1 calls on the one shared
 * state object, keeps no shadow state and honours what the
 * user already established through layer 1.
 *
 * No libc: all copies and fills are explicit loops (the flat
 * environment's libtcc1 does not promise memmove/memset, and
 * the earlier rounds' library code follows the same rule).
 */

#include "tinycplat-display.h"

struct tinycplat_disp_state tinycplat_disp_state;

struct tinycplat_disp_state *tinycplat_disp_get_state(void)
{
    return &tinycplat_disp_state;
}

/* ------------------------------------------------------------------ */
/* Layer 1: DISPI register access                                      */
/* ------------------------------------------------------------------ */

uint16_t tinycplat_disp_vbe_read(unsigned reg)
{
    if (!(tinycplat_disp_state.flags & TINYCPLAT_DISP_F_ATTACHED) ||
        !tinycplat_disp_state.mmio)
        return 0;
    return tinycplat_mmio_read16(tinycplat_disp_state.mmio +
                                 TINYCPLAT_DISP_VBE_MMIO_OFF + reg * 2);
}

void tinycplat_disp_vbe_write(unsigned reg, uint16_t v)
{
    if (!(tinycplat_disp_state.flags & TINYCPLAT_DISP_F_ATTACHED) ||
        !tinycplat_disp_state.mmio)
        return;
    tinycplat_mmio_write16(tinycplat_disp_state.mmio +
                           TINYCPLAT_DISP_VBE_MMIO_OFF + reg * 2, v);
}

uint16_t tinycplat_disp_vbe_id(void)
{
    return tinycplat_disp_vbe_read(TINYCPLAT_VBE_ID);
}

/* ------------------------------------------------------------------ */
/* Layer 1: legacy VGA register access and the datapath program        */
/* ------------------------------------------------------------------ */

uint8_t tinycplat_disp_vga_read(unsigned port)
{
    if (!(tinycplat_disp_state.flags & TINYCPLAT_DISP_F_ATTACHED))
        return 0;
    return tinycplat_pci_pio_read8((uint16_t)port);
}

void tinycplat_disp_vga_write(unsigned port, uint8_t v)
{
    if (!(tinycplat_disp_state.flags & TINYCPLAT_DISP_F_ATTACHED))
        return;
    tinycplat_pci_pio_write8((uint16_t)port, v);
}

static void disp_seq_write(unsigned idx, uint8_t v)
{
    tinycplat_disp_vga_write(TINYCPLAT_VGA_SEQ_INDEX, (uint8_t)idx);
    tinycplat_disp_vga_write(TINYCPLAT_VGA_SEQ_DATA, v);
}

static void disp_gc_write(unsigned idx, uint8_t v)
{
    tinycplat_disp_vga_write(TINYCPLAT_VGA_GC_INDEX, (uint8_t)idx);
    tinycplat_disp_vga_write(TINYCPLAT_VGA_GC_DATA, v);
}

static void disp_crtc_write(unsigned idx, uint8_t v)
{
    tinycplat_disp_vga_write(TINYCPLAT_VGA_CRTC_INDEX, (uint8_t)idx);
    tinycplat_disp_vga_write(TINYCPLAT_VGA_CRTC_DATA, v);
}

/* One attribute-controller register: reading input status 1
 * first puts the index/data flip-flop back to "index".  The
 * index byte is written with the video-enable bit clear; the
 * datapath program sets it once at the end. */
static void disp_atc_write(unsigned idx, uint8_t v)
{
    (void)tinycplat_disp_vga_read(TINYCPLAT_VGA_STATUS1);
    tinycplat_disp_vga_write(TINYCPLAT_VGA_ATC, (uint8_t)idx);
    tinycplat_disp_vga_write(TINYCPLAT_VGA_ATC, v);
}

void tinycplat_disp_vga_datapath(void)
{
    /* miscellaneous output: colour registers, video RAM on */
    tinycplat_disp_vga_write(TINYCPLAT_VGA_MISC_WRITE, 0xE3);
    /* sequencer: reset released, screen on, all planes
     * writable, no character map, chain-4 with extended memory */
    disp_seq_write(0, 0x03);
    disp_seq_write(1, 0x01);
    disp_seq_write(2, 0x0F);
    disp_seq_write(3, 0x00);
    disp_seq_write(4, 0x0E);
    /* CRTC: unprotect the timing registers, byte addressing,
     * doubleword memory cycle, syncs enabled */
    disp_crtc_write(0x11, 0x00);
    disp_crtc_write(0x14, 0x40);
    disp_crtc_write(0x17, 0xE3);
    /* graphics controller: set/reset off, write/read mode 0,
     * graphics map at A0000 (64K), all planes don't-care,
     * full bit mask */
    disp_gc_write(0, 0x00);
    disp_gc_write(1, 0x00);
    disp_gc_write(2, 0x00);
    disp_gc_write(3, 0x00);
    disp_gc_write(4, 0x00);
    disp_gc_write(5, 0x00);
    disp_gc_write(6, 0x05);
    disp_gc_write(7, 0x0F);
    disp_gc_write(8, 0xFF);
    /* attribute controller: graphics mode, no overscan, all
     * colour planes on, no panning */
    disp_atc_write(0x10, 0x01);
    disp_atc_write(0x11, 0x00);
    disp_atc_write(0x12, 0x0F);
    disp_atc_write(0x13, 0x00);
    disp_atc_write(0x14, 0x00);
    /* video output on: an index write with the enable bit set */
    (void)tinycplat_disp_vga_read(TINYCPLAT_VGA_STATUS1);
    tinycplat_disp_vga_write(TINYCPLAT_VGA_ATC, TINYCPLAT_VGA_ATC_VIDEO);
}

/* ------------------------------------------------------------------ */
/* Layer 1: attach                                                     */
/* ------------------------------------------------------------------ */

void tinycplat_disp_set_bars(int fb_bar, int mmio_bar)
{
    tinycplat_disp_state.fb_bar = fb_bar;
    tinycplat_disp_state.mmio_bar = mmio_bar;
    tinycplat_disp_state.flags |= TINYCPLAT_DISP_F_BARS;
}

/* a BAR index is the upper half of a 64-bit pair when the
 * previous BAR is marked 64-bit in the device record */
static int bar_is_upper_half(const struct tinycplat_pci_dev *d, int i)
{
    return i > 0 && (d->bar_64_mask & (1u << (i - 1)));
}

int tinycplat_disp_attach(struct tinycplat_pci_dev *d)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    int i, fb = -1, mm = -1;
    uint64_t best = 0, smallest = 0;

    if (!d)
        return TINYCPLAT_DISP_ENODEV;

    if (s->flags & TINYCPLAT_DISP_F_BARS) {
        fb = s->fb_bar;
        mm = s->mmio_bar;
    } else {
        for (i = 0; i < 6; i++) {
            if (!d->bar_size[i] || (d->bar_raw[i] & 1))
                continue;               /* absent or IO BAR */
            if (bar_is_upper_half(d, i))
                continue;
            if (d->bar_size[i] > best) {
                best = d->bar_size[i];
                fb = i;
            }
        }
        for (i = 0; i < 6; i++) {
            if (i == fb || !d->bar_size[i] || (d->bar_raw[i] & 1))
                continue;
            if (bar_is_upper_half(d, i))
                continue;
            if (!smallest || d->bar_size[i] < smallest) {
                smallest = d->bar_size[i];
                mm = i;
            }
        }
        if (fb < 0 || mm < 0)
            return TINYCPLAT_DISP_ENOBAR;
        s->fb_bar = fb;
        s->mmio_bar = mm;
        s->flags |= TINYCPLAT_DISP_F_BARS;
    }
    if (fb < 0 || fb > 5 || mm < 0 || mm > 5)
        return TINYCPLAT_DISP_ENOBAR;
    if (!d->bar_base[fb] || !d->bar_base[mm])
        return TINYCPLAT_DISP_ENOBAR;

    s->dev = d;
    s->fb = (unsigned long)d->bar_base[fb];
    s->mmio = (unsigned long)d->bar_base[mm];
    s->flags |= TINYCPLAT_DISP_F_ATTACHED;

    if ((tinycplat_disp_vbe_id() & TINYCPLAT_VBE_ID_MASK) !=
        TINYCPLAT_VBE_ID_FAMILY) {
        s->dev = 0;
        s->fb = 0;
        s->mmio = 0;
        s->flags &= ~TINYCPLAT_DISP_F_ATTACHED;
        return TINYCPLAT_DISP_ENODEV;
    }
    /* the legacy register file lives in I/O space: the
     * function must decode I/O transactions for the datapath
     * program in mode_on to reach it (the scan enables MEM +
     * bus-master on endpoints, I/O decode it leaves off) */
    tinycplat_pci_command_bits(d, TINYCPLAT_PCI_CMD_IO, 1);
    tinycplat_disp_sync_mode();
    return 0;
}

/* ------------------------------------------------------------------ */
/* Layer 1: mode steps                                                 */
/* ------------------------------------------------------------------ */

void tinycplat_disp_mode_off(void)
{
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_ENABLE, TINYCPLAT_VBE_DISABLED);
    tinycplat_disp_state.flags &= ~TINYCPLAT_DISP_F_MODE;
    tinycplat_disp_state.fmt = TINYCPLAT_DISP_FMT_NONE;
}

void tinycplat_disp_set_xres(uint16_t v)
{
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_XRES, v);
}

void tinycplat_disp_set_yres(uint16_t v)
{
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_YRES, v);
}

void tinycplat_disp_set_bpp(uint16_t v)
{
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_BPP, v);
}

void tinycplat_disp_set_virt_width(uint16_t v)
{
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_VIRT_WIDTH, v);
}

void tinycplat_disp_set_virt_height(uint16_t v)
{
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_VIRT_HEIGHT, v);
}

void tinycplat_disp_set_offset(uint16_t x, uint16_t y)
{
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_X_OFFSET, x);
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_Y_OFFSET, y);
}

void tinycplat_disp_mode_on(uint16_t extra_bits)
{
    tinycplat_disp_vga_datapath();
    tinycplat_disp_vbe_write(TINYCPLAT_VBE_ENABLE,
                             (uint16_t)(TINYCPLAT_VBE_ENABLED | extra_bits));
    tinycplat_disp_state.flags |= TINYCPLAT_DISP_F_MODE;
}

void tinycplat_disp_sync_mode(void)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;

    if (!(s->flags & TINYCPLAT_DISP_F_ATTACHED))
        return;
    s->width = tinycplat_disp_vbe_read(TINYCPLAT_VBE_XRES);
    s->height = tinycplat_disp_vbe_read(TINYCPLAT_VBE_YRES);
    s->bpp = tinycplat_disp_vbe_read(TINYCPLAT_VBE_BPP);
    s->vwidth = tinycplat_disp_vbe_read(TINYCPLAT_VBE_VIRT_WIDTH);
    s->vheight = tinycplat_disp_vbe_read(TINYCPLAT_VBE_VIRT_HEIGHT);
    if (!s->vwidth)
        s->vwidth = s->width;
    if (!s->vheight)
        s->vheight = s->height;
    s->stride = s->vwidth * ((s->bpp + 7) / 8);
    switch (s->bpp) {
    case 32: s->fmt = TINYCPLAT_DISP_FMT_XRGB8888; break;
    case 24: s->fmt = TINYCPLAT_DISP_FMT_RGB888;   break;
    case 16: s->fmt = TINYCPLAT_DISP_FMT_RGB565;   break;
    default: s->fmt = TINYCPLAT_DISP_FMT_NONE;     break;
    }
    if (tinycplat_disp_vbe_read(TINYCPLAT_VBE_ENABLE) &
        TINYCPLAT_VBE_ENABLED)
        s->flags |= TINYCPLAT_DISP_F_MODE;
    else
        s->flags &= ~TINYCPLAT_DISP_F_MODE;
}

/* ------------------------------------------------------------------ */
/* Layer 1: colour packing and the raw surface                         */
/* ------------------------------------------------------------------ */

uint32_t tinycplat_disp_pack(uint32_t rgb)
{
    switch (tinycplat_disp_state.fmt) {
    case TINYCPLAT_DISP_FMT_RGB565: {
        uint32_t r = (rgb >> 19) & 0x1F;
        uint32_t g = (rgb >> 10) & 0x3F;
        uint32_t b = (rgb >> 3) & 0x1F;
        return (r << 11) | (g << 5) | b;
    }
    default:
        return rgb & 0x00FFFFFFu;
    }
}

uint32_t tinycplat_disp_unpack(uint32_t v)
{
    switch (tinycplat_disp_state.fmt) {
    case TINYCPLAT_DISP_FMT_RGB565: {
        uint32_t r = (v >> 11) & 0x1F;
        uint32_t g = (v >> 5) & 0x3F;
        uint32_t b = v & 0x1F;
        return (((r << 3) | (r >> 2)) << 16) |
               (((g << 2) | (g >> 4)) << 8) |
               ((b << 3) | (b >> 2));
    }
    default:
        return v & 0x00FFFFFFu;
    }
}

unsigned long tinycplat_disp_fb_addr(unsigned x, unsigned y)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;

    if (!(s->flags & TINYCPLAT_DISP_F_MODE) || !s->fb)
        return 0;
    if (x >= s->vwidth || y >= s->vheight)
        return 0;
    return s->fb + (unsigned long)y * s->stride +
           (unsigned long)x * ((s->bpp + 7) / 8);
}

void tinycplat_disp_put_pixel(unsigned x, unsigned y, uint32_t rgb)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    unsigned long a;

    if (x >= s->width || y >= s->height)
        return;
    a = tinycplat_disp_fb_addr(x, y);
    if (!a)
        return;
    switch (s->fmt) {
    case TINYCPLAT_DISP_FMT_XRGB8888:
        tinycplat_mmio_write32(a, tinycplat_disp_pack(rgb));
        break;
    case TINYCPLAT_DISP_FMT_RGB888:
        tinycplat_mmio_write8(a, (uint8_t)rgb);
        tinycplat_mmio_write8(a + 1, (uint8_t)(rgb >> 8));
        tinycplat_mmio_write8(a + 2, (uint8_t)(rgb >> 16));
        break;
    case TINYCPLAT_DISP_FMT_RGB565:
        tinycplat_mmio_write16(a, (uint16_t)tinycplat_disp_pack(rgb));
        break;
    default:
        break;
    }
}

uint32_t tinycplat_disp_get_pixel(unsigned x, unsigned y)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    unsigned long a;

    if (x >= s->width || y >= s->height)
        return 0;
    a = tinycplat_disp_fb_addr(x, y);
    if (!a)
        return 0;
    switch (s->fmt) {
    case TINYCPLAT_DISP_FMT_XRGB8888:
        return tinycplat_disp_unpack(tinycplat_mmio_read32(a));
    case TINYCPLAT_DISP_FMT_RGB888: {
        uint32_t v = tinycplat_mmio_read8(a) |
                     ((uint32_t)tinycplat_mmio_read8(a + 1) << 8) |
                     ((uint32_t)tinycplat_mmio_read8(a + 2) << 16);
        return tinycplat_disp_unpack(v);
    }
    case TINYCPLAT_DISP_FMT_RGB565:
        return tinycplat_disp_unpack(tinycplat_mmio_read16(a));
    default:
        return 0;
    }
}

void tinycplat_disp_hline_packed(unsigned x, unsigned y, unsigned w,
                                 uint32_t packed)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    unsigned long a;
    unsigned i;

    if (y >= s->height || x >= s->width)
        return;
    if (x + w > s->width)
        w = s->width - x;
    a = tinycplat_disp_fb_addr(x, y);
    if (!a)
        return;
    switch (s->fmt) {
    case TINYCPLAT_DISP_FMT_XRGB8888:
        for (i = 0; i < w; i++)
            tinycplat_mmio_write32(a + (unsigned long)i * 4, packed);
        break;
    case TINYCPLAT_DISP_FMT_RGB888:
        for (i = 0; i < w; i++) {
            unsigned long p = a + (unsigned long)i * 3;
            tinycplat_mmio_write8(p, (uint8_t)packed);
            tinycplat_mmio_write8(p + 1, (uint8_t)(packed >> 8));
            tinycplat_mmio_write8(p + 2, (uint8_t)(packed >> 16));
        }
        break;
    case TINYCPLAT_DISP_FMT_RGB565:
        for (i = 0; i < w; i++)
            tinycplat_mmio_write16(a + (unsigned long)i * 2,
                                   (uint16_t)packed);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/* Layer 2: open / close                                               */
/* ------------------------------------------------------------------ */

int tinycplat_disp_open(const struct tinycplat_disp_options *opts)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    struct tinycplat_pci_dev *d;
    uint32_t want_w = 640, want_h = 480;
    unsigned want_bpp = 32;
    uint32_t bg = 0;
    int nth = 0, rc;

    if (!(tinycplat_pci_state.flags & TINYCPLAT_PCI_F_HOST))
        return TINYCPLAT_DISP_ENOHOST;
    if (opts) {
        if (opts->width)
            want_w = opts->width;
        if (opts->height)
            want_h = opts->height;
        if (opts->bpp)
            want_bpp = opts->bpp;
        bg = opts->bg;
        nth = opts->nth;
    }
    if (want_bpp != 32 && want_bpp != 24 && want_bpp != 16)
        return TINYCPLAT_DISP_ENOSUP;

    if (!(tinycplat_pci_state.flags & TINYCPLAT_PCI_F_SCANNED)) {
        if (tinycplat_pci_scan() < 0)
            return TINYCPLAT_DISP_ENODEV;
    }
    if (opts && (opts->vendor || opts->device))
        d = tinycplat_pci_find(opts->vendor, opts->device, nth);
    else
        d = tinycplat_pci_find_class(0x03, nth);
    if (!d)
        return TINYCPLAT_DISP_ENODEV;

    if (!(s->flags & TINYCPLAT_DISP_F_ATTACHED) || s->dev != d) {
        rc = tinycplat_disp_attach(d);
        if (rc != 0)
            return rc;
    }

    /* re-establish the mode only when the live one differs */
    tinycplat_disp_sync_mode();
    if (!(s->flags & TINYCPLAT_DISP_F_MODE) || s->width != want_w ||
        s->height != want_h || s->bpp != want_bpp) {
        tinycplat_disp_mode_off();
        tinycplat_disp_set_xres((uint16_t)want_w);
        tinycplat_disp_set_yres((uint16_t)want_h);
        tinycplat_disp_set_bpp((uint16_t)want_bpp);
        tinycplat_disp_set_virt_width((uint16_t)want_w);
        tinycplat_disp_set_virt_height((uint16_t)want_h);
        tinycplat_disp_set_offset(0, 0);
        tinycplat_disp_mode_on(TINYCPLAT_VBE_LFB);
        tinycplat_disp_sync_mode();
        s->fg = 0x00FFFFFFu;
        s->bg = bg;
    }
    if (!(s->flags & TINYCPLAT_DISP_F_MODE) ||
        s->fmt == TINYCPLAT_DISP_FMT_NONE)
        return TINYCPLAT_DISP_ENOSUP;
    tinycplat_disp_clear(bg);
    s->cur_col = 0;
    s->cur_row = 0;
    return 0;
}

void tinycplat_disp_close(void)
{
    if (tinycplat_disp_state.flags & TINYCPLAT_DISP_F_ATTACHED)
        tinycplat_disp_mode_off();
}

/* ------------------------------------------------------------------ */
/* Layer 2: geometry                                                   */
/* ------------------------------------------------------------------ */

void tinycplat_disp_clear(uint32_t rgb)
{
    tinycplat_disp_fill_rect(0, 0, tinycplat_disp_state.width,
                             tinycplat_disp_state.height, rgb);
}

void tinycplat_disp_fill_rect(unsigned x, unsigned y, unsigned w,
                              unsigned h, uint32_t rgb)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    uint32_t packed;
    unsigned j;

    if (!(s->flags & TINYCPLAT_DISP_F_MODE))
        return;
    if (x >= s->width || y >= s->height)
        return;
    if (x + w > s->width)
        w = s->width - x;
    if (y + h > s->height)
        h = s->height - y;
    packed = tinycplat_disp_pack(rgb);
    for (j = 0; j < h; j++)
        tinycplat_disp_hline_packed(x, y + j, w, packed);
}

void tinycplat_disp_scroll_up(unsigned lines, uint32_t bg)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    unsigned y, i;
    unsigned long row_bytes;

    if (!(s->flags & TINYCPLAT_DISP_F_MODE) || !lines)
        return;
    if (lines >= s->height) {
        tinycplat_disp_clear(bg);
        return;
    }
    row_bytes = (unsigned long)s->width * ((s->bpp + 7) / 8);
    for (y = 0; y + lines < s->height; y++) {
        unsigned long dst = s->fb + (unsigned long)y * s->stride;
        unsigned long src = dst + (unsigned long)lines * s->stride;
        if ((row_bytes & 3) == 0) {
            unsigned long words = row_bytes / 4, k;
            for (k = 0; k < words; k++)
                tinycplat_mmio_write32(dst + k * 4,
                                       tinycplat_mmio_read32(src + k * 4));
        } else {
            for (i = 0; i < row_bytes; i++)
                tinycplat_mmio_write8(dst + i,
                                      tinycplat_mmio_read8(src + i));
        }
    }
    tinycplat_disp_fill_rect(0, s->height - lines, s->width, lines, bg);
}

/* ------------------------------------------------------------------ */
/* Layer 2: text console on the built-in font                          */
/* ------------------------------------------------------------------ */

unsigned tinycplat_disp_cols(void)
{
    return tinycplat_disp_state.width / TINYCPLAT_DISP_FONT_W;
}

unsigned tinycplat_disp_rows(void)
{
    return tinycplat_disp_state.height / TINYCPLAT_DISP_FONT_H;
}

void tinycplat_disp_text_color(uint32_t fg, uint32_t bg)
{
    tinycplat_disp_state.fg = fg;
    tinycplat_disp_state.bg = bg;
}

void tinycplat_disp_goto(unsigned col, unsigned row)
{
    tinycplat_disp_state.cur_col = col;
    tinycplat_disp_state.cur_row = row;
}

static void disp_draw_cell(unsigned col, unsigned row, char c)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    unsigned g, gx, gy, x0, y0;

    if (c < TINYCPLAT_DISP_GLYPH_FIRST ||
        c >= TINYCPLAT_DISP_GLYPH_FIRST + TINYCPLAT_DISP_GLYPHS)
        c = '?';
    g = (unsigned)(c - TINYCPLAT_DISP_GLYPH_FIRST);
    x0 = col * TINYCPLAT_DISP_FONT_W;
    y0 = row * TINYCPLAT_DISP_FONT_H;
    for (gy = 0; gy < TINYCPLAT_DISP_FONT_H; gy++) {
        uint8_t bits = tinycplat_disp_font8x16[g][gy];
        for (gx = 0; gx < TINYCPLAT_DISP_FONT_W; gx++)
            tinycplat_disp_put_pixel(x0 + gx, y0 + gy,
                                     (bits & (0x80u >> gx)) ? s->fg
                                                            : s->bg);
    }
}

void tinycplat_disp_putc(char c)
{
    struct tinycplat_disp_state *s = &tinycplat_disp_state;
    unsigned cols = tinycplat_disp_cols();
    unsigned rows = tinycplat_disp_rows();

    if (!(s->flags & TINYCPLAT_DISP_F_MODE) || !cols || !rows)
        return;
    if (c == '\n') {
        s->cur_col = 0;
        s->cur_row++;
    } else if (c == '\r') {
        s->cur_col = 0;
    } else {
        if (s->cur_col >= cols) {
            s->cur_col = 0;
            s->cur_row++;
        }
        if (s->cur_row < rows)
            disp_draw_cell(s->cur_col, s->cur_row, c);
        s->cur_col++;
    }
    if (s->cur_row >= rows) {
        tinycplat_disp_scroll_up(TINYCPLAT_DISP_FONT_H, s->bg);
        s->cur_row = rows - 1;
    }
}

void tinycplat_disp_write(const char *str)
{
    while (*str) {
        tinycplat_disp_putc(*str);
        str++;
    }
}
