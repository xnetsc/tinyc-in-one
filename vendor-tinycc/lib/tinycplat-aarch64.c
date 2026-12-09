/* tinycplat aarch64: layer-1 machine operations and the C side
 * of the interrupt/exception glue.
 *
 * The vector table and its entries live in
 * tinycplat-aarch64-vectors.s (generated); they normalise every
 * hardware transfer into struct tinycplat_regs and call
 * __tinycplat_a64_dispatch below.  The primitive operations
 * live in tinycplat-aarch64-ops.s.  Everything here is plain C
 * over those primitives.
 */

#include "tinycplat.h"
#include "tinycplat-internal.h"

extern char __tinycplat_a64_vectors[];
uint64_t __tinycplat_daif_read(void);
void __tinycplat_daif_write(uint64_t v);
uint64_t __tinycplat_cpacr_el1_read(void);
void __tinycplat_cpacr_el1_write(uint64_t v);
void __tinycplat_cntp_cval_write(uint64_t v);
void __tinycplat_tlbi_vae1(uint64_t va);
void __tinycplat_dc_civac(unsigned long addr);
void __tinycplat_dc_cvac(unsigned long addr);
void __tinycplat_dc_ivac(unsigned long addr);
void __tinycplat_ic_ivau(unsigned long addr);

/* state.arch[] slots used by this file:
 *   [1] timer interval in counter ticks for the armed rate
 * state.ctrl_base = GIC distributor, state.ctrl_base2 = GIC CPU
 * interface (defaults are the qemu virt addresses).
 */

/* ---------------------------------------------------------------- */
/* interrupt flag (DAIF)                                             */

void tinycplat_irq_enable(void)
{
    __tinycplat_daif_write(__tinycplat_daif_read() & ~0xC0ul);
}

void tinycplat_irq_disable(void)
{
    __tinycplat_daif_write(__tinycplat_daif_read() | 0xC0ul);
}

int tinycplat_irq_is_enabled(void)
{
    return !(__tinycplat_daif_read() & 0x80);
}

/* ---------------------------------------------------------------- */
/* vectors                                                           */

void tinycplat_vectors_install(void)
{
    /* FP/SIMD is part of the compiled-C machine contract:
     * the compiler's variadic prologues store q0-q7 and its
     * float code uses the FP registers, so EL1 access must
     * not trap.  CPACR_EL1.FPEN = 0b11 (no trapping) is set
     * here, with the rest of the entry state. */
    __tinycplat_cpacr_el1_write(__tinycplat_cpacr_el1_read() |
                                (3ul << 20));
    tinycplat_vbar_el1_write((uint64_t)(unsigned long)__tinycplat_a64_vectors);
    tinycplat_state.flags |= TINYCPLAT_F_VECTORS;
}

/* ---------------------------------------------------------------- */
/* dispatch (called from the entry glue with the normalised frame)   */

#define A64_KIND_SYNC    0
#define A64_KIND_IRQ     1
#define A64_KIND_FIQ     2
#define A64_KIND_SERROR  3
#define A64_KIND_DEFAULT 4

static enum tinycplat_exc_reason __tinycplat_a64_reason(uint64_t esr)
{
    uint64_t ec = (esr >> 26) & 0x3F;
    switch (ec) {
    case 0x07: return TINYCPLAT_EXC_FPU_ERROR;       /* FP/SIMD trap */
    case 0x15: return TINYCPLAT_EXC_SYSCALL;         /* SVC (AArch64) */
    case 0x20: return TINYCPLAT_EXC_INSTRUCTION_ABORT;
    case 0x21: return TINYCPLAT_EXC_INSTRUCTION_ABORT;
    case 0x22: return TINYCPLAT_EXC_MISALIGNED;      /* PC alignment */
    case 0x24: return TINYCPLAT_EXC_DATA_ABORT;
    case 0x25: return TINYCPLAT_EXC_DATA_ABORT;
    case 0x26: return TINYCPLAT_EXC_MISALIGNED;      /* SP alignment */
    case 0x28: return TINYCPLAT_EXC_FPU_ERROR;       /* FP exception */
    case 0x2C: return TINYCPLAT_EXC_FPU_ERROR;
    case 0x2F: return TINYCPLAT_EXC_SERROR;
    case 0x30:                                           /* breakpoint */
    case 0x31:
    case 0x3C: return TINYCPLAT_EXC_BREAKPOINT;      /* BRK (AArch64) */
    case 0x32:                                           /* step/watch */
    case 0x33:
    case 0x34:
    case 0x35: return TINYCPLAT_EXC_DEBUG;
    case 0x3A: return TINYCPLAT_EXC_ILLEGAL_INSTRUCTION;
    default:   return TINYCPLAT_EXC_UNKNOWN;
    }
}

