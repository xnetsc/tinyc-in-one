/* tinycplat x86_64: layer-1 machine operations and the C side of
 * the interrupt/exception glue.
 *
 * The entry stubs live in tinycplat-x86_64-vectors.s (generated);
 * they normalise every hardware transfer into struct
 * tinycplat_regs and call __tinycplat_x86_dispatch below.  The
 * primitive instruction wrappers live in
 * tinycplat-x86_64-ops.s.  Everything here is plain C over
 * those primitives.
 */

#include "tinycplat.h"
#include "tinycplat-internal.h"

extern const uint64_t __tinycplat_x86_vector_table[256];
uint16_t __tinycplat_read_cs(void);

/* state.arch[] slots used by this file:
 *   [0] LAPIC enabled flag
 *   [1] LAPIC timer ticks per second at divider 16 (calibrated)
 *   [2] timer mode: 1 = LAPIC, 2 = PIT channel 0
 *   [3] LAPIC timer initial count for the armed rate
 * state.ctrl_base  = master PIC command port (default 0x20)
 * state.ctrl_base2 = LAPIC base (default from the APIC MSR)
 */

#define APIC_MSR_BASE        0x1B
#define LAPIC_ID             0x20
#define LAPIC_EOI            0xB0
#define LAPIC_SVR            0xF0
#define LAPIC_LVT_TIMER      0x320
#define LAPIC_TIMER_DIV      0x3E0
#define LAPIC_TIMER_INIT     0x380
#define LAPIC_TIMER_CUR      0x390
#define LAPIC_TIMER_MASK     (1u << 16)
#define LAPIC_TIMER_PERIODIC (1u << 17)

#define PIT_HZ 1193182u

static int __tinycplat_lapic_present(void)
{
    uint32_t a, b, c, d;
    tinycplat_cpuid(1, 0, &a, &b, &c, &d);
    return (d >> 9) & 1;
}

/* ---------------------------------------------------------------- */
/* IDT                                                               */

static uint64_t __tinycplat_idt[512];

void tinycplat_idt_set(int vector, void *entry)
{
    uint64_t handler = (uint64_t)(unsigned long)entry;
    uint16_t cs = __tinycplat_read_cs();
    uint64_t *e = &__tinycplat_idt[vector * 2];
    e[0] = (handler & 0xFFFF)
         | ((uint64_t)cs << 16)
         | ((uint64_t)0x8E << 40)  /* present, DPL 0, interrupt gate */
         | (((handler >> 16) & 0xFFFF) << 48);
    e[1] = handler >> 32;
}

void *tinycplat_idt_get(int vector)
{
    uint64_t *e = &__tinycplat_idt[vector * 2];
    return (void *)(unsigned long)
        ((e[0] & 0xFFFF) | (((e[0] >> 48) & 0xFFFF) << 16)
         | (e[1] << 32));
}

void tinycplat_vectors_install(void)
{
    struct tinycplat_dtr dtr;
    int i;
    for (i = 0; i < 256; i++)
        tinycplat_idt_set(i,
            (void *)(unsigned long)__tinycplat_x86_vector_table[i]);
    dtr.limit = (uint16_t)(sizeof(__tinycplat_idt) - 1);
    dtr.base = (uint64_t)(unsigned long)__tinycplat_idt;
    tinycplat_lidt(&dtr);
    tinycplat_state.flags |= TINYCPLAT_F_VECTORS;
}

/* ---------------------------------------------------------------- */
/* dispatch (called from the common stub with the normalised frame)  */

