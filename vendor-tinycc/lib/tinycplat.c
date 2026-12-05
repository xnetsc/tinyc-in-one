/* Platform library for cpu-only (flat) targets: the common core.
 *
 * libtinycplat.a is built from this file and its per-architecture
 * companions (tinycplat-x86_64.c/.s, tinycplat-aarch64.c/.s,
 * tinycplat-riscv64.c/.s).  Every flat link joins the archive
 * ahead of libtcc1.a with the usual archive rule: only the
 * members a program references are extracted.
 *
 * This file holds what is not architecture: the one shared state
 * object both interface layers work on, the handler registration
 * tables, the dispatch core the per-architecture glue calls into,
 * the default exception disposition (serial dump + halt) and the
 * convenience layer.  Per-architecture files provide the machine
 * operations (layer 1) and the glue that enters the dispatchers
 * declared here:
 *
 *   int  __tinycplat_common_irq(irq, frame)
 *   int  __tinycplat_common_exc(reason, frame)
 *   void __tinycplat_exc_default(reason, frame)   - never returns
 *   int  __tinycplat_tick(irq, frame, ctx)        - timer wrapper
 *
 * and consume these hooks the architecture provides:
 *
 *   void __tinycplat_timer_rearm(void)  - restart the tick period
 *   void __tinycplat_dump_arch(struct tinycplat_regs *)
 *                                       - dump arch frame fields
 */

#include "tinycplat.h"
#include "tinycplat-internal.h"

struct tinycplat_state tinycplat_state;

struct tinycplat_state *tinycplat_get_state(void)
{
    return &tinycplat_state;
}

/* ---------------------------------------------------------------- */
/* registration                                                      */

int tinycplat_irq_register(int irq, tinycplat_irq_handler fn, void *ctx)
{
    struct tinycplat_state *st = &tinycplat_state;
    int i, free_slot = -1;
    for (i = 0; i < TINYCPLAT_IRQ_SLOTS; i++) {
        if (st->irqs[i].fn && st->irqs[i].irq == irq) {
            st->irqs[i].fn = fn;
            st->irqs[i].ctx = ctx;
            return 0;
        }
        if (!st->irqs[i].fn && free_slot < 0)
            free_slot = i;
    }
    if (free_slot < 0)
        return -1;
    st->irqs[free_slot].irq = irq;
    st->irqs[free_slot].fn = fn;
    st->irqs[free_slot].ctx = ctx;
    return 0;
}

int tinycplat_irq_unregister(int irq)
{
    struct tinycplat_state *st = &tinycplat_state;
    int i;
    for (i = 0; i < TINYCPLAT_IRQ_SLOTS; i++)
        if (st->irqs[i].fn && st->irqs[i].irq == irq) {
            st->irqs[i].fn = 0;
            st->irqs[i].ctx = 0;
            return 0;
        }
    return -1;
}

tinycplat_irq_handler tinycplat_irq_lookup(int irq, void **ctx_out)
{
    struct tinycplat_state *st = &tinycplat_state;
    int i;
    for (i = 0; i < TINYCPLAT_IRQ_SLOTS; i++)
        if (st->irqs[i].fn && st->irqs[i].irq == irq) {
            if (ctx_out)
                *ctx_out = st->irqs[i].ctx;
            return st->irqs[i].fn;
        }
    return 0;
}

void tinycplat_exc_register(tinycplat_exc_handler fn, void *ctx)
{
    tinycplat_state.exc_fn = fn;
    tinycplat_state.exc_ctx = ctx;
}

/* ---------------------------------------------------------------- */
/* MMIO (layer 1, architecture neutral)                              */

uint8_t tinycplat_mmio_read8(unsigned long addr)
{ return *(volatile uint8_t *)addr; }
uint16_t tinycplat_mmio_read16(unsigned long addr)
{ return *(volatile uint16_t *)addr; }
uint32_t tinycplat_mmio_read32(unsigned long addr)
{ return *(volatile uint32_t *)addr; }
uint64_t tinycplat_mmio_read64(unsigned long addr)
{ return *(volatile uint64_t *)addr; }
void tinycplat_mmio_write8(unsigned long addr, uint8_t v)
{ *(volatile uint8_t *)addr = v; }
void tinycplat_mmio_write16(unsigned long addr, uint16_t v)
{ *(volatile uint16_t *)addr = v; }
void tinycplat_mmio_write32(unsigned long addr, uint32_t v)
{ *(volatile uint32_t *)addr = v; }
void tinycplat_mmio_write64(unsigned long addr, uint64_t v)
{ *(volatile uint64_t *)addr = v; }

/* ---------------------------------------------------------------- */
/* dispatch core (entered from the per-architecture glue)            */

/* Returns 0 when a registered handler handled the interrupt,
 * nonzero when it did not (no handler, or the handler said so);
 * the caller completes the interrupt with the controller either
 * way - an uncompleted interrupt would wedge it - and the miss
 * is recorded here, by number, as the default path requires. */
int __tinycplat_common_irq(int irq, struct tinycplat_regs *frame)
{
    void *ctx = 0;
    tinycplat_irq_handler fn = tinycplat_irq_lookup(irq, &ctx);
    int r;
    if (!fn) {
        tinycplat_state.unhandled_irqs++;
        tinycplat_state.last_unhandled_irq = irq;
        return 1;
    }
    r = fn(irq, frame, ctx);
    if (r != 0) {
        tinycplat_state.unhandled_irqs++;
        tinycplat_state.last_unhandled_irq = irq;
    }
    return r;
}