void __tinycplat_a64_dispatch(struct tinycplat_regs *f, int kind)
{
    if (kind == A64_KIND_IRQ || kind == A64_KIND_FIQ) {
        uint32_t iar = tinycplat_gic_ack();
        int irq = (int)(iar & 0x3FF);
        if (irq < 1020) {
            __tinycplat_common_irq(irq, f);
            tinycplat_gic_eoi(iar);
        }
        return;
    }
    if (kind == A64_KIND_SYNC) {
        enum tinycplat_exc_reason reason = __tinycplat_a64_reason(f->esr);
        if (reason == TINYCPLAT_EXC_BREAKPOINT)
            f->elr += 4; /* resume past the brk, like x86 int3 */
        __tinycplat_common_exc(reason, f);
        return;
    }
    if (kind == A64_KIND_SERROR) {
        __tinycplat_common_exc(TINYCPLAT_EXC_SERROR, f);
        return;
    }
    __tinycplat_common_exc(TINYCPLAT_EXC_UNKNOWN, f);
}

/* ---------------------------------------------------------------- */
/* GICv2                                                             */

static unsigned long __tinycplat_gicd_base(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->ctrl_base)
        st->ctrl_base = 0x08000000ul;
    return st->ctrl_base;
}

static unsigned long __tinycplat_gicc_base(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->ctrl_base2)
        st->ctrl_base2 = 0x08010000ul;
    return st->ctrl_base2;
}

uint32_t tinycplat_gicd_read(unsigned reg)
{
    return tinycplat_mmio_read32(__tinycplat_gicd_base() + reg);
}

void tinycplat_gicd_write(unsigned reg, uint32_t v)
{
    tinycplat_mmio_write32(__tinycplat_gicd_base() + reg, v);
}

uint32_t tinycplat_gicc_read(unsigned reg)
{
    return tinycplat_mmio_read32(__tinycplat_gicc_base() + reg);
}

void tinycplat_gicc_write(unsigned reg, uint32_t v)
{
    tinycplat_mmio_write32(__tinycplat_gicc_base() + reg, v);
}

void tinycplat_gic_enable_intid(int intid, int on)
{
    unsigned long reg = (on ? 0x100 : 0x180) + (unsigned)(intid / 32) * 4;
    tinycplat_gicd_write(reg, 1u << (intid & 31));
}

void tinycplat_gic_set_priority(int intid, unsigned prio)
{
    unsigned long reg = 0x400 + (unsigned)(intid / 4) * 4;
    unsigned shift = (unsigned)(intid & 3) * 8;
    uint32_t v = tinycplat_gicd_read(reg);
    v = (v & ~(0xFFu << shift)) | ((uint32_t)(prio & 0xFF) << shift);
    tinycplat_gicd_write(reg, v);
}

void tinycplat_gic_set_target(int intid, unsigned cpu_mask)
{
    unsigned long reg = 0x800 + (unsigned)(intid / 4) * 4;
    unsigned shift = (unsigned)(intid & 3) * 8;
    uint32_t v = tinycplat_gicd_read(reg);
    v = (v & ~(0xFFu << shift)) | ((uint32_t)(cpu_mask & 0xFF) << shift);
    tinycplat_gicd_write(reg, v);
}

uint32_t tinycplat_gic_ack(void)
{
    return tinycplat_gicc_read(0x00C); /* ICCIAR */
}

