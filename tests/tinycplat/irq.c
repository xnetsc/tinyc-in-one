/* Timer interrupt test: the convenience bring-up installs the
 * vector table, the interrupt controller and the periodic tick
 * and enables interrupts; the tick must reach the user's C
 * callback through the library glue.  Returns 0 and prints
 * IRQ-OK once at least 5 ticks were counted both by the library
 * and by the user callback. */
#include "tinycplat.h"

static volatile unsigned user_ticks;

static int on_tick(int irq, struct tinycplat_regs *frame, void *ctx)
{
    (void)irq; (void)frame; (void)ctx;
    user_ticks++;
    return 0;
}

int main(void)
{
    struct tinycplat_irq_options opts;
    unsigned long guard = 0;

    tinycplat_console_bringup(0);
    opts.timer_hz = 100;
    opts.controller = 0;
    opts.enable_on_finish = 1;
    opts.tick_fn = on_tick;
    opts.tick_ctx = 0;
    if (tinycplat_irq_bringup(&opts))
        return 21;
    if (!tinycplat_irq_is_enabled())
        return 22;
    while (tinycplat_state.tick_count < 5) {
        tinycplat_cpu_relax();
        if (++guard > 200000000ul)
            return 23;      /* ticks never arrived */
    }
    tinycplat_timer_stop();
    if (user_ticks < 5)
        return 24;
    tinycplat_puts("IRQ-OK ticks=");
    tinycplat_print_dec((long)tinycplat_state.tick_count);
    tinycplat_puts(" user=");
    tinycplat_print_dec((long)user_ticks);
    tinycplat_puts("\n");
    return 0;
}