static enum tinycplat_exc_reason __tinycplat_x86_reason(uint64_t v)
{
    switch (v) {
    case 0:  return TINYCPLAT_EXC_DIVIDE_ERROR;
    case 1:  return TINYCPLAT_EXC_DEBUG;
    case 3:  return TINYCPLAT_EXC_BREAKPOINT;
    case 4:  return TINYCPLAT_EXC_OVERFLOW;
    case 5:  return TINYCPLAT_EXC_BOUND_RANGE;
    case 6:  return TINYCPLAT_EXC_INVALID_OPCODE;
    case 7:  return TINYCPLAT_EXC_DEVICE_NOT_AVAILABLE;
    case 8:  return TINYCPLAT_EXC_DOUBLE_FAULT;
    case 11: return TINYCPLAT_EXC_SEGMENT_NOT_PRESENT;
    case 12: return TINYCPLAT_EXC_STACK_FAULT;
    case 13: return TINYCPLAT_EXC_GENERAL_PROTECTION;
    case 14: return TINYCPLAT_EXC_PAGE_FAULT;
    case 16: return TINYCPLAT_EXC_FPU_ERROR;
    case 17: return TINYCPLAT_EXC_ALIGNMENT_CHECK;
    case 18: return TINYCPLAT_EXC_MACHINE_CHECK;
    case 19: return TINYCPLAT_EXC_SIMD_FP;
    default: return TINYCPLAT_EXC_UNKNOWN;
    }
}

void __tinycplat_x86_dispatch(struct tinycplat_regs *f)
{
    uint64_t v = f->vector;
    if (v == 14)
        f->fault_addr = tinycplat_read_cr2();
    if (v == TINYCPLAT_IRQ_LAPIC_TIMER) {
        /* the LAPIC timer is delivered at its own vector; it is
         * reported to handlers as the shared timer IRQ number */
        __tinycplat_common_irq(TINYCPLAT_IRQ_TIMER, f);
        tinycplat_lapic_eoi();
        return;
    }
    if (v < 32) {
        __tinycplat_common_exc(__tinycplat_x86_reason(v), f);
        return;
    }
    if (v < 48) {
        int irq = (int)(v - 32);
        uint16_t isr;
        __tinycplat_common_irq(irq, f);
        isr = tinycplat_pic_read_isr();
        if (irq == 7 && !(isr & 0x80))
            return; /* spurious IRQ7: no EOI at all */
        if (irq == 15 && !(isr & 0x8000)) {
            tinycplat_pic_eoi(0); /* spurious IRQ15: master only */
            return;
        }
        tinycplat_pic_eoi(irq);
        return;
    }
    /* vectors 48..255 other than the LAPIC timer: report by
     * vector number, complete through the LAPIC when it is on */
    __tinycplat_common_irq((int)v, f);
    if (tinycplat_state.arch[0])
        tinycplat_lapic_eoi();
}

/* ---------------------------------------------------------------- */
/* 8259 PIC                                                          */

static uint16_t __tinycplat_pic_cmd(int slave)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->ctrl_base)
        st->ctrl_base = 0x20;
    return (uint16_t)(st->ctrl_base + (slave ? 0x80 : 0));
}

void tinycplat_pic_init(int master_vector, int slave_vector)
{
    uint16_t m = __tinycplat_pic_cmd(0), s = __tinycplat_pic_cmd(1);
    uint8_t m1 = tinycplat_inb((uint16_t)(m + 1));
    uint8_t m2 = tinycplat_inb((uint16_t)(s + 1));
    tinycplat_outb(m, 0x11);
    tinycplat_outb(s, 0x11);
    tinycplat_outb((uint16_t)(m + 1), (uint8_t)master_vector);
    tinycplat_outb((uint16_t)(s + 1), (uint8_t)slave_vector);
    tinycplat_outb((uint16_t)(m + 1), 0x04);
    tinycplat_outb((uint16_t)(s + 1), 0x02);
    tinycplat_outb((uint16_t)(m + 1), 0x01);
    tinycplat_outb((uint16_t)(s + 1), 0x01);
    tinycplat_outb((uint16_t)(m + 1), m1);
    tinycplat_outb((uint16_t)(s + 1), m2);
}

void tinycplat_pic_mask(int irq, int masked)
{
    uint16_t port = (uint16_t)(__tinycplat_pic_cmd(irq >= 8) + 1);
    int bit = irq & 7;
    uint8_t m = tinycplat_inb(port);
    if (masked)
        m |= (uint8_t)(1u << bit);
    else
        m &= (uint8_t)~(1u << bit);
    tinycplat_outb(port, m);
}