void tinycplat_gic_eoi(uint32_t iar)
{
    tinycplat_gicc_write(0x010, iar); /* ICCEOIR */
}

static void __tinycplat_gic_init(void)
{
    unsigned n, i;
    /* In a peer seat (the bootinfo carries a peer
     * descriptor) the distributor is shared with the
     * service OS: its SPI banks belong to their per-line
     * owners and its control register is not this side's
     * to toggle.  This side's bring-up then covers only
     * its own machinery - the CPU interface and this
     * CPU's banked PPI/SGI bank - and leaves every SPI
     * exactly as its owner set it.  A solo seat keeps the
     * full reset: there the flat program owns the whole
     * machine, the distributor included. */
    const struct tinycplat_bootinfo *bi = tinycplat_bootinfo();
    int peer_seat = bi && bi->peer_desc;
    if (!peer_seat) {
        tinycplat_gicd_write(0x000, 0);                 /* CTLR: off */
        n = (tinycplat_gicd_read(0x004) & 0x1F) + 1;    /* ITLines */
        for (i = 1; i < n; i++) {
            tinycplat_gicd_write(0x180 + i * 4, 0xFFFFFFFFu); /* disable */
            tinycplat_gicd_write(0x280 + i * 4, 0);           /* pending */
        }
    }
    tinycplat_gicd_write(0x180, 0xFFFFFFFFu);  /* PPIs off */
    tinycplat_gicd_write(0x280, 0);            /* SGIs off */
    tinycplat_gicc_write(0x004, 0xFF);         /* PMR */
    tinycplat_gicc_write(0x000, 1);            /* CPU CTLR */
    if (!peer_seat)
        tinycplat_gicd_write(0x000, 1);        /* CTLR: on */
}

/* ---------------------------------------------------------------- */
/* controller / timer (the layer-1 faces both layers share)          */

void tinycplat_controller_init(void)
{
    __tinycplat_gic_init();
    tinycplat_state.flags |= TINYCPLAT_F_CONTROLLER;
}

void tinycplat_irq_line_enable(int irq, int on)
{
    if (irq < 0 || irq >= 1020)
        return;
    if (on)
        tinycplat_gic_set_priority(irq, 0xA0);
    tinycplat_gic_enable_intid(irq, on);
}

void tinycplat_timer_arm(unsigned hz)
{
    struct tinycplat_state *st = &tinycplat_state;
    uint64_t ticks;
    if (!hz)
        return;
    if (!tinycplat_irq_lookup(TINYCPLAT_IRQ_TIMER, 0))
        tinycplat_irq_register(TINYCPLAT_IRQ_TIMER, __tinycplat_tick, 0);
    ticks = tinycplat_cntfrq() / hz;
    if (!ticks)
        ticks = 1;
    st->arch[1] = ticks;
    st->timer_divisor = (uint32_t)ticks;
    st->timer_hz = hz;
    tinycplat_cntp_tval_write((uint32_t)ticks);
    tinycplat_cntp_ctl_write(1); /* enable, unmasked */
    tinycplat_gic_enable_intid(TINYCPLAT_IRQ_TIMER, 1);
    st->flags |= TINYCPLAT_F_TIMER;
}

void tinycplat_timer_stop(void)
{
    tinycplat_cntp_ctl_write(2); /* masked */
    tinycplat_state.flags &= ~TINYCPLAT_F_TIMER;
}

void __tinycplat_timer_rearm(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    /* The physical timer is one-shot: restarting from the
     * counter keeps the phase when the handler ran late. */
    __tinycplat_cntp_cval_write(tinycplat_cntpct() + st->arch[1]);
}

/* ---------------------------------------------------------------- */
/* PL011 serial                                                      */

static unsigned long __tinycplat_serial_base(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->serial_base)
        st->serial_base = 0x09000000ul;
    return st->serial_base;
}

unsigned tinycplat_serial_reg_read(unsigned reg)
{
    return tinycplat_mmio_read32(__tinycplat_serial_base() + reg);
}

void tinycplat_serial_reg_write(unsigned reg, unsigned v)
{
    tinycplat_mmio_write32(__tinycplat_serial_base() + reg, v);
}

