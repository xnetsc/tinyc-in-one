/* input.c - acceptance payload for the input basics surface
 * (tinycplat-input.h).
 *
 * One bare program per architecture, written purely against
 * the C surface.  It brings the display up (the echo target),
 * the interrupt subsystem up, then runs the input surface
 * through its phases, driven by the harness:
 *
 *   poll phase:  the surface opened in polling mode; the
 *                harness types the phase-A character stream
 *                (sendkey on x86_64, serial bytes elsewhere),
 *                the payload drains it with input_poll(),
 *                traces every decoded event on the serial
 *                console, echoes the characters live on the
 *                display's scratch row and, at Enter, reports
 *                the assembled line on serial and paints it
 *                on its evidence row.
 *
 *   irq phase:   the same surface re-opened with interrupt
 *                delivery; the payload never polls - the
 *                line must arrive through the registered
 *                interrupt handler alone.
 *
 *   caps phase:  PS/2 backends only: Caps Lock toggling and
 *                an E0 navigation key, still in irq mode.
 *
 * The harness asserts the event traces and the INPUT-LINE
 * reports character for character, and finally compares the
 * evidence rows on a screendump against the same strings
 * rendered with the library font.
 *
 * On success the payload prints INPUT-DONE and spins (the
 * harness screendumps, then quits qemu).  Failing steps
 * print INPUT-FAIL with a code:
 *   10 page tables (x86)  11 console   12 pci bring-up
 *   13 display open       14 irq bring-up
 *   15 input open         16 phase timeout
 */

#include "tinycplat.h"
#include "tinycplat-pci.h"
#include "tinycplat-display.h"
#include "tinycplat-input.h"

#define COL_BG     0x00102040u
#define COL_WHITE  0x00FFFFFFu

int __input_rc;

