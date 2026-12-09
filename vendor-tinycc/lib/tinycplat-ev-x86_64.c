/*
 * tinycplat-ev-x86_64.c - x86_64 glue for the event/flow surface
 * (tinycplat-ev.h): CPU index from the LAPIC id, the doorbell as a
 * fixed-vector IPI (vector 241, above the LAPIC timer's 240), and
 * the initial stack frame for a fresh flow.  The context switch,
 * spinlock, entry trampoline and sleep step are assembly
 * (tinycplat-ev-x86_64-switch.s).
 *
 * The sleep step is sti;hlt;cli: entered with interrupts masked,
 * STI arms delivery for the instruction that follows it, HLT sleeps
 * until the pending interrupt is taken (the handler runs before the
 * CLI), and the step returns masked.  An interrupt that arrives
 * between the caller's masked state check and this step is pending
 * in the LAPIC and breaks the HLT at once - the check-and-sleep
 * race has no window.
 */
#include "tinycplat.h"
#include "tinycplat-ev.h"

void __tinycplat_ev_flow_entry(void);   /* switch.s trampoline */

int tinycplat_ev_cpu_index(void)
{
    return (int)tinycplat_lapic_id();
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
    /* CPU-local reception: this CPU's LAPIC must be software-enabled
     * (the BSP's bring-up did its own; an AP's is still reset-off). */
    tinycplat_lapic_write(0x0F0, tinycplat_lapic_read(0x0F0) | 0x1FF);
    if (!__ev_bell_ready) {
        tinycplat_irq_register(TINYCPLAT_EV_BELL_IRQ, __ev_bell_handler, 0);
        tinycplat_irq_line_enable(TINYCPLAT_EV_BELL_IRQ, 1);
        __ev_bell_ready = 1;
    }
    return 0;
}

void __tinycplat_ev_bell_send(int cpu)
{
    unsigned long guard = 0;

    tinycplat_lapic_write(0x310, (unsigned)cpu << 24);
    tinycplat_lapic_write(0x300, TINYCPLAT_EV_BELL_IRQ | (1u << 14));
    while ((tinycplat_lapic_read(0x300) & (1u << 12)) && guard < 1000000ul)
        guard++;
}

int __tinycplat_ev_masked(void)
{
    return !tinycplat_irq_is_enabled();
}

/* Fresh-flow frame, matching __tinycplat_ev_switch's pop order:
 * [r15][r14][r13=arg][r12=fn][rbx][rbp][return address].  After the
 * pops and the ret, rsp is the 16-aligned stack top; the entry
 * trampoline's call then hands fn() a correctly aligned stack. */
void __tinycplat_ev_flow_setup(struct tinycplat_flow *f)
{
    unsigned long top =
        ((unsigned long)f->stack_base + f->stack_size) & ~15ul;
    unsigned long *frame = (unsigned long *)(top - 56);

    frame[0] = 0;                                        /* r15 */
    frame[1] = 0;                                        /* r14 */
    frame[2] = (unsigned long)f->arg;                    /* r13 */
    frame[3] = (unsigned long)f->fn;                     /* r12 */
    frame[4] = 0;                                        /* rbx */
    frame[5] = 0;                                        /* rbp */
    frame[6] = (unsigned long)__tinycplat_ev_flow_entry; /* ret */
    f->sp = (unsigned long)frame;
}

/* No floating-point callee-saved set is switched on x86_64: the
 * System V ABI's vector registers are all caller-saved. */
void __tinycplat_ev_fp_save(struct tinycplat_flow *f) { (void)f; }
void __tinycplat_ev_fp_restore(struct tinycplat_flow *f) { (void)f; }
