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
/* boot handoff (the pointer the start shim captured)              */

/* Set by the flat start shim from the entry's first argument
 * and defined strongly in flatstart.o.  The definition here
 * is weak: a payload that brings its own entry shim (and so
 * does not link the flat start) still links, and reads "no
 * handoff" - the accessors validate the pointer before
 * handing it out, exactly as they treat a loader that
 * passed an unrelated value.  The shim validates the
 * argument at capture (in the loader's regime, where the
 * address is reachable) and stores 0 for anything that
 * fails the check below, so the dereference here only ever
 * touches a validated handoff - an accessor may run in a
 * context that cannot reach an unvalidated address at all
 * (a guest under a stage-2 window; round 196).  The
 * validation here is kept as the second line of defence
 * and must mirror the shim's. */
void *__tinycplat_bootinfo_ptr __attribute__((weak));

static const struct tinycplat_bootinfo *__tinycplat_bootinfo_cache;
static int __tinycplat_bootinfo_tried;

const struct tinycplat_bootinfo *tinycplat_bootinfo(void)
{
    const struct tinycplat_bootinfo *bi;
    if (__tinycplat_bootinfo_tried)
        return __tinycplat_bootinfo_cache;
    __tinycplat_bootinfo_tried = 1;
    bi = (const struct tinycplat_bootinfo *)__tinycplat_bootinfo_ptr;
    if (bi && bi->magic == TINYCPLAT_BOOTINFO_MAGIC
        && bi->version >= TINYCPLAT_BOOTINFO_VERSION
        && bi->variant <= TINYCPLAT_BOOT_UEFI)
        __tinycplat_bootinfo_cache = bi;
    return __tinycplat_bootinfo_cache;
}

const struct tinycplat_boot_mem *tinycplat_boot_memmap(uint64_t *count_out)
{
    const struct tinycplat_bootinfo *bi = tinycplat_bootinfo();
    if (count_out)
        *count_out = 0;
    if (!bi || !(bi->flags & TINYCPLAT_BOOT_F_MEMMAP) || !bi->memmap)
        return 0;
    if (count_out)
        *count_out = bi->memmap_count;
    return (const struct tinycplat_boot_mem *)(uintptr_t)bi->memmap;
}

uint64_t tinycplat_boot_ram_bytes(void)
{
    uint64_t n = 0, total = 0, i;
    const struct tinycplat_boot_mem *mm = tinycplat_boot_memmap(&n);
    if (!mm)
        return 0;
    for (i = 0; i < n; i++)
        if (mm[i].type == TINYCPLAT_MEM_USABLE)
            total += mm[i].length;
    return total;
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

/* ---------------------------------------------------------------- */
/* compiler-runtime basics                                           */
/*                                                                   */
/* The compiler's own runtime (libtcc1's __va_arg object, and       */
/* the code the compiler emits for block copies) references         */
/* memcpy and abort, and ordinary C expects the mem* family to      */
/* simply exist.  The flat world has no libc to provide them,       */
/* so the platform core does - byte-wise, correct on every          */
/* architecture, speed not the point.  The mem* definitions are     */
/* weak: a payload that carries its own spellings (the custody      */
/* payloads do - their lineage's core had none) links its own       */
/* and the core's stay unclaimed, the same override shape as        */
/* the bootinfo pointer above.  abort() reports on the              */
/* serial console and halts; there is nothing to unwind to.         */
/* ---------------------------------------------------------------- */

__attribute__((weak)) void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    size_t i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
    return dst;
}

__attribute__((weak)) void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    size_t i;
    if (d == s)
        return dst;
    if (d < s) {
        for (i = 0; i < n; i++)
            d[i] = s[i];
    } else {
        for (i = n; i > 0; i--)
            d[i - 1] = s[i - 1];
    }
    return dst;
}

__attribute__((weak)) void *memset(void *dst, int c, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    size_t i;
    for (i = 0; i < n; i++)
        d[i] = (unsigned char)c;
    return dst;
}

__attribute__((weak)) int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    size_t i;
    for (i = 0; i < n; i++)
        if (x[i] != y[i])
            return x[i] < y[i] ? -1 : 1;
    return 0;
}

void abort(void)
{
    tinycplat_puts("tinycplat: abort()\n");
    for (;;)
        tinycplat_cpu_halt();
}