static void die(int code, const char *what)
{
    tinycplat_puts("INPUT-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts(" ");
    tinycplat_puts(what);
    tinycplat_puts("\n");
    __input_rc = code;
}

/* ---------------------------------------------------------------- */
/* x86: same page-table extension as the display payload - the     */
/* boot stub identity-maps 0..8 MiB; the BAR window lives higher.  */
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

/* ---------------------------------------------------------------- */
/* event trace on the serial console                                   */
/* ---------------------------------------------------------------- */

static void trace_ev(const struct tinycplat_key_event *ev, void *ctx)
{
    (void)ctx;
    tinycplat_puts("EV ");
    tinycplat_print_hex(ev->key);
    tinycplat_puts(ev->pressed ? " d m=" : " u m=");
    tinycplat_print_hex(ev->mods);
    tinycplat_puts(" c=");
    tinycplat_print_hex((uint64_t)(unsigned)ev->ch);
    tinycplat_puts("\n");
}

/* ---------------------------------------------------------------- */
/* one line phase                                                      */
/* ---------------------------------------------------------------- */

#define ECHO_ROW 12
#define ECHO_COL0 2

static unsigned echo_col;

static void echo_reset(void)
{
    echo_col = ECHO_COL0;
    tinycplat_disp_goto(ECHO_COL0, ECHO_ROW);
}

static void echo_char(char c)
{
    tinycplat_disp_goto(echo_col, ECHO_ROW);
    tinycplat_disp_putc(c);
    echo_col++;
}

static void echo_backspace(void)
{
    if (echo_col <= ECHO_COL0)
        return;
    echo_col--;
    tinycplat_disp_goto(echo_col, ECHO_ROW);
    tinycplat_disp_putc(' ');
    tinycplat_disp_goto(echo_col, ECHO_ROW);
}

/* Collect one line (until Enter) into the evidence row and
 * an INPUT-LINE report.  use_poll selects the delivery the
 * phase runs on: the poll phase drains explicitly, the irq
 * phases must be fed by the interrupt handler alone. */
static int line_phase(const char *tag, unsigned row, int use_poll)
{
    char line[64];
    int n = 0;
    unsigned long start = tinycplat_state.tick_count;

    echo_reset();
    for (;;) {
        int c;
        if (tinycplat_state.tick_count - start > 100ul * 120ul) {
            die(16, "phase timeout");
            return __input_rc;
        }
        if (use_poll)
            (void)tinycplat_input_poll();
        c = tinycplat_input_getc();
        if (c < 0) {
            tinycplat_cpu_relax();
            continue;
        }
        if (c == '\r' || c == '\n')
            break;
        if (c == '\b' || c == 0x7F) {
            if (n > 0) {
                n--;
                echo_backspace();
            }
            continue;
        }
        if (c >= 0x20 && c < 0x7F && n < 63) {
            line[n++] = (char)c;
            echo_char((char)c);
        }
    }
    line[n] = 0;
    tinycplat_puts("INPUT-LINE ");
    tinycplat_puts(tag);
    tinycplat_puts(":");
    tinycplat_puts(line);
    tinycplat_puts("\n");
    tinycplat_disp_goto(2, row);
    tinycplat_disp_write(line);
    return 0;
}

static const char *backend_name(int be)
{
    switch (be) {
    case TINYCPLAT_INPUT_BE_8042:   return "ps2-8042";
    case TINYCPLAT_INPUT_BE_PL050:  return "ps2-pl050";
    case TINYCPLAT_INPUT_BE_SERIAL: return "serial";
    default:                        return "none";
    }
}

int main(void)
{
    struct tinycplat_input_options opts;
    int i, rc;

    if (tinycplat_console_bringup(0) != 0)
        return 11;
    tinycplat_puts("INPUT-TEST\n");

#if defined(TINYCPLAT_ARCH_X86_64)
    if (map_full_4g() != 0) {
        die(10, "page tables");
        return __input_rc;
    }
#endif

    /* PCIe host + display (the echo target) */
    {
        struct tinycplat_pci_options popts;
        for (i = 0; i < (int)sizeof(popts); i++)
            ((uint8_t *)&popts)[i] = 0;
#if defined(TINYCPLAT_ARCH_X86_64)
        popts.parse_acpi = 1;
#endif
        if (tinycplat_pci_bringup(&popts) != 0) {
            die(12, "pci bringup");
            return __input_rc;
        }
    }
    {
        struct tinycplat_disp_options dopts;
        for (i = 0; i < (int)sizeof(dopts); i++)
            ((uint8_t *)&dopts)[i] = 0;
        dopts.width = 640;
        dopts.height = 480;
        dopts.bg = COL_BG;
        if (tinycplat_disp_open(&dopts) != 0) {
            die(13, "display open");
            return __input_rc;
        }
    }
    tinycplat_disp_text_color(COL_WHITE, COL_BG);
    tinycplat_disp_goto(2, 2);
    tinycplat_disp_write("TINYC INPUT 149");
    tinycplat_puts("INPUT-DISP 640 480\n");

    /* interrupt subsystem up before the surface manages lines */
    {
        struct tinycplat_irq_options iopts;
        for (i = 0; i < (int)sizeof(iopts); i++)
            ((uint8_t *)&iopts)[i] = 0;
        iopts.timer_hz = 100;
        iopts.enable_on_finish = 1;
        if (tinycplat_irq_bringup(&iopts) != 0) {
            die(14, "irq bringup");
            return __input_rc;
        }
    }

#if defined(TINYCPLAT_ARCH_AARCH64)
    tinycplat_puts("INPUT-PROBE pl050=");
    tinycplat_print_dec(tinycplat_kmi_present());
    tinycplat_puts("\n");
#endif

    for (i = 0; i < (int)sizeof(opts); i++)
        ((uint8_t *)&opts)[i] = 0;
    opts.backend = TINYCPLAT_INPUT_BE_AUTO;
    opts.on_key = trace_ev;

    /* ---- poll phase ---- */
    opts.use_irq = 0;
    rc = tinycplat_input_open(&opts);
    if (rc != 0) {
        die(15, "input open (poll)");
        tinycplat_puts("rc=");
        tinycplat_print_dec(rc);
        tinycplat_puts("\n");
        return __input_rc;
    }
    tinycplat_puts("INPUT-BACKEND ");
    tinycplat_puts(backend_name(tinycplat_input_state.backend));
    tinycplat_puts("\n");
#if defined(TINYCPLAT_ARCH_X86_64)
    tinycplat_puts("INPUT-8042 mode=");
    tinycplat_print_hex(tinycplat_ps2_mode_read());
    tinycplat_puts("\n");
#endif
    tinycplat_puts("INPUT-READY poll\n");
    rc = line_phase("poll", 5, 1);
    if (rc)
        return rc;

    /* ---- irq phase: re-open with interrupt delivery ---- */
    opts.use_irq = 1;
    rc = tinycplat_input_open(&opts);
    if (rc != 0) {
        die(15, "input open (irq)");
        return __input_rc;
    }
    tinycplat_puts("INPUT-READY irq\n");
    rc = line_phase("irq", 7, 0);
    if (rc)
        return rc;

    /* ---- caps phase: PS/2 backends only ---- */
    if (tinycplat_input_state.backend == TINYCPLAT_INPUT_BE_8042 ||
        tinycplat_input_state.backend == TINYCPLAT_INPUT_BE_PL050) {
        tinycplat_puts("INPUT-READY caps\n");
        rc = line_phase("caps", 9, 0);
        if (rc)
            return rc;
    }

    tinycplat_puts("INPUT-DONE bytes=");
    tinycplat_print_dec((long)tinycplat_input_state.bytes_in);
    tinycplat_puts(" events=");
    tinycplat_print_dec((long)tinycplat_input_state.events_in);
    tinycplat_puts(" dropped=");
    tinycplat_print_dec((long)tinycplat_input_state.ev_dropped);
    tinycplat_puts(" replies=");
    tinycplat_print_dec((long)tinycplat_input_state.replies);
    tinycplat_puts("\n");
    for (;;)
        tinycplat_cpu_relax();
    return 0;
}
