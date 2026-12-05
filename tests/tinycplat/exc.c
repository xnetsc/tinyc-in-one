/* Exception test: a breakpoint raised in C reaches the
 * registered C exception callback with the decoded reason
 * TINYCPLAT_EXC_BREAKPOINT; the callback answers 0 (handled)
 * and execution resumes after the breakpoint instruction -
 * which is itself the frame-restore evidence: on riscv64 the
 * glue must have advanced epc past the ebreak, on x86_64 and
 * aarch64 the saved program counter already points past it.
 * If resume were broken this program would re-enter the
 * callback forever instead of printing EXC-OK. */
#include "tinycplat.h"

static volatile int seen;
static volatile int got_reason;
static volatile unsigned calls;

static int on_exc(enum tinycplat_exc_reason reason,
                  struct tinycplat_regs *frame, void *ctx)
{
    (void)frame; (void)ctx;
    got_reason = (int)reason;
    seen = 1;
    calls++;
    return 0;
}

int main(void)
{
    struct tinycplat_irq_options opts;

    tinycplat_console_bringup(0);
    opts.timer_hz = 0;
    opts.controller = 0;
    opts.enable_on_finish = 0;  /* exceptions need no IRQ enable */
    opts.tick_fn = 0;
    opts.tick_ctx = 0;
    if (tinycplat_irq_bringup(&opts))
        return 31;
    tinycplat_exc_register(on_exc, 0);
    tinycplat_breakpoint();
    if (!seen)
        return 32;
    if (got_reason != TINYCPLAT_EXC_BREAKPOINT)
        return 33;
    if (calls != 1)
        return 34;      /* resumed into the breakpoint again */
    tinycplat_puts("EXC-OK reason=");
    tinycplat_print_dec(got_reason);
    tinycplat_puts("\n");
    return 0;
}