void tinycplat_pic_eoi(int irq)
{
    if (irq >= 8)
        tinycplat_outb(__tinycplat_pic_cmd(1), 0x20);
    tinycplat_outb(__tinycplat_pic_cmd(0), 0x20);
}

uint16_t tinycplat_pic_read_irr(void)
{
    uint16_t m = __tinycplat_pic_cmd(0), s = __tinycplat_pic_cmd(1);
    tinycplat_outb(m, 0x0A);
    tinycplat_outb(s, 0x0A);
    return (uint16_t)(tinycplat_inb(m) | (tinycplat_inb(s) << 8));
}

uint16_t tinycplat_pic_read_isr(void)
{
    uint16_t m = __tinycplat_pic_cmd(0), s = __tinycplat_pic_cmd(1);
    tinycplat_outb(m, 0x0B);
    tinycplat_outb(s, 0x0B);
    return (uint16_t)(tinycplat_inb(m) | (tinycplat_inb(s) << 8));
}

/* ---------------------------------------------------------------- */
/* LAPIC                                                             */

static unsigned long __tinycplat_lapic_base(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->ctrl_base2)
        st->ctrl_base2 = (unsigned long)
            (tinycplat_rdmsr(APIC_MSR_BASE) & 0xFFFFF000u);
    return st->ctrl_base2;
}

uint32_t tinycplat_lapic_read(unsigned reg)
{
    return tinycplat_mmio_read32(__tinycplat_lapic_base() + reg);
}

void tinycplat_lapic_write(unsigned reg, uint32_t v)
{
    tinycplat_mmio_write32(__tinycplat_lapic_base() + reg, v);
}

void tinycplat_lapic_eoi(void)
{
    tinycplat_lapic_write(LAPIC_EOI, 0);
}

uint32_t tinycplat_lapic_id(void)
{
    return tinycplat_lapic_read(LAPIC_ID) >> 24;
}

void tinycplat_lapic_timer_set(unsigned vector, unsigned divide,
                               uint32_t initial_count, int periodic)
{
    tinycplat_lapic_write(LAPIC_TIMER_DIV, divide);
    tinycplat_lapic_write(LAPIC_LVT_TIMER,
                          (periodic ? LAPIC_TIMER_PERIODIC : 0) | vector);
    tinycplat_lapic_write(LAPIC_TIMER_INIT, initial_count);
}

static void __tinycplat_lapic_init(void)
{
    if (!__tinycplat_lapic_present())
        return;
    __tinycplat_lapic_base();
    /* software enable, spurious vector 0xFF */
    tinycplat_lapic_write(LAPIC_SVR,
                          tinycplat_lapic_read(LAPIC_SVR) | 0x1FF);
    tinycplat_state.arch[0] = 1;
}

/* ---------------------------------------------------------------- */
/* IOAPIC                                                            */

uint32_t tinycplat_ioapic_read(unsigned long base, unsigned reg)
{
    tinycplat_mmio_write32(base, reg);
    return tinycplat_mmio_read32(base + 0x10);
}

void tinycplat_ioapic_write(unsigned long base, unsigned reg, uint32_t v)
{
    tinycplat_mmio_write32(base, reg);
    tinycplat_mmio_write32(base + 0x10, v);
}

void tinycplat_ioapic_route(int irq, unsigned vector, unsigned dest_apic,
                            int masked)
{
    unsigned long base = 0xFEC00000ul;
    uint64_t entry = vector
                   | (masked ? (1ull << 16) : 0)
                   | ((uint64_t)dest_apic << 56);
    tinycplat_ioapic_write(base, 0x10 + 2 * (unsigned)irq,
                           (uint32_t)(entry & 0xFFFFFFFFu));
    tinycplat_ioapic_write(base, 0x10 + 2 * (unsigned)irq + 1,
                           (uint32_t)(entry >> 32));
}

/* ---------------------------------------------------------------- */
/* PIT                                                               */

