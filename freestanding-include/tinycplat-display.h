/* tinycplat-display.h - display basics of the platform library
 * for cpu-only (flat) targets, on top of the PCIe host surface
 * (tinycplat-pci.h).
 *
 * The device is a PCI display adapter with a Bochs VBE (DISPI)
 * register file and a linear framebuffer: qemu's standard VGA
 * (1234:1111) is the reference device and the acceptance
 * target on all three architectures.  The DISPI registers are
 * reached through the device's MMIO BAR (offset 0x500, 16-bit
 * registers) - the same path firmware uses on non-x86 machines,
 * so one code path serves x86_64, aarch64 and riscv64; the
 * framebuffer is the device's prefetchable BAR, memory-mapped
 * by the PCIe layer.
 *
 * A mode set here is the complete VGA mode set, not just the
 * DISPI half of it: the DISPI registers carry the geometry,
 * but on a cold device the legacy datapath (miscellaneous
 * output, sequencer, graphics controller, attribute
 * controller) still gates whether anything is scanned out at
 * all - firmware normally programs it during POST, which is
 * why a DISPI-only mode set lights the display on a machine
 * whose firmware already ran and leaves it dark on one where
 * it did not.  The legacy registers live in PCI I/O space and
 * are reached through the PCIe layer's I/O access (native
 * port instructions on x86_64, the host bridge's I/O window
 * on aarch64 / riscv64); mode_on programs the datapath state
 * of a linear graphics mode and enables video output as part
 * of the mode set.  (The MMIO BAR itself carries the EDID
 * block at offset 0 and the DISPI file at 0x500; this surface
 * does not read the EDID.)
 *
 * This surface stops at "the display is reachable, lit, and
 * can draw basic graphics": mode set, pixel / rectangle /
 * scroll primitives and a console-grade text output on a
 * minimal built-in bitmap font.  A graphics stack, a font
 * engine and device-specific acceleration are not here.
 *
 * Layering, as everywhere in the platform library:
 *
 *   Layer 1 is the complete C translation of the device
 *   operations: one function per DISPI register, the attach
 *   steps, the mode-set steps and the raw framebuffer writes
 *   in the current pixel format.  Flexibility lives here.
 *
 *   Layer 2 integrates the multi-step flows on top of layer 1
 *   only: open-the-display (find + attach + mode + clear),
 *   screen clear, filled rectangles, scrolling and the text
 *   console.  A convenience function is implemented
 *   exclusively with layer 1 calls, takes its defaults from
 *   an options struct and never overwrites a value the user
 *   set through layer 1 (an attach or a mode the user already
 *   established is kept; open() only fills in what is
 *   missing or what its options explicitly ask for).
 *
 * Both layers share the one state object below
 * (struct tinycplat_disp_state, fully public); the
 * convenience layer keeps no private shadow state, and a flow
 * may start with layer 2, drop to layer 1 for one step and
 * hand back.
 *
 * Colours at this surface are 0x00RRGGBB.  The framebuffer
 * word for the 32 bpp mode is the little-endian value whose
 * bytes are B, G, R, 0 - numerically the same value - and
 * tinycplat_disp_pack() names the conversion for every
 * supported format instead of hiding it.
 */
#ifndef TINYCPLAT_DISPLAY_H
#define TINYCPLAT_DISPLAY_H

#include "tinycplat.h"
#include "tinycplat-pci.h"

/* display state flags */
#define TINYCPLAT_DISP_F_BARS  0x01 /* BAR indices chosen (state) */
#define TINYCPLAT_DISP_F_ATTACHED 0x02 /* device attached, bases set */
#define TINYCPLAT_DISP_F_MODE  0x04 /* a graphics mode is live      */

/* pixel formats the drawing primitives speak */
#define TINYCPLAT_DISP_FMT_NONE    0
#define TINYCPLAT_DISP_FMT_XRGB8888 1  /* 32 bpp, bytes B,G,R,0 */
#define TINYCPLAT_DISP_FMT_RGB888   2  /* 24 bpp, bytes B,G,R   */
#define TINYCPLAT_DISP_FMT_RGB565   3  /* 16 bpp, 5-6-5         */