static const char *const __tinycplat_reason_names[] = {
    "unknown", "divide-error", "debug", "breakpoint", "overflow",
    "bound-range", "invalid-opcode", "device-not-available",
    "double-fault", "segment-not-present", "stack-fault",
    "general-protection", "page-fault", "fpu-error",
    "alignment-check", "machine-check", "simd-fp",
    "instruction-abort", "data-abort", "misaligned",
    "illegal-instruction", "syscall", "serror"
};

const char *__tinycplat_reason_name(enum tinycplat_exc_reason reason)
{
    if (reason < 0 || reason > TINYCPLAT_EXC_SERROR)
        return "unknown";
    return __tinycplat_reason_names[reason];
}

/* Default exception disposition: dump the frame on the serial
 * console and halt.  Never returns. */
void __tinycplat_exc_default(enum tinycplat_exc_reason reason,
                             struct tinycplat_regs *frame)
{
    tinycplat_irq_disable();
    tinycplat_puts("\ntinycplat: unhandled exception: ");
    tinycplat_puts(__tinycplat_reason_name(reason));
    tinycplat_puts("\n");
    __tinycplat_dump_arch(frame);
    tinycplat_puts("tinycplat: halted\n");
    for (;;)
        tinycplat_cpu_halt();
}

/* Returns 0 when the registered exception handler handled the
 * exception (resume with the edited frame).  Anything else goes
 * to the default disposition, which does not return. */
int __tinycplat_common_exc(enum tinycplat_exc_reason reason,
                           struct tinycplat_regs *frame)
{
    tinycplat_state.exc_count++;
    if (tinycplat_state.exc_fn) {
        int r = tinycplat_state.exc_fn(reason, frame,
                                       tinycplat_state.exc_ctx);
        if (r == 0)
            return 0;
    }
    __tinycplat_exc_default(reason, frame);
    return -1; /* not reached */
}

/* The library's own timer handler: count the tick, re-arm the
 * hardware, then run the user's tick callback if one is set.
 * Registered for TINYCPLAT_IRQ_TIMER by tinycplat_timer_arm. */
int __tinycplat_tick(int irq, struct tinycplat_regs *frame, void *ctx)
{
    (void)irq; (void)ctx;
    tinycplat_state.tick_count++;
    __tinycplat_timer_rearm();
    if (tinycplat_state.tick_fn)
        return tinycplat_state.tick_fn(irq, frame,
                                       tinycplat_state.tick_ctx);
    return 0;
}

/* ---------------------------------------------------------------- */
/* convenience layer (layer 2) - built on layer 1 only               */

int tinycplat_console_bringup(const struct tinycplat_console_options *opts)
{
    unsigned baud = 115200;
    if (opts && opts->baud)
        baud = opts->baud;
    if (!(tinycplat_state.flags & TINYCPLAT_F_SERIAL))
        tinycplat_serial_init_raw(baud);
    return 0;
}

void tinycplat_puts(const char *s)
{
    while (*s) {
        if (*s == '\n')
            tinycplat_serial_putc('\r');
        tinycplat_serial_putc(*s++);
    }
}

void tinycplat_serial_write(const char *s, unsigned long n)
{
    while (n--)
        tinycplat_serial_putc(*s++);
}

void tinycplat_print_hex(uint64_t v)
{
    char buf[17];
    int i = 16;
    buf[i] = 0;
    if (!v)
        buf[--i] = '0';
    while (v) {
        unsigned d = (unsigned)(v & 0xf);
        buf[--i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v >>= 4;
    }
    tinycplat_puts("0x");
    tinycplat_puts(buf + i);
}

void tinycplat_print_dec(long v)
{
    char buf[24];
    int i = 23, neg = 0;
    unsigned long u;
    buf[i] = 0;
    if (v < 0) { neg = 1; u = (unsigned long)(-(v + 1)) + 1; }
    else u = (unsigned long)v;
    if (!u)
        buf[--i] = '0';
    while (u) {
        buf[--i] = (char)('0' + (u % 10));
        u /= 10;
    }
    if (neg)
        buf[--i] = '-';
    tinycplat_puts(buf + i);
}

/* Interrupt subsystem bring-up.  Each step is skipped when the
 * shared state says it is already done - by an earlier call or
 * by the user's own layer-1 work - and values the user preset
 * through layer 1 (timer rate, device bases, registered
 * handlers) are read as they stand, never reset. */
int tinycplat_irq_bringup(const struct tinycplat_irq_options *opts)
{
    struct tinycplat_state *st = &tinycplat_state;
    unsigned hz = 0;
    int enable = 1;

    if (opts) {
        hz = opts->timer_hz;
        enable = opts->enable_on_finish;
        if (opts->controller != 0)
            return -1; /* only the arch default controller here */
        if (opts->tick_fn) {
            st->tick_fn = opts->tick_fn;
            st->tick_ctx = opts->tick_ctx;
        }
    }
    if (!hz)
        hz = st->timer_hz;      /* a layer-1 preset wins */
    if (!hz)
        hz = 100;               /* the documented default */

    if (!(st->flags & TINYCPLAT_F_VECTORS))
        tinycplat_vectors_install();
    if (!(st->flags & TINYCPLAT_F_CONTROLLER))
        tinycplat_controller_init();
    if (!(st->flags & TINYCPLAT_F_TIMER))
        tinycplat_timer_arm(hz);
    if (enable) {
        tinycplat_irq_enable();
        st->flags |= TINYCPLAT_F_IRQ_ON;
    }
    return 0;
}
