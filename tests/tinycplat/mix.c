/* Interleave test: the two interface layers share one state
 * object and a flow may cross between them at any point.
 *
 *   1. Layer 1 brings up the vector table and the interrupt
 *      controller by hand.
 *   2. Layer 1 presets the tick rate (50 Hz) in the shared
 *      state and registers an IRQ handler.
 *   3. The convenience bring-up finishes the flow: it must not
 *      redo steps 1-2, must arm the timer at the preset 50 Hz
 *      (not its own 100 Hz default) and must keep the
 *      registered handler.
 *   4. Layer 1 takes over again under the running system:
 *      stops the timer and re-arms it at 200 Hz; ticks keep
 *      coming.
 *
 * Prints MIX-OK and returns 0 when every observation holds. */
#include "tinycplat.h"

static int dummy_irq(int irq, struct tinycplat_regs *frame, void *ctx)
{
    (void)irq; (void)frame; (void)ctx;
    return 0;
}

static int wait_ticks(unsigned long target)
{
    unsigned long guard = 0;
    while (tinycplat_state.tick_count < target) {
        tinycplat_cpu_relax();
        if (++guard > 200000000ul)
            return -1;
    }
    return 0;
}

int main(void)
{
    struct tinycplat_state *st = tinycplat_get_state();
    struct tinycplat_irq_options opts;
    unsigned long before;

    tinycplat_console_bringup(0);

    /* 1-2: layer 1 by hand */
    tinycplat_vectors_install();
    tinycplat_controller_init();
    if (!(st->flags & TINYCPLAT_F_VECTORS))
        return 41;
    if (!(st->flags & TINYCPLAT_F_CONTROLLER))
        return 42;
    st->timer_hz = 50;
    if (tinycplat_irq_register(33, dummy_irq, 0))
        return 43;

    /* 3: the convenience layer finishes, honouring layer 1 */
    opts.timer_hz = 0;
    opts.controller = 0;
    opts.enable_on_finish = 1;
    opts.tick_fn = 0;
    opts.tick_ctx = 0;
    if (tinycplat_irq_bringup(&opts))
        return 44;
    if (st->timer_hz != 50)
        return 45;      /* the preset was overwritten */
    if (tinycplat_irq_lookup(33, 0) != dummy_irq)
        return 46;      /* the registration was lost */
    if (wait_ticks(3))
        return 47;      /* no ticks at the preset rate */

    /* 4: layer 1 retakes control under the running system */
    tinycplat_timer_stop();
    if (st->flags & TINYCPLAT_F_TIMER)
        return 48;
    before = st->tick_count;
    tinycplat_timer_arm(200);
    if (st->timer_hz != 200)
        return 49;
    if (wait_ticks(before + 3))
        return 50;
    tinycplat_timer_stop();

    tinycplat_puts("MIX-OK hz=50->200 ticks=");
    tinycplat_print_dec((long)st->tick_count);
    tinycplat_puts("\n");
    return 0;
}