void tinycplat_serial_init_raw(unsigned baud)
{
    unsigned long b = __tinycplat_serial_base();
    uint64_t clk = 24000000; /* qemu virt PL011 reference clock */
    uint64_t div;
    tinycplat_mmio_write32(b + 0x030, 0);        /* CR: off */
    if (baud) {
        div = (clk * 4 + baud / 2) / baud;       /* 16x oversample */
        tinycplat_mmio_write32(b + 0x024, (uint32_t)(div / 64));  /* IBRD */
        tinycplat_mmio_write32(b + 0x028, (uint32_t)(div % 64));  /* FBRD */
    }
    tinycplat_mmio_write32(b + 0x02C, 0x70);     /* LCR_H: 8N1, FIFO */
    tinycplat_mmio_write32(b + 0x038, 0);        /* IMSC: none */
    tinycplat_mmio_write32(b + 0x030, 0x301);    /* CR: on, TX, RX */
    tinycplat_state.flags |= TINYCPLAT_F_SERIAL;
}

void tinycplat_serial_putc(char ch)
{
    unsigned long b = __tinycplat_serial_base();
    while (tinycplat_mmio_read32(b + 0x018) & 0x20) /* TXFF */
        ;
    tinycplat_mmio_write32(b + 0x000, (uint32_t)(uint8_t)ch);
}

int tinycplat_serial_getc(void)
{
    unsigned long b = __tinycplat_serial_base();
    if (tinycplat_mmio_read32(b + 0x018) & 0x10) /* RXFE */
        return -1;
    return (int)(tinycplat_mmio_read32(b) & 0xFF);
}

/* ---------------------------------------------------------------- */
/* cache / TLB maintenance ranges                                    */

#define A64_LINE 64ul

void tinycplat_dcache_clean_range(unsigned long addr, unsigned long n)
{
    unsigned long a = addr & ~(A64_LINE - 1), end = addr + n;
    for (; a < end; a += A64_LINE)
        __tinycplat_dc_cvac(a);
    tinycplat_dsb();
}

void tinycplat_dcache_inval_range(unsigned long addr, unsigned long n)
{
    /* DC IVAC's encoding (S1_0_C7_C6_0) is an EL2-and-above
     * form: at EL1 it is UNDEFINED and traps.  The EL1 form
     * of invalidate-by-VA is DC CIVAC (clean + invalidate),
     * which is also the safe superset for a DMA consumer:
     * lines dirtied by the CPU are written back before the
     * invalidate drops them, never silently discarded. */
    unsigned long a = addr & ~(A64_LINE - 1), end = addr + n;
    for (; a < end; a += A64_LINE)
        __tinycplat_dc_civac(a);
    tinycplat_dsb();
}

void tinycplat_tlb_flush_page(unsigned long addr)
{
    __tinycplat_tlbi_vae1(addr >> 12);
    tinycplat_dsb();
    tinycplat_isb();
}

/* ---------------------------------------------------------------- */
/* exception frame dump (serial), used by the default disposition    */

static void __tinycplat_dump_reg(const char *name, uint64_t v)
{
    tinycplat_puts("  ");
    tinycplat_puts(name);
    tinycplat_puts(" = ");
    tinycplat_print_hex(v);
    tinycplat_puts("\n");
}

void __tinycplat_dump_arch(struct tinycplat_regs *f)
{
    int i;
    char name[4];
    name[0] = 'x'; name[3] = 0;
    __tinycplat_dump_reg("elr", f->elr);
    __tinycplat_dump_reg("spsr", f->spsr);
    __tinycplat_dump_reg("esr", f->esr);
    __tinycplat_dump_reg("far", f->far);
    __tinycplat_dump_reg("sp", f->sp);
    for (i = 0; i <= 30; i++) {
        if (i < 10) { name[1] = (char)('0' + i); name[2] = 0; }
        else { name[1] = (char)('0' + i / 10);
               name[2] = (char)('0' + i % 10); }
        __tinycplat_dump_reg(name, f->x[i]);
    }
}
