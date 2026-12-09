/*
 * tinycplat-ev-riscv64.c - riscv64 glue for the event/flow surface
 * (tinycplat-ev.h): CPU index from mhartid, the doorbell as a CLINT
 * software interrupt (MSIP), and the initial stack frame for a
 * fresh flow.  The context switch, spinlock, entry trampoline, FP
 * save/restore and sleep step are assembly
 * (tinycplat-ev-riscv64-switch.s).
 *
 * The sleep step is a bare WFI taken with mstatus.MIE still clear:
 * WFI wakes when an enabled interrupt is pending (mip & mie),
 * regardless of the global mask, so an event landing between the
 * caller's masked state check and the WFI still wakes the hart;
 * the caller sets MIE right after the step and the pending trap is
 * taken then.  The race has no window.
 *
 * The doorbell handler clears this hart's own MSIP: the platform
 * trap path routes MSIP here as TINYCPLAT_IRQ_MSOFTWARE and does
 * not clear it (the CLINT bit is a level latch, not a pulse).
 *
 * FP: the callee-saved fs0-fs11 are switched only when the F
 * extension is live (sstatus.FS != 0), the same convention as the
 * aarch64 side.
 */
#include "tinycplat.h"
#include "tinycplat-ev.h"

#define EV_CLINT_MSIP 0x02000000ul

void __tinycplat_ev_flow_entry(void);   /* switch.s trampoline */
void __tinycplat_ev_fp_save_regs(struct tinycplat_flow *f);
void __tinycplat_ev_fp_restore_regs(struct tinycplat_flow *f);
unsigned long __tinycplat_ev_fs(void);  /* switch.s: sstatus.FS */

int tinycplat_ev_cpu_index(void)
{
    return (int)tinycplat_mhartid_read();
}

static int __ev_bell_handler(int irq, struct tinycplat_regs *frame, void *ctx)
{
    volatile uint32_t *msip =
        (volatile uint32_t *)(EV_CLINT_MSIP +
                              4ul * (unsigned long)tinycplat_ev_cpu_index());
    (void)irq; (void)frame; (void)ctx;
    *msip = 0;
    tinycplat_ev_state.doorbells_taken++;
    return 0;
}

static int __ev_bell_ready;

int tinycplat_ev_bell_enable(void)
{
    if (!__ev_bell_ready) {
        tinycplat_irq_register(TINYCPLAT_IRQ_MSOFTWARE, __ev_bell_handler, 0);
        __ev_bell_ready = 1;
    }
    /* Sets this hart's MSIE (tinycplat_irq_line_enable knows the
     * CLINT-backed lines). */
    tinycplat_irq_line_enable(TINYCPLAT_IRQ_MSOFTWARE, 1);
    return 0;
}

void __tinycplat_ev_bell_send(int cpu)
{
    volatile uint32_t *msip =
        (volatile uint32_t *)(EV_CLINT_MSIP + 4ul * (unsigned long)cpu);
    *msip = 1;
}

int __tinycplat_ev_masked(void)
{
    return !tinycplat_irq_is_enabled();
}

/* Fresh-flow frame, matching __tinycplat_ev_switch's load order:
 * ra, s0..s11 in ascending slots (one pad slot at the top keeps
 * the frame 16-byte sized); s2 = fn, s3 = arg, ra = the entry
 * trampoline (the switch's ret jumps to it). */
void __tinycplat_ev_flow_setup(struct tinycplat_flow *f)
{
    unsigned long top =
        ((unsigned long)f->stack_base + f->stack_size) & ~15ul;
    unsigned long *frame = (unsigned long *)(top - 112);
    int i;

    for (i = 0; i < 14; i++)
        frame[i] = 0;
    frame[0] = (unsigned long)__tinycplat_ev_flow_entry;  /* ra */
    frame[3] = (unsigned long)f->fn;                      /* s2 */
    frame[4] = (unsigned long)f->arg;                     /* s3 */
    f->sp = (unsigned long)frame;
}

void __tinycplat_ev_fp_save(struct tinycplat_flow *f)
{
    if (__tinycplat_ev_fs())
        __tinycplat_ev_fp_save_regs(f);
}

void __tinycplat_ev_fp_restore(struct tinycplat_flow *f)
{
    if (__tinycplat_ev_fs())
        __tinycplat_ev_fp_restore_regs(f);
}