unsigned tinycplat_pit_set_hz(unsigned hz)
{
    unsigned div = hz ? PIT_HZ / hz : 0;
    uint16_t count;
    if (!div)
        div = 1;
    if (div > 0xFFFF)
        div = 0x10000;
    count = (uint16_t)(div & 0xFFFF);
    tinycplat_outb(0x43, 0x36); /* ch0, lobyte/hibyte, mode 3 */
    tinycplat_outb(0x40, (uint8_t)(count & 0xFF));
    tinycplat_outb(0x40, (uint8_t)(count >> 8));
    return div;
}

uint16_t tinycplat_pit_read_count(void)
{
    uint8_t lo, hi;
    tinycplat_outb(0x43, 0x00); /* latch ch0 */
    lo = tinycplat_inb(0x40);
    hi = tinycplat_inb(0x40);
    return (uint16_t)(lo | (hi << 8));
}

/* ---------------------------------------------------------------- */
/* controller / timer (the layer-1 faces both layers share)          */

void tinycplat_controller_init(void)
{
    tinycplat_pic_init(32, 40);
    if (__tinycplat_lapic_present())
        __tinycplat_lapic_init();
    tinycplat_state.flags |= TINYCPLAT_F_CONTROLLER;
}

void tinycplat_irq_line_enable(int irq, int on)
{
    if (irq >= 0 && irq < 16) {
        tinycplat_pic_mask(irq, !on);
        return;
    }
    if (irq == TINYCPLAT_IRQ_LAPIC_TIMER) {
        uint32_t lvt = tinycplat_lapic_read(LAPIC_LVT_TIMER);
        if (on)
            lvt &= ~LAPIC_TIMER_MASK;
        else
            lvt |= LAPIC_TIMER_MASK;
        tinycplat_lapic_write(LAPIC_LVT_TIMER, lvt);
    }
}

/* Calibrate the LAPIC timer against PIT channel 2 (10 ms window,
 * divider 16).  Result cached in state.arch[1]. */
static uint32_t __tinycplat_lapic_freq(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    uint8_t gate;
    uint32_t start, elapsed;
    if (st->arch[1])
        return (uint32_t)st->arch[1];
    tinycplat_lapic_write(LAPIC_TIMER_DIV, 0x3); /* divide by 16 */
    tinycplat_lapic_write(LAPIC_LVT_TIMER, 32); /* one-shot */
    gate = tinycplat_inb(0x61);
    tinycplat_outb(0x61, (uint8_t)((gate & 0xFD) | 0x01)); /* gate on */
    tinycplat_outb(0x43, 0xB0); /* ch2, lobyte/hibyte, mode 0 */
    tinycplat_outb(0x42, (PIT_HZ / 100) & 0xFF);
    tinycplat_outb(0x42, (PIT_HZ / 100) >> 8);
    tinycplat_lapic_write(LAPIC_TIMER_INIT, 0xFFFFFFFFu);
    while (!(tinycplat_inb(0x61) & 0x20))
        ;
    start = tinycplat_lapic_read(LAPIC_TIMER_CUR);
    elapsed = 0xFFFFFFFFu - start;
    st->arch[1] = elapsed * 100;
    return (uint32_t)st->arch[1];
}

void tinycplat_timer_arm(unsigned hz)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!hz)
        return;
    if (!tinycplat_irq_lookup(TINYCPLAT_IRQ_TIMER, 0))
        tinycplat_irq_register(TINYCPLAT_IRQ_TIMER, __tinycplat_tick, 0);
    if (__tinycplat_lapic_present()) {
        uint32_t freq = __tinycplat_lapic_freq();
        uint32_t count = freq / hz;
        if (!count)
            count = 1;
        tinycplat_lapic_timer_set(TINYCPLAT_IRQ_LAPIC_TIMER, 0x3,
                                  count, 1);
        st->arch[2] = 1;
        st->arch[3] = count;
        st->timer_divisor = count;
    } else {
        st->timer_divisor = tinycplat_pit_set_hz(hz);
        tinycplat_pic_mask(0, 0);
        st->arch[2] = 2;
    }
    st->timer_hz = hz;
    st->flags |= TINYCPLAT_F_TIMER;
}

