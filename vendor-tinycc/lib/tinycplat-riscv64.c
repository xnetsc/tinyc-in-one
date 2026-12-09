/* tinycplat riscv64: layer-1 machine operations and the C side
 * of the trap glue.
 *
 * The trap entry lives in tinycplat-riscv64-trap.s; it swaps sp
 * with mscratch (which vectors_install parks on the library's
 * frame area), normalises every trap into struct tinycplat_regs
 * and calls __tinycplat_rv_dispatch below.  The CSR primitives
 * live in tinycplat-riscv64-ops.s.  Everything here is plain C
 * over those primitives.
 */

#include "tinycplat.h"
#include "tinycplat-internal.h"

extern char __tinycplat_rv_trap[];
extern char __tinycplat_rv_frame_area[];
void __tinycplat_mscratch_write(uint64_t v);

/* state.arch[] slots used by this file:
 *   [0] PLIC M-mode context id for this hart (set at init)
 *   [1] timer interval in CLINT ticks for the armed rate
 * state.ctrl_base = CLINT, state.ctrl_base2 = PLIC (defaults
 * are the qemu virt addresses).
 */

#define RV_MSTATUS_MIE  (1ul << 3)
#define RV_MSTATUS_FS   (3ul << 13)   /* FS field: 00 off, else on */
#define RV_MIE_MSIE     (1ul << 3)
#define RV_MIE_MTIE     (1ul << 7)
#define RV_MIE_MEIE     (1ul << 11)

/* ---------------------------------------------------------------- */
/* interrupt flag                                                    */

void tinycplat_irq_enable(void)
{
    tinycplat_mstatus_write(tinycplat_mstatus_read() | RV_MSTATUS_MIE);
}

void tinycplat_irq_disable(void)
{
    tinycplat_mstatus_write(tinycplat_mstatus_read() & ~RV_MSTATUS_MIE);
}

int tinycplat_irq_is_enabled(void)
{
    return !!(tinycplat_mstatus_read() & RV_MSTATUS_MIE);
}

/* ---------------------------------------------------------------- */
/* vectors                                                           */

void tinycplat_vectors_install(void)
{
    /* FP is part of the compiled-C machine contract: the
     * compiler's variadic prologues and float code use the
     * FP registers, so mstatus.FS must not be Off.  Set FS
     * to Initial (01) here, with the rest of the entry
     * state. */
    tinycplat_mstatus_write(
        (tinycplat_mstatus_read() & ~RV_MSTATUS_FS) | (1ul << 13));
    __tinycplat_mscratch_write(
        (uint64_t)(unsigned long)__tinycplat_rv_frame_area);
    tinycplat_mtvec_write((uint64_t)(unsigned long)__tinycplat_rv_trap);
    tinycplat_state.flags |= TINYCPLAT_F_VECTORS;
}

/* ---------------------------------------------------------------- */
/* dispatch (called from the trap glue with the normalised frame)    */

static enum tinycplat_exc_reason __tinycplat_rv_reason(uint64_t cause)
{
    switch (cause) {
    case 0:  return TINYCPLAT_EXC_MISALIGNED;      /* instr addr */
    case 1:  return TINYCPLAT_EXC_INSTRUCTION_ABORT;
    case 2:  return TINYCPLAT_EXC_ILLEGAL_INSTRUCTION;
    case 3:  return TINYCPLAT_EXC_BREAKPOINT;
    case 4:  return TINYCPLAT_EXC_MISALIGNED;      /* load addr */
    case 5:  return TINYCPLAT_EXC_DATA_ABORT;      /* load access */
    case 6:  return TINYCPLAT_EXC_MISALIGNED;      /* store addr */
    case 7:  return TINYCPLAT_EXC_DATA_ABORT;      /* store access */
    case 8: case 9: case 11:
             return TINYCPLAT_EXC_SYSCALL;         /* ecall U/S/M */
    case 12: return TINYCPLAT_EXC_INSTRUCTION_ABORT; /* instr page */
    case 13: return TINYCPLAT_EXC_PAGE_FAULT;      /* load page */
    case 15: return TINYCPLAT_EXC_PAGE_FAULT;      /* store page */
    default: return TINYCPLAT_EXC_UNKNOWN;
    }
}

void __tinycplat_rv_dispatch(struct tinycplat_regs *f)
{
    uint64_t cause = f->cause;
    if (cause >> 63) {
        uint64_t code = cause & 0xFFul;
        int irq;
        if (code == 11) {
            /* machine external: the PLIC decides the number */
            int ctx = (int)tinycplat_state.arch[0];
            irq = tinycplat_plic_claim(ctx);
            if (irq) {
                __tinycplat_common_irq(irq, f);
                tinycplat_plic_complete(ctx, irq);
            }
            return;
        }
        /* local interrupts are numbered 0x1000 + cause code */
        irq = 0x1000 + (int)code;
        __tinycplat_common_irq(irq, f);
        return;
    }
    if (cause == 3)
        f->epc += 4; /* resume past the ebreak, like x86 int3 */
    __tinycplat_common_exc(__tinycplat_rv_reason(cause), f);
}