/* named negative results */
#define TINYCPLAT_DISP_ENOHOST (-1) /* PCIe host not brought up */
#define TINYCPLAT_DISP_ENODEV  (-2) /* no such display device   */
#define TINYCPLAT_DISP_ENOSUP  (-3) /* format / mode unsupported */
#define TINYCPLAT_DISP_ENOBAR  (-4) /* BAR missing / unassigned */

/* Bochs VBE DISPI registers (indices into the register file
 * at MMIO BAR + TINYCPLAT_DISP_VBE_MMIO_OFF, 16-bit each). */
#define TINYCPLAT_DISP_VBE_MMIO_OFF 0x500
#define TINYCPLAT_VBE_ID         0
#define TINYCPLAT_VBE_XRES       1
#define TINYCPLAT_VBE_YRES       2
#define TINYCPLAT_VBE_BPP        3
#define TINYCPLAT_VBE_ENABLE     4
#define TINYCPLAT_VBE_BANK       5
#define TINYCPLAT_VBE_VIRT_WIDTH 6
#define TINYCPLAT_VBE_VIRT_HEIGHT 7
#define TINYCPLAT_VBE_X_OFFSET   8
#define TINYCPLAT_VBE_Y_OFFSET   9
/* ENABLE register bits */
#define TINYCPLAT_VBE_DISABLED   0x00
#define TINYCPLAT_VBE_ENABLED    0x01
#define TINYCPLAT_VBE_GETCAPS    0x02
#define TINYCPLAT_VBE_8BIT_DAC   0x20
#define TINYCPLAT_VBE_LFB        0x40  /* linear framebuffer on */
#define TINYCPLAT_VBE_NOCLEARMEM 0x80
/* the ID register reads back a value in this family */
#define TINYCPLAT_VBE_ID_FAMILY  0xB0C0
#define TINYCPLAT_VBE_ID_MASK    0xFFF0

/* Legacy VGA registers, named by their classic I/O port
 * numbers and reached through the PCIe layer's device I/O
 * access (tinycplat_pci_pio_read8 / write8). */
#define TINYCPLAT_VGA_MISC_WRITE  0x3C2 /* misc output (write) */
#define TINYCPLAT_VGA_STATUS0     0x3C2 /* input status 0 (read) */
#define TINYCPLAT_VGA_ATC         0x3C0 /* attribute ctrl index/data */
#define TINYCPLAT_VGA_ATC_READ    0x3C1 /* attribute data (read) */
#define TINYCPLAT_VGA_MISC_READ   0x3CC /* misc output (read) */
#define TINYCPLAT_VGA_SEQ_INDEX   0x3C4
#define TINYCPLAT_VGA_SEQ_DATA    0x3C5
#define TINYCPLAT_VGA_GC_INDEX    0x3CE
#define TINYCPLAT_VGA_GC_DATA     0x3CF
#define TINYCPLAT_VGA_CRTC_INDEX  0x3D4
#define TINYCPLAT_VGA_CRTC_DATA   0x3D5
#define TINYCPLAT_VGA_STATUS1     0x3DA /* input status 1 (read);
                                           resets the ATC flip-flop */
/* attribute controller index bit that enables video output */
#define TINYCPLAT_VGA_ATC_VIDEO   0x20

/* The built-in font: 8x16 cells, printable ASCII. */
#define TINYCPLAT_DISP_FONT_W    8
#define TINYCPLAT_DISP_FONT_H    16
#define TINYCPLAT_DISP_GLYPH_FIRST 32
#define TINYCPLAT_DISP_GLYPHS    95  /* ASCII 32..126 */
extern const uint8_t
    tinycplat_disp_font8x16[TINYCPLAT_DISP_GLYPHS][TINYCPLAT_DISP_FONT_H];

