/*
 * tinycplat-ev-aarch64.c - aarch64 glue for the event/flow surface
 * (tinycplat-ev.h): CPU index from MPIDR affinity 0, the doorbell
 * as GIC SGI 1, and the initial stack frame for a fresh flow.  The
 * context switch, spinlock, entry trampoline, FP save/restore and
 * sleep step are assembly (tinycplat-ev-aarch64-switch.s).
 *
 * The sleep step is a bare WFI taken with interrupts still masked:
 * a pending interrupt wakes WFI regardless of the DAIF mask, so an
 * event landing between the caller's masked state check and the
 * WFI still wakes the CPU; the caller unmasks right after the step
 * and the pending handler is taken then.  The race has no window.
 *
 * FP: the callee-saved d8-d15 are switched only when FP/SIMD is
 * enabled at EL1 (CPACR_EL1.FPEN == 3).  A flow set that never
 * enabled FP has no live FP state to lose, and the guest-side
 * convention of this library is that FP is enabled deliberately
 * (tinycplat-cpacr), never implicitly.
 */
#include "tinycplat.h"
#include "tinycplat-ev.h"

void __tinycplat_ev_flow_entry(void);   /* switch.s trampoline */
void __tinycplat_ev_fp_save_regs(struct tinycplat_flow *f);
void __tinycplat_ev_fp_restore_regs(struct tinycplat_flow *f);
unsigned long __tinycplat_daif_read(void);   /* tinycplat-aarch64-ops */
unsigned long __tinycplat_cpacr_read(void);  /* tinycplat-aarch64-ops */

int tinycplat_ev_cpu_index(void)
{
    return (int)(tinycplat_mpidr_read() & 0xFF);
}

static int __ev_bell_handler(int irq, struct tinycplat_regs *frame, void *ctx)
{
    (void)irq; (void)frame; (void)ctx;
    tinycplat_ev_state.doorbells_taken++;
    return 0;
}

static int __ev_bell_ready;

int tinycplat_ev_bell_enable(void)
{
    /* CPU-local interface bring-up (the distributor side for
     * SGI/PPI is banked per CPU too): PMR lets everything through,
     * the CPU interface is enabled.  On the boot CPU the platform
     * bring-up already did this; repeating it is harmless. */
    tinycplat_gicc_write(0x004, 0xFF);   /* PMR */
    tinycplat_gicc_write(0x000, 1);      /* CTLR: enable group 1 */
    if (!__ev_bell_ready) {
        tinycplat_irq_register(TINYCPLAT_EV_BELL_IRQ, __ev_bell_handler, 0);
        __ev_bell_ready = 1;
    }
    tinycplat_gic_enable_intid(TINYCPLAT_EV_BELL_IRQ, 1);
    return 0;
}

void __tinycplat_ev_bell_send(int cpu)
{
    /* GICD SGIR: target list filter 0 (use the list), one bit per
     * target CPU at bits 16+, SGI number in the low bits. */
    tinycplat_gicd_write(0xF00, (1u << (16 + cpu)) |
                                TINYCPLAT_EV_BELL_IRQ);
}

int __tinycplat_ev_masked(void)
{
    /* IRQ handlers run masked (tinycplat.h F1); FIQ is checked too
     * so a wait from any interrupt context is refused. */
    return (__tinycplat_daif_read() & 0xC0) != 0;
}

/* Fresh-flow frame, matching __tinycplat_ev_switch's load order:
 * x19..x30 in ascending slots; x19 = fn, x20 = arg, x30 = the entry
 * trampoline (the switch's ret branches to it). */
void __tinycplat_ev_flow_setup(struct tinycplat_flow *f)
{
    unsigned long top =
        ((unsigned long)f->stack_base + f->stack_size) & ~15ul;
    unsigned long *frame = (unsigned long *)(top - 96);
    int i;

    for (i = 0; i < 12; i++)
        frame[i] = 0;
    frame[0] = (unsigned long)f->fn;                     /* x19 */
    frame[1] = (unsigned long)f->arg;                    /* x20 */
    frame[11] = (unsigned long)__tinycplat_ev_flow_entry;/* x30 */
    f->sp = (unsigned long)frame;
}

static int __ev_fpen(void)
{
    return ((__tinycplat_cpacr_read() >> 20) & 3) == 3;
}

void __tinycplat_ev_fp_save(struct tinycplat_flow *f)
{
    if (__ev_fpen())
        __tinycplat_ev_fp_save_regs(f);
}

void __tinycplat_ev_fp_restore(struct tinycplat_flow *f)
{
    if (__ev_fpen())
        __tinycplat_ev_fp_restore_regs(f);
}