/* ---------------------------------------------------------------- */
/* CLINT (base in state.ctrl_base)                                   */

static unsigned long __tinycplat_clint_base(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->ctrl_base)
        st->ctrl_base = 0x02000000ul;
    return st->ctrl_base;
}

uint64_t tinycplat_clint_mtime(void)
{
    return tinycplat_mmio_read64(__tinycplat_clint_base() + 0xBFF8);
}

void tinycplat_clint_set_mtimecmp(uint64_t v)
{
    /* hart 0's mtimecmp; the library runs on the boot hart */
    tinycplat_mmio_write64(__tinycplat_clint_base() + 0x4000, v);
}

uint64_t tinycplat_clint_mtimecmp(void)
{
    return tinycplat_mmio_read64(__tinycplat_clint_base() + 0x4000);
}

/* ---------------------------------------------------------------- */
/* PLIC (base in state.ctrl_base2)                                   */

static unsigned long __tinycplat_plic_base(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->ctrl_base2)
        st->ctrl_base2 = 0x0C000000ul;
    return st->ctrl_base2;
}

void tinycplat_plic_set_priority(int source, unsigned prio)
{
    tinycplat_mmio_write32(__tinycplat_plic_base() + source * 4, prio);
}

/* PLIC register layout (riscv-plic-spec): priorities at
 * 0x0 + 4*source, pending bits at 0x1000, enable bits per
 * context at 0x2000 + ctx*0x80, and per-context control
 * (threshold at +0, claim/complete at +4) at
 * 0x200000 + ctx*0x1000. */
void tinycplat_plic_enable(int ctx, int source, int on)
{
    unsigned long reg = __tinycplat_plic_base() + 0x2000
                      + (unsigned)ctx * 0x80 + (source / 32) * 4;
    uint32_t v = tinycplat_mmio_read32(reg);
    if (on)
        v |= 1u << (source & 31);
    else
        v &= ~(1u << (source & 31));
    tinycplat_mmio_write32(reg, v);
}

void tinycplat_plic_set_threshold(int ctx, unsigned prio)
{
    tinycplat_mmio_write32(__tinycplat_plic_base() + 0x200000
                           + (unsigned)ctx * 0x1000, prio);
}

int tinycplat_plic_claim(int ctx)
{
    return (int)tinycplat_mmio_read32(__tinycplat_plic_base() + 0x200004
                                      + (unsigned)ctx * 0x1000);
}

void tinycplat_plic_complete(int ctx, int source)
{
    tinycplat_mmio_write32(__tinycplat_plic_base() + 0x200004
                           + (unsigned)ctx * 0x1000, (uint32_t)source);
}

static void __tinycplat_plic_init(void)
{
    unsigned long p = __tinycplat_plic_base();
    unsigned i;
    /* M-mode context of hart 0: contexts are numbered 2*hart
     * (M) and 2*hart+1 (S) on the qemu virt PLIC. */
    tinycplat_state.arch[0] = 0;
    for (i = 1; i < 128; i++)
        tinycplat_mmio_write32(p + i * 4, 0);   /* priorities off */
    tinycplat_plic_set_threshold(0, 0);
}

/* ---------------------------------------------------------------- */
/* controller / timer (the layer-1 faces both layers share)          */

void tinycplat_controller_init(void)
{
    __tinycplat_plic_init();
    tinycplat_state.flags |= TINYCPLAT_F_CONTROLLER;
}

void tinycplat_irq_line_enable(int irq, int on)
{
    if (irq == TINYCPLAT_IRQ_TIMER) {
        uint64_t mie = tinycplat_mie_read();
        tinycplat_mie_write(on ? mie | RV_MIE_MTIE : mie & ~RV_MIE_MTIE);
        return;
    }
    if (irq == TINYCPLAT_IRQ_MSOFTWARE) {
        uint64_t mie = tinycplat_mie_read();
        tinycplat_mie_write(on ? mie | RV_MIE_MSIE : mie & ~RV_MIE_MSIE);
        return;
    }
    if (irq > 0 && irq < 128) {
        int ctx = (int)tinycplat_state.arch[0];
        if (on) {
            tinycplat_plic_set_priority(irq, 1);
            tinycplat_plic_enable(ctx, irq, 1);
            tinycplat_mie_write(tinycplat_mie_read() | RV_MIE_MEIE);
        } else {
            tinycplat_plic_enable(ctx, irq, 0);
        }
    }
}