/* The one shared display state object. */
struct tinycplat_disp_state {
    unsigned flags;             /* TINYCPLAT_DISP_F_* */
    struct tinycplat_pci_dev *dev; /* the attached function */
    int fb_bar, mmio_bar;       /* BAR indices in use */
    unsigned long fb;           /* CPU address of the LFB */
    unsigned long mmio;         /* CPU address of the MMIO BAR */
    /* current mode, refreshed from the device by sync_mode */
    uint32_t width, height;     /* visible size in pixels */
    uint32_t vwidth, vheight;   /* virtual size (stride basis) */
    unsigned bpp;
    unsigned fmt;               /* TINYCPLAT_DISP_FMT_* */
    uint32_t stride;            /* bytes per scanline */
    /* text console */
    uint32_t fg, bg;            /* 0x00RRGGBB */
    unsigned cur_col, cur_row;  /* cursor, in character cells */
};

extern struct tinycplat_disp_state tinycplat_disp_state;
struct tinycplat_disp_state *tinycplat_disp_get_state(void);

/* ------------------------------------------------------------------ */
/* Layer 1: the device operations, one function per operation          */
/* ------------------------------------------------------------------ */

/* DISPI register access through the MMIO BAR of the attached
 * device.  Before an attach, reads return 0 and writes are
 * dropped (the PCIe config access behaves the same way). */
uint16_t tinycplat_disp_vbe_read(unsigned reg);
void     tinycplat_disp_vbe_write(unsigned reg, uint16_t v);

/* The Bochs VBE id of the attached device (register 0). */
uint16_t tinycplat_disp_vbe_id(void);

/* Legacy VGA register access: one byte at the given classic
 * port number, through the PCIe layer's device I/O access.
 * Every legacy register is reachable this way; the indexed
 * groups (sequencer, CRTC, graphics controller, attribute
 * controller) are written index-then-data through these two
 * calls.  Before an attach, reads return 0 and writes are
 * dropped, like the DISPI access above. */
uint8_t tinycplat_disp_vga_read(unsigned port);
void    tinycplat_disp_vga_write(unsigned port, uint8_t v);

/* Program the legacy datapath state of a linear graphics
 * mode and enable video output: miscellaneous output
 * (colour, RAM on), sequencer (reset released, screen on,
 * all planes writable, chain-4), CRTC (timing registers
 * unprotected, byte mode, syncs on), graphics controller
 * (write/read mode 0, graphics map at A0000), attribute
 * controller (graphics mode, all planes on) and finally the
 * video-enable bit.  The CRTC timing registers themselves
 * are not touched - the DISPI registers carry the geometry
 * of the modes this surface sets.  mode_on performs this
 * step itself; it is a separate call for mode sets assembled
 * by hand. */
void tinycplat_disp_vga_datapath(void);

/* Choose the BAR indices attach() will use.  Recorded in the
 * state (F_BARS); attach() auto-detects instead when this was
 * never called: the framebuffer is the largest memory BAR,
 * the MMIO aperture the smallest remaining memory BAR. */
void tinycplat_disp_set_bars(int fb_bar, int mmio_bar);

/* Attach to an enumerated PCI function: record it, resolve
 * the two BAR addresses (both must already be assigned - by
 * the scan, or by the user's own BAR calls), verify the
 * Bochs VBE id and enable I/O-space decode in the function's
 * command register (the legacy register file lives in I/O
 * space, and the scan leaves that decode off on endpoints).
 * Returns 0, TINYCPLAT_DISP_ENOBAR (a needed
 * BAR is absent or has no address) or TINYCPLAT_DISP_ENODEV
 * (the register file does not answer with a Bochs id). */
int tinycplat_disp_attach(struct tinycplat_pci_dev *d);

/* Mode-set steps, one register group at a time.  The device
 * applies a mode when ENABLE is written; the usual sequence
 * is mode_off, the field setters, mode_on, sync_mode. */
void tinycplat_disp_mode_off(void);
void tinycplat_disp_set_xres(uint16_t v);
void tinycplat_disp_set_yres(uint16_t v);
void tinycplat_disp_set_bpp(uint16_t v);
void tinycplat_disp_set_virt_width(uint16_t v);
void tinycplat_disp_set_virt_height(uint16_t v);
void tinycplat_disp_set_offset(uint16_t x, uint16_t y);
/* Complete the mode set: program the legacy datapath
 * (tinycplat_disp_vga_datapath) and write ENABLE with the
 * given extra bits (TINYCPLAT_VBE_LFB / NOCLEARMEM / ...);
 * ENABLED is always included. */