void tinycplat_timer_stop(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (st->arch[2] == 1)
        tinycplat_lapic_write(LAPIC_LVT_TIMER,
                              tinycplat_lapic_read(LAPIC_LVT_TIMER)
                              | LAPIC_TIMER_MASK);
    else if (st->arch[2] == 2)
        tinycplat_pic_mask(0, 1);
    st->flags &= ~TINYCPLAT_F_TIMER;
}

void __tinycplat_timer_rearm(void)
{
    /* x86 timers here run in periodic hardware modes (LAPIC
     * periodic, PIT mode 3): the period restarts itself, so
     * there is nothing to re-arm. */
}

/* ---------------------------------------------------------------- */
/* 16550 serial                                                      */

static unsigned __tinycplat_serial_port(void)
{
    struct tinycplat_state *st = &tinycplat_state;
    if (!st->serial_base)
        st->serial_base = 0x3F8;
    return (unsigned)st->serial_base;
}

unsigned tinycplat_serial_reg_read(unsigned reg)
{
    return tinycplat_inb((uint16_t)(__tinycplat_serial_port() + reg));
}

void tinycplat_serial_reg_write(unsigned reg, unsigned v)
{
    tinycplat_outb((uint16_t)(__tinycplat_serial_port() + reg),
                   (uint8_t)v);
}

void tinycplat_serial_init_raw(unsigned baud)
{
    unsigned port = __tinycplat_serial_port();
    uint16_t divisor = baud ? (uint16_t)(115200 / baud) : 1;
    if (!divisor)
        divisor = 1;
    tinycplat_outb((uint16_t)(port + 1), 0x00); /* IER: no interrupts */
    tinycplat_outb((uint16_t)(port + 3), 0x80); /* LCR: DLAB */
    tinycplat_outb((uint16_t)(port + 0), (uint8_t)(divisor & 0xFF));
    tinycplat_outb((uint16_t)(port + 1), (uint8_t)(divisor >> 8));
    tinycplat_outb((uint16_t)(port + 3), 0x03); /* 8N1, DLAB off */
    tinycplat_outb((uint16_t)(port + 2), 0xC7); /* FIFO on, clear */
    tinycplat_outb((uint16_t)(port + 4), 0x0B); /* DTR, RTS, OUT2 */
    tinycplat_state.flags |= TINYCPLAT_F_SERIAL;
}

void tinycplat_serial_putc(char ch)
{
    unsigned port = __tinycplat_serial_port();
    while (!(tinycplat_inb((uint16_t)(port + 5)) & 0x20))
        ;
    tinycplat_outb((uint16_t)port, (uint8_t)ch);
}

int tinycplat_serial_getc(void)
{
    unsigned port = __tinycplat_serial_port();
    if (!(tinycplat_inb((uint16_t)(port + 5)) & 0x01))
        return -1;
    return tinycplat_inb((uint16_t)port);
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
    __tinycplat_dump_reg("vector", f->vector);
    __tinycplat_dump_reg("error", f->error);
    __tinycplat_dump_reg("fault_addr", f->fault_addr);
    __tinycplat_dump_reg("rip", f->rip);
    __tinycplat_dump_reg("rsp", f->rsp);
    __tinycplat_dump_reg("rflags", f->rflags);
    __tinycplat_dump_reg("rax", f->rax);
    __tinycplat_dump_reg("rbx", f->rbx);
    __tinycplat_dump_reg("rcx", f->rcx);
    __tinycplat_dump_reg("rdx", f->rdx);
    __tinycplat_dump_reg("rsi", f->rsi);
    __tinycplat_dump_reg("rdi", f->rdi);
    __tinycplat_dump_reg("rbp", f->rbp);
    __tinycplat_dump_reg("r8", f->r8);
    __tinycplat_dump_reg("r9", f->r9);
    __tinycplat_dump_reg("r10", f->r10);
    __tinycplat_dump_reg("r11", f->r11);
    __tinycplat_dump_reg("r12", f->r12);
    __tinycplat_dump_reg("r13", f->r13);
    __tinycplat_dump_reg("r14", f->r14);
    __tinycplat_dump_reg("r15", f->r15);
}