/* qemu virt CLINT ticks at 10 MHz. */
#define RV_CLINT_HZ 10000000ul

void tinycplat_timer_arm(unsigned hz)
{
    struct tinycplat_state *st = &tinycplat_state;
    uint64_t ticks;
    if (!hz)
        return;
    if (!tinycplat_irq_lookup(TINYCPLAT_IRQ_TIMER, 0))
        tinycplat_irq_register(TINYCPLAT_IRQ_TIMER, __tinycplat_tick, 0);
    ticks = RV_CLINT_HZ / hz;
    if (!ticks)
        ticks = 1;
    st->arch[1] = ticks;
    st->timer_divisor = (uint32_t)ticks;
    st->timer_hz = hz;
    tinycplat_clint_set_mtimecmp(tinycplat_clint_mtime() + ticks);
    tinycplat_mie_write(tinycplat_mie_read() | RV_MIE_MTIE);
    st->flags |= TINYCPLAT_F_TIMER;
}

void tinycplat_timer_stop(void)
{
    tinycplat_mie_write(tinycplat_mie_read() & ~RV_MIE_MTIE);
    tinycplat_state.flags &= ~TINYCPLAT_F_TIMER;
}

void __tinycplat_timer_rearm(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    uint64_t next = tinycplat_clint_mtimecmp() + st->arch[1];
    if (next <= tinycplat_clint_mtime())
        next = tinycplat_clint_mtime() + st->arch[1];
    tinycplat_clint_set_mtimecmp(next);
}

/* ---------------------------------------------------------------- */
/* NS16550 serial (byte-wide registers on qemu virt)                 */

static unsigned long __tinycplat_serial_base(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->serial_base)
        st->serial_base = 0x10000000ul;
    return st->serial_base;
}

unsigned tinycplat_serial_reg_read(unsigned reg)
{
    return tinycplat_mmio_read8(__tinycplat_serial_base() + reg);
}

void tinycplat_serial_reg_write(unsigned reg, unsigned v)
{
    tinycplat_mmio_write8(__tinycplat_serial_base() + reg, (uint8_t)v);
}

void tinycplat_serial_init_raw(unsigned baud)
{
    unsigned long b = __tinycplat_serial_base();
    uint16_t divisor = baud ? (uint16_t)(1843200 / baud) : 1;
    if (!divisor)
        divisor = 1;
    tinycplat_mmio_write8(b + 1, 0x00);          /* IER off */
    tinycplat_mmio_write8(b + 3, 0x80);          /* LCR DLAB */
    tinycplat_mmio_write8(b + 0, (uint8_t)(divisor & 0xFF));
    tinycplat_mmio_write8(b + 1, (uint8_t)(divisor >> 8));
    tinycplat_mmio_write8(b + 3, 0x03);          /* 8N1 */
    tinycplat_mmio_write8(b + 2, 0xC7);          /* FIFO on, clear */
    tinycplat_mmio_write8(b + 4, 0x0B);          /* DTR, RTS, OUT2 */
    tinycplat_state.flags |= TINYCPLAT_F_SERIAL;
}

void tinycplat_serial_putc(char ch)
{
    unsigned long b = __tinycplat_serial_base();
    while (!(tinycplat_mmio_read8(b + 5) & 0x20))
        ;
    tinycplat_mmio_write8(b, (uint8_t)ch);
}

int tinycplat_serial_getc(void)
{
    unsigned long b = __tinycplat_serial_base();
    if (!(tinycplat_mmio_read8(b + 5) & 0x01))
        return -1;
    return tinycplat_mmio_read8(b);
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
    __tinycplat_dump_reg("epc", f->epc);
    __tinycplat_dump_reg("cause", f->cause);
    __tinycplat_dump_reg("tval", f->tval);
    __tinycplat_dump_reg("status", f->status);
    __tinycplat_dump_reg("ra", f->ra);
    __tinycplat_dump_reg("sp", f->sp);
    __tinycplat_dump_reg("a0", f->a0);
    __tinycplat_dump_reg("a1", f->a1);
    __tinycplat_dump_reg("a2", f->a2);
    __tinycplat_dump_reg("a3", f->a3);
    __tinycplat_dump_reg("a4", f->a4);
    __tinycplat_dump_reg("a5", f->a5);
    __tinycplat_dump_reg("t0", f->t0);
    __tinycplat_dump_reg("t1", f->t1);
    __tinycplat_dump_reg("t2", f->t2);
    __tinycplat_dump_reg("s0", f->s0);
    __tinycplat_dump_reg("s1", f->s1);
}