void tinycplat_disp_mode_on(uint16_t extra_bits);
/* Refresh the state's mode fields (geometry, stride, format)
 * from the device registers. */
void tinycplat_disp_sync_mode(void);

/* Colour packing for the current format: 0x00RRGGBB in, the
 * framebuffer value out (for XRGB8888 the same number, its
 * little-endian bytes being B, G, R, 0).  unpack reverses it
 * (RGB565 expands with bit replication). */
uint32_t tinycplat_disp_pack(uint32_t rgb);
uint32_t tinycplat_disp_unpack(uint32_t fb_value);

/* Raw framebuffer addressing and writes in the current
 * format.  fb_addr is the CPU byte address of pixel (x, y),
 * or 0 when outside the virtual surface.  put_pixel drops
 * out-of-range writes; get_pixel returns 0x00RRGGBB (0 when
 * out of range).  hline_packed writes w pre-packed values
 * starting at (x, y), clipped to the visible width - the
 * primitive the layer 2 geometry is built from. */
unsigned long tinycplat_disp_fb_addr(unsigned x, unsigned y);
void     tinycplat_disp_put_pixel(unsigned x, unsigned y, uint32_t rgb);
uint32_t tinycplat_disp_get_pixel(unsigned x, unsigned y);
void     tinycplat_disp_hline_packed(unsigned x, unsigned y, unsigned w,
                                     uint32_t packed);

/* ------------------------------------------------------------------ */
/* Layer 2: convenience - multi-step flows built on layer 1 only       */
/* ------------------------------------------------------------------ */

struct tinycplat_disp_options {
    uint16_t vendor, device; /* both 0 = any display-class device */
    int nth;                 /* nth matching device */
    uint32_t width, height;  /* 0 = 640 / 480 */
    unsigned bpp;            /* 0 = 32; drawing supports 32/24/16 */
    uint32_t bg;             /* clear colour after the mode set */
};

/* Light the display up in one call: with the PCIe host up
 * (and the bus scanned - open scans when the host is up but
 * no scan has run), find the display function, attach to it
 * (an existing attach to the same device is kept), set the
 * requested mode (the mode is re-established only when the
 * live mode differs), clear to bg and home the text cursor.
 * Returns 0 or a named negative: ENOHOST when the PCIe layer
 * is not up, ENODEV when no display function answers, ENOSUP
 * for a bpp the drawing layer does not speak. */
int tinycplat_disp_open(const struct tinycplat_disp_options *opts);

/* Switch the mode off again (the attach is kept). */
void tinycplat_disp_close(void);

/* Whole visible surface to one colour. */
void tinycplat_disp_clear(uint32_t rgb);
/* Filled rectangle, clipped to the visible surface. */
void tinycplat_disp_fill_rect(unsigned x, unsigned y, unsigned w,
                              unsigned h, uint32_t rgb);
/* Scroll the visible surface up by `lines` pixel rows; the
 * vacated rows at the bottom are filled with bg. */
void tinycplat_disp_scroll_up(unsigned lines, uint32_t bg);

/* Text console on the built-in 8x16 font.  cols/rows are the
 * cell geometry of the current mode.  putc paints the whole
 * cell (glyph pixels in fg, the rest in bg), handles '\n' and
 * '\r', wraps at the right edge and scrolls one cell row at
 * the bottom.  Characters outside printable ASCII are drawn
 * as '?'. */
unsigned tinycplat_disp_cols(void);
unsigned tinycplat_disp_rows(void);
void tinycplat_disp_text_color(uint32_t fg, uint32_t bg);
void tinycplat_disp_goto(unsigned col, unsigned row);
void tinycplat_disp_putc(char c);
void tinycplat_disp_write(const char *s);

#endif /* TINYCPLAT_DISPLAY_H */
