/* vmmrv: HS-mode VMM payload that boots a real Linux 6.6.58 guest to
 * its initramfs init on the public riscv64 virt surface (tinycvirt.h),
 * closing the riscv leg named in round 153: a complete SBI
 * implementation, a PLIC model and a CLINT-free timer path are what a
 * real kernel needs beyond the virtrv/virtsbi shapes. Per the round
 * 153 division the device models and the SBI implementation live in
 * this acceptance payload (the library carries mechanisms: G-stage,
 * entry/exit glue, injection, CSR accessors); the guest contract:
 *
 *   0x80000000  M stub (stubs/riscv64-vmm-stub.S)
 *   0x80200000  this payload (HS)
 *   0x80000000..0x81000000  hypervisor-private, never mapped to the
 *               guest and absent from the guest device tree
 *   0x81000000  guest RAM GPA = HPA (identity) to 0xA0000000;
 *               kernel Image at the base, DTB 0x82000000,
 *               initramfs 0x88000000
 *   PLIC 0x0C000000 and UART 0x10000000: trapped, modelled here
 *
 * The guest device tree carries no CLINT node and no sstc in the ISA
 * string, so the kernel takes the KVM-guest arrangement: time and
 * IPI go through SBI. SBI TIME arms vstimecmp (the stub unlocks
 * menvcfg.STCE, this payload sets henvcfg.STCE and fails by name if
 * the platform does not provide Sstc). Physical interrupts are
 * delegated to HS (mideleg SEIP): the physical UART's PLIC source is
 * claimed on HS's own PLIC context inside the exit callback, and the
 * guest sees a modelled PLIC whose only live source is the UART.
 * MMIO exits carry no syndrome on RISC-V: the payload re-reads the
 * faulting instruction by walking the guest's own page tables in
 * software and decodes the standard and compressed load/store
 * forms itself.
 *
 * Exit codes: 0 = guest powered off via SBI, 11..17 setup failures
 * (17 = Sstc unavailable), 21 = run ended without poweroff,
 * 22 = an exit the model does not cover. */
#include <tinycplat.h>
#include <tinycvirt.h>

void rv_fence_i(void);
void rv_hfence_vvma_all(void);

#define UART_PA   0x10000000ul
#define PLIC_PA   0x0C000000ul
#define GUEST_RAM 0x81000000ul
#define DTB_GPA   0x82000000ul
#define GUEST_SP  0x81F00000ul

#define HVIP_VSSIP (1ull << 2)
#define HVIP_VSTIP (1ull << 6)
#define HVIP_VSEIP (1ull << 10)

static struct tinycvirt_rv_vm vm;
static struct tinycvirt_rv_vcpu vcpu;
static uint8_t g_pool[2 * 1024 * 1024] __attribute__((aligned(16384)));

/* Fetch one halfword of guest instruction stream at a guest
 * virtual address. The payload walks the guest's own Sv39/48/57
 * tables in software (guest RAM is identity-mapped, so a guest
 * physical address is a host address here); HLV would do the
 * same walk in hardware, but QEMU 8.2's HLV faults into the HS
 * host path on this guest's block-mapped kernel tables
 * (measured: HOST FAULT on the first UART MMIO exit), so the
 * walk is spelt out. Returns 0 on success. */
static int insn_half(unsigned long gva, unsigned *out)
{
    uint64_t vsatp = tinycvirt_rv_vsatp_read();
    unsigned long gpa;
    int level;

    if ((vsatp >> 60) == 0) {
        gpa = gva;                             /* bare */
    } else if ((vsatp >> 60) >= 8 && (vsatp >> 60) <= 10) {
        /* Sv39 / Sv48 / Sv57: modes 8 / 9 / 10, 3 / 4 / 5 levels */
        unsigned long table = (unsigned long)(vsatp & 0xFFFFFFFFFFull)
                              << 12;
        int top = (int)(vsatp >> 60) - 6;     /* top level index */
        gpa = 0;
        for (level = top; level >= 0; level--) {
            unsigned vpn = (unsigned)((gva >> (12 + 9 * level))
                                      & 0x1FF);
            uint64_t pte = *(const uint64_t *)(table + vpn * 8);
            unsigned long mask;
            if (!(pte & 1))
                return -1;                     /* invalid */
            if (pte & 0xE) {                   /* leaf */
                mask = (1ul << (12 + 9 * level)) - 1;
                gpa = ((unsigned long)(pte >> 10) << 12)
                      | (gva & mask);
                break;
            }
            if (level == 0)
                return -1;
            table = (unsigned long)(pte >> 10) << 12;
        }
        if (level < 0)
            return -1;
    } else {
        return -1;                             /* mode out of range */
    }
    if (gpa < GUEST_RAM || gpa >= 0xA0000000ul)
        return -1;
    *out = *(const uint16_t *)(gpa);
    return 0;
}

/* ------------------------------------------------------------ utils */

static void print_u32(unsigned long v)
{
    char buf[20];
    int n = 0;

    if (!v) {
        tinycplat_puts("0");
        return;
    }
    while (v) {
        buf[n++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (n)
        tinycplat_serial_putc(buf[--n]);
}

/* guest register by x-number (0..31); regs struct starts at x1 */
static uint64_t get_x(struct tinycvirt_rv_vcpu *v, int n)
{
    if (n <= 0)
        return 0;
    return (&v->regs.ra)[n - 1];
}

static void set_x(struct tinycvirt_rv_vcpu *v, int n, uint64_t val)
{
    if (n > 0)
        (&v->regs.ra)[n - 1] = val;
}

/* ------------------------------------------------------ host serial */

static unsigned char rxq[512];
static unsigned rx_head, rx_tail;

static int rxq_push(unsigned char c)
{
    unsigned n = (rx_head + 1) & 511;

    if (n == rx_tail)
        return 0;
    rxq[rx_head] = c;
    rx_head = n;
    return 1;
}

static int rxq_pop(void)
{
    int c;

    if (rx_head == rx_tail)
        return -1;
    c = rxq[rx_tail];
    rx_tail = (rx_tail + 1) & 511;
    return c;
}

static int rxq_nonempty(void)
{
    return rx_head != rx_tail;
}

/* Claim every completed source on the hypervisor's own physical PLIC
 * context (context 1 = HS of hart 0). The only physical source is
 * the UART (10): drain its receive FIFO into the model queue. */
static void host_service(void)
{
    unsigned long claim_reg = PLIC_PA + 0x200000 + 0x1000 + 4;
    unsigned id;

    while ((id = tinycplat_mmio_read32(claim_reg)) != 0) {
        if (id == 10) {
            while (tinycplat_mmio_read8(UART_PA + 5) & 1) {
                if (!rxq_push(tinycplat_mmio_read8(UART_PA)))
                    break;
            }
        }
        tinycplat_mmio_write32(claim_reg, id);   /* complete */
    }
}

/* -------------------------------------------------------- 16550 model */

static unsigned char gu_ier, gu_lcr, gu_mcr, gu_fcr, gu_scr;
static unsigned char gu_dll, gu_dlm;

static int uart_irq_cond(void)
{
    if ((gu_ier & 1) && rxq_nonempty())
        return 1;                              /* received data */
    if (gu_ier & 2)
        return 1;                              /* THR empty (always) */
    return 0;
}

static unsigned char uart_iir(void)
{
    unsigned char id;

    if ((gu_ier & 1) && rxq_nonempty())
        id = 0x04;                             /* RX data available */
    else if (gu_ier & 2)
        id = 0x02;                             /* THR empty */
    else
        return 0x01;                           /* none pending */
    if (gu_fcr & 1)
        id |= 0xC0;                            /* FIFO-enabled id bits */
    return id;
}

static unsigned char uart_read(unsigned off)
{
    int dlab = (gu_lcr & 0x80) != 0;

    switch (off) {
    case 0:
        if (dlab)
            return gu_dll;
        {
            int c = rxq_pop();
            return (unsigned char)(c < 0 ? 0 : c);
        }
    case 1:
        return dlab ? gu_dlm : gu_ier;
    case 2:
        return uart_iir();
    case 3:
        return gu_lcr;
    case 4:
        return gu_mcr;
    case 5: {                                  /* LSR */
        unsigned char lsr = 0x60;              /* THR empty + idle */
        if (rxq_nonempty())
            lsr |= 0x01;
        return lsr;
    }
    case 6:
        return 0;                              /* MSR: no modem lines */
    case 7:
        return gu_scr;
    }
    return 0;
}

static void uart_write(unsigned off, unsigned char val)
{
    int dlab = (gu_lcr & 0x80) != 0;

    switch (off) {
    case 0:
        if (dlab) {
            gu_dll = val;
            break;
        }
        tinycplat_serial_putc((char)val);      /* THR: straight out */
        break;
    case 1:
        if (dlab)
            gu_dlm = val;
        else
            gu_ier = val & 0x0F;
        break;
    case 2:
        gu_fcr = val;
        break;
    case 3:
        gu_lcr = val;
        break;
    case 4:
        gu_mcr = val;
        break;
    case 7:
        gu_scr = val;
        break;
    default:
        break;                                 /* LSR/MSR: read-only */
    }
}

/* --------------------------------------------------------- PLIC model */

#define PLIC_NSOURCES 32
static uint32_t plic_prio[PLIC_NSOURCES];
static uint32_t plic_enable[2];                /* contexts 0 and 1 */
static uint32_t plic_threshold[2];
static int plic_inservice[PLIC_NSOURCES];

static int plic_pending(unsigned src)
{
    if (src == 10)
        return uart_irq_cond();
    return 0;
}

static int plic_asserted(void)
{
    /* the guest's one context is context 0: the device tree
     * carries a single interrupts-extended entry (the S-mode
     * context of hart 0), and the guest's PLIC driver numbers
     * it 0 - measured from its enable/threshold writes. */
    return plic_pending(10) && (plic_enable[0] & (1u << 10)) &&
           !plic_inservice[10] &&
           plic_prio[10] > plic_threshold[0];
}

static uint32_t plic_read(unsigned long off)
{
    if (off < 0x1000) {                        /* priority registers */
        unsigned src = (unsigned)(off >> 2);
        return src < PLIC_NSOURCES ? plic_prio[src] : 0;
    }
    if (off < 0x2000) {                        /* pending bits */
        return plic_pending(10) ? (1u << 10) : 0;
    }
    if (off < 0x200000) {                      /* enable bits */
        unsigned ctx = (unsigned)((off - 0x2000) >> 7);
        if (((off - 0x2000) & 0x7F) != 0 || ctx > 1)
            return 0;
        return plic_enable[ctx];
    }
    {                                          /* context control */
        unsigned ctx = (unsigned)((off - 0x200000) >> 12);
        unsigned reg = (unsigned)(off & 0xFFF);
        if (ctx > 1)
            return 0;
        if (reg == 0)
            return plic_threshold[ctx];
        if (reg == 4) {                        /* claim */
            if (ctx == 0 && plic_asserted()) {
                plic_inservice[10] = 1;
                return 10;
            }
            return 0;
        }
        return 0;
    }
}

static void plic_write(unsigned long off, uint32_t val)
{
    if (off < 0x1000) {
        unsigned src = (unsigned)(off >> 2);
        if (src >= 1 && src < PLIC_NSOURCES)
            plic_prio[src] = val & 7;
        return;
    }
    if (off < 0x2000)
        return;                                /* pending: read-only */
    if (off < 0x200000) {
        unsigned ctx = (unsigned)((off - 0x2000) >> 7);
        if (((off - 0x2000) & 0x7F) == 0 && ctx <= 1)
            plic_enable[ctx] = val;
        return;
    }
    {
        unsigned ctx = (unsigned)((off - 0x200000) >> 12);
        unsigned reg = (unsigned)(off & 0xFFF);
        if (ctx > 1)
            return;
        if (reg == 0)
            plic_threshold[ctx] = val & 7;
        else if (reg == 4) {                   /* complete */
            if (val < PLIC_NSOURCES)
                plic_inservice[val] = 0;
        }
    }
}

/* Reflect the modelled PLIC output into hvip.VSEIP. */
static void plic_pump(void)
{
    uint64_t hvip = tinycvirt_rv_hvip_read();
    uint64_t want = plic_asserted() ? hvip | HVIP_VSEIP
                                    : hvip & ~HVIP_VSEIP;

    if (want != hvip)
        tinycvirt_rv_hvip_write(want);
}

/* ------------------------------------------------------------ SBI */

#define SBI_SUCCESS              0
#define SBI_ERR_FAILURE          (-1)
#define SBI_ERR_NOT_SUPPORTED    (-2)
#define SBI_ERR_INVALID_PARAM    (-3)
#define SBI_ERR_ALREADY_AVAIL    (-6)

static unsigned long n_sbi_time, n_sbi_ipi, n_sbi_rfence, n_sbi_hsm;
static unsigned long n_sbi_base, n_sbi_legacy, n_sbi_other;
static int guest_off, guest_reset;

static long sbi_probe(unsigned long eid)
{
    switch (eid) {
    case 0x10:                       /* BASE */
    case 0x54494D45:                 /* TIME */
    case 0x735049:                   /* IPI */
    case 0x52464E43:                 /* RFENCE */
    case 0x48534D:                   /* HSM */
    case 0x53525354:                 /* SRST */
        return 1;
    default:
        return 0;
    }
}

/* returns 1 when the run must terminate (poweroff / reset / stop) */
static int sbi_dispatch(struct tinycvirt_rv_vcpu *v)
{
    unsigned long eid = v->regs.a7, fid = v->regs.a6;
    unsigned long a0 = v->regs.a0, a1 = v->regs.a1;
    long err = SBI_SUCCESS;
    unsigned long value = 0;

    if (eid < 0x10) {                          /* legacy extensions */
        n_sbi_legacy++;
        switch (eid) {
        case 0x00:                             /* SET_TIMER */
            tinycvirt_rv_vstimecmp_write(a0);
            n_sbi_time++;
            break;
        case 0x01:                             /* CONSOLE_PUTCHAR */
            tinycplat_serial_putc((char)a0);
            break;
        case 0x02: {                           /* CONSOLE_GETCHAR */
            int c = rxq_pop();
            /* legacy shape: the character (or -1) is the return */
            v->regs.a0 = (uint64_t)(c < 0 ? -1 : c);
            v->regs.pc += 4;
            return 0;
        }
        case 0x03:                             /* CLEAR_IPI */
            tinycvirt_rv_hvip_write(
                tinycvirt_rv_hvip_read() & ~HVIP_VSSIP);
            break;
        case 0x04: {                           /* SEND_IPI */
            const unsigned long *maskp = (const unsigned long *)a0;
            if (maskp && (*maskp & 1))
                tinycvirt_rv_vcpu_inject_irq(v, TINYCVIRT_RV_VI_SOFTWARE);
            break;
        }
        case 0x08:                             /* SHUTDOWN */
            guest_off = 1;
            break;
        default:
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        v->regs.a0 = (uint64_t)err;
        v->regs.pc += 4;
        return guest_off;
    }

    switch (eid) {
    case 0x10:                                 /* BASE */
        n_sbi_base++;
        switch (fid) {
        case 0:
            value = 0x02000000;                /* spec v2.0 */
            break;
        case 1:
            value = 0x166;                     /* implementation id */
            break;
        case 2:
            value = 166;                       /* implementation ver */
            break;
        case 3:
            value = (unsigned long)sbi_probe(a0);
            break;
        default:
            value = 0;                         /* mvendorid etc: none */
            break;
        }
        break;

    case 0x54494D45:                           /* TIME */
        n_sbi_time++;
        if (fid == 0)
            tinycvirt_rv_vstimecmp_write(a0);
        else
            err = SBI_ERR_NOT_SUPPORTED;
        break;

    case 0x735049:                             /* IPI */
        n_sbi_ipi++;
        if (fid == 0) {
            /* hart mask a0 at base a1; hart 0 is the only hart */
            if ((a1 == 0 || a1 == (unsigned long)-1) && (a0 & 1))
                tinycvirt_rv_vcpu_inject_irq(v, TINYCVIRT_RV_VI_SOFTWARE);
        } else {
            err = SBI_ERR_NOT_SUPPORTED;
        }
        break;

    case 0x52464E43:                           /* RFENCE */
        n_sbi_rfence++;
        switch (fid) {
        case 0:
            rv_fence_i();
            break;
        case 1:
        case 2:
        case 5:
        case 6:
            rv_hfence_vvma_all();
            break;
        case 3:
        case 4:
            tinycvirt_rv_hfence_gvma();
            break;
        default:
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        break;

    case 0x48534D:                             /* HSM */
        n_sbi_hsm++;
        switch (fid) {
        case 0:                                /* hart_start */
            err = (a0 == 0) ? SBI_ERR_ALREADY_AVAIL
                            : SBI_ERR_INVALID_PARAM;
            break;
        case 1:                                /* hart_stop */
            guest_off = 1;
            break;
        case 2:                                /* hart_get_status */
            if (a0 == 0)
                value = 0;                     /* STARTED */
            else
                err = SBI_ERR_INVALID_PARAM;
            break;
        default:
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        break;

    case 0x53525354:                           /* SRST */
        if (fid == 0) {
            if (a0 == 0)
                guest_off = 1;
            else if (a0 == 1 || a0 == 2)
                guest_reset = 1;
            else
                err = SBI_ERR_INVALID_PARAM;
        } else {
            err = SBI_ERR_NOT_SUPPORTED;
        }
        break;

    default:
        n_sbi_other++;
        err = SBI_ERR_NOT_SUPPORTED;
        break;
    }

    v->regs.a0 = (uint64_t)err;
    v->regs.a1 = value;
    v->regs.pc += 4;
    return guest_off || guest_reset;
}

/* ------------------------------------------------------------ MMIO */

/* First-touch records for the modelled register space. */
static uint8_t touch_plic_lo[528];             /* words, offs < 0x840 */
static uint8_t touch_plic_ctx[2];              /* threshold / claim */
static uint8_t touch_uart[8];                  /* bytes 0..7 */
static unsigned long n_mmio_plic, n_mmio_uart, n_mmio_other;

struct insn_info {
    int is_store;
    int size;                                  /* bytes */
    int is_signed;                             /* loads: sign-extend */
    int reg;                                   /* rd (load) / rs2 (store) */
    int len;                                   /* 2 or 4 */
};

static int decode_insn(unsigned long pc, struct insn_info *out)
{
    unsigned h, h2;
    unsigned w;

    if (insn_half(pc, &h) != 0)
        return 0;

    if ((h & 3) != 3) {                        /* compressed */
        unsigned q = h & 3, f3 = (h >> 13) & 7;
        out->len = 2;
        if (q == 0) {
            switch (f3) {
            case 2:                            /* C.LW */
                out->is_store = 0; out->size = 4; out->is_signed = 1;
                out->reg = 8 + ((h >> 2) & 7);
                return 1;
            case 3:                            /* C.LD */
                out->is_store = 0; out->size = 8; out->is_signed = 1;
                out->reg = 8 + ((h >> 2) & 7);
                return 1;
            case 6:                            /* C.SW */
                out->is_store = 1; out->size = 4;
                out->reg = 8 + ((h >> 2) & 7);
                return 1;
            case 7:                            /* C.SD */
                out->is_store = 1; out->size = 8;
                out->reg = 8 + ((h >> 2) & 7);
                return 1;
            }
            return 0;
        }
        if (q == 2) {
            switch (f3) {
            case 2:                            /* C.LWSP */
                out->is_store = 0; out->size = 4; out->is_signed = 1;
                out->reg = (h >> 7) & 31;
                return out->reg != 0;
            case 3:                            /* C.LDSP */
                out->is_store = 0; out->size = 8; out->is_signed = 1;
                out->reg = (h >> 7) & 31;
                return out->reg != 0;
            case 6:                            /* C.SWSP */
                out->is_store = 1; out->size = 4;
                out->reg = (h >> 2) & 31;
                return 1;
            case 7:                            /* C.SDSP */
                out->is_store = 1; out->size = 8;
                out->reg = (h >> 2) & 31;
                return 1;
            }
        }
        return 0;
    }

    if (insn_half(pc + 2, &h2) != 0)
        return 0;
    w = h | (h2 << 16);
    out->len = 4;
    switch (w & 0x7F) {
    case 0x03: {                               /* LOAD */
        unsigned f3 = (w >> 12) & 7;
        static const signed char sz[8] = {1, 2, 4, 8, 1, 2, 4, -1};
        static const signed char sg[8] = {1, 1, 1, 1, 0, 0, 0, 0};
        if (sz[f3] < 0)
            return 0;
        out->is_store = 0;
        out->size = sz[f3];
        out->is_signed = sg[f3];
        out->reg = (w >> 7) & 31;
        return 1;
    }
    case 0x23: {                               /* STORE */
        unsigned f3 = (w >> 12) & 7;
        if (f3 > 3)
            return 0;
        out->is_store = 1;
        out->size = 1 << f3;
        out->reg = (w >> 20) & 31;
        return 1;
    }
    }
    return 0;
}

static uint64_t dev_read(unsigned long gpa, int size)
{
    if (gpa >= UART_PA && gpa < UART_PA + 8) {
        unsigned off = (unsigned)(gpa - UART_PA);
        uint64_t val = 0;
        int i;

        touch_uart[off] = 1;
        for (i = 0; i < size; i++)
            val |= (uint64_t)uart_read(off + (unsigned)i) << (8 * i);
        return val;
    }
    if (gpa >= PLIC_PA && gpa < PLIC_PA + 0x4000000) {
        unsigned long off = gpa - PLIC_PA;
        uint32_t word;

        if (off < 0x840)
            touch_plic_lo[off >> 2] = 1;
        if (off >= 0x200000 && off < 0x202000) {
            if ((off & 0xFFF) == 0)
                touch_plic_ctx[0] = 1;
            if ((off & 0xFFF) == 4)
                touch_plic_ctx[1] = 1;
        }
        word = plic_read(off & ~3ul);
        return (word >> (8 * (off & 3))) & ((size >= 4) ? 0xFFFFFFFFull
                                        : ((1ull << (8 * size)) - 1));
    }
    return 0;
}

static void dev_write(unsigned long gpa, uint64_t val, int size)
{
    if (gpa >= UART_PA && gpa < UART_PA + 8) {
        unsigned off = (unsigned)(gpa - UART_PA);
        int i;

        touch_uart[off] = 1;
        for (i = 0; i < size; i++)
            uart_write(off + (unsigned)i,
                       (unsigned char)(val >> (8 * i)));
        return;
    }
    if (gpa >= PLIC_PA && gpa < PLIC_PA + 0x4000000) {
        unsigned long off = gpa - PLIC_PA;
        uint32_t word;

        if (off < 0x840)
            touch_plic_lo[off >> 2] = 1;
        if (off >= 0x200000 && off < 0x202000) {
            if ((off & 0xFFF) == 0)
                touch_plic_ctx[0] = 1;
            if ((off & 0xFFF) == 4)
                touch_plic_ctx[1] = 1;
        }
        if (size >= 4) {
            plic_write(off & ~3ul, (uint32_t)val);
            return;
        }
        word = plic_read(off & ~3ul);
        {
            uint32_t mask = (uint32_t)(((1ull << (8 * size)) - 1)
                                       << (8 * (off & 3)));
            word = (word & ~mask) |
                   ((uint32_t)(val << (8 * (off & 3))) & mask);
        }
        plic_write(off & ~3ul, word);
    }
}

/* returns 0 when the access was emulated */
static int mmio_emulate(struct tinycvirt_rv_vcpu *v)
{
    unsigned long gpa = (v->exit.htval << 2) | (v->exit.tval & 3);
    struct insn_info in;
    uint64_t cause = v->exit.cause;

    if (cause == 20) {                         /* insn guest-page fault */
        tinycplat_puts("[vmm] execute fault in device space gpa=0x");
        tinycplat_print_hex(gpa);
        tinycplat_puts("\n");
        return -1;
    }
    if (!decode_insn(v->regs.pc, &in)) {
        tinycplat_puts("[vmm] undecodable insn at pc=0x");
        tinycplat_print_hex(v->regs.pc);
        tinycplat_puts("\n");
        return -1;
    }
    if (gpa >= UART_PA && gpa < UART_PA + 8)
        n_mmio_uart++;
    else if (gpa >= PLIC_PA && gpa < PLIC_PA + 0x4000000)
        n_mmio_plic++;
    else {
        n_mmio_other++;
        tinycplat_puts("[vmm] mmio outside the model gpa=0x");
        tinycplat_print_hex(gpa);
        tinycplat_puts(" pc=0x");
        tinycplat_print_hex(v->regs.pc);
        tinycplat_puts("\n");
        return -1;
    }
    if (in.is_store) {
        dev_write(gpa, get_x(v, in.reg), in.size);
    } else {
        uint64_t val = dev_read(gpa, in.size);
        if (in.is_signed) {
            if (in.size == 1)
                val = (uint64_t)(int64_t)(int8_t)val;
            else if (in.size == 2)
                val = (uint64_t)(int64_t)(int16_t)val;
            else if (in.size == 4)
                val = (uint64_t)(int64_t)(int32_t)val;
        }
        set_x(v, in.reg, val);
    }
    v->regs.pc += in.len;
    return 0;
}

/* --------------------------------------------------------- exit path */

static unsigned long n_exits, n_irq, n_bad, n_wfi_virt, n_reflect;

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_rv_vcpu *v,
                                            void *ctx)
{
    (void)ctx;
    n_exits++;
    host_service();

    switch (v->exit.reason) {
    case TINYCVIRT_EXIT_INTERRUPT:
        n_irq++;
        break;
    case TINYCVIRT_EXIT_HYPERCALL:
        if (v->exit.cause == 10) {             /* ecall from VS */
            if (sbi_dispatch(v)) {
                tinycvirt_rv_vcpu_terminate(v);
                return TINYCVIRT_EXIT_TERMINATE;
            }
        } else if (v->exit.cause == 8) {
            /* ecall from VU: a guest userspace syscall. The
             * library delegates nothing (hedeleg 0), so the
             * syscall reaches this loop; reflect it into the
             * guest, whose kernel owns it - vsepc names the
             * ecall itself, the guest advances it on return. */
            n_reflect++;
            tinycvirt_rv_vcpu_inject_exception(v, 8, 0, v->regs.pc);
        } else {
            n_bad++;
            tinycplat_puts("[vmm] unexpected ecall cause=");
            print_u32((unsigned long)v->exit.cause);
            tinycplat_puts("\n");
        }
        break;
    case TINYCVIRT_EXIT_MMIO:
        if (mmio_emulate(v) != 0)
            n_bad++;
        break;
    case TINYCVIRT_EXIT_EXCEPTION:
        if (v->exit.cause == 22) {             /* virtual instruction */
            unsigned h, h2, w;
            if (insn_half(v->regs.pc, &h) != 0 ||
                insn_half(v->regs.pc + 2, &h2) != 0)
                h = h2 = 0;
            w = h | (h2 << 16);
            if (w == 0x10500073ul) {           /* WFI: idle as NOP */
                n_wfi_virt++;
                v->regs.pc += 4;
                break;
            }
        }
        /* The guest's own synchronous traps (its stage-1 page
         * faults above all, but also misaligned accesses,
         * illegal instructions and breakpoints) are the guest
         * kernel's business: the library delegates nothing, so
         * they arrive here and are reflected back into the
         * guest verbatim, cause / tval / faulting pc intact. */
        n_reflect++;
        tinycvirt_rv_vcpu_inject_exception(v, v->exit.cause,
                                           v->exit.tval, v->regs.pc);
        break;
    default:
        n_bad++;
        tinycplat_puts("[vmm] uncovered exit reason=");
        print_u32(v->exit.reason);
        tinycplat_puts(" cause=");
        print_u32((unsigned long)v->exit.cause);
        tinycplat_puts("\n");
        break;
    }

    if (n_bad) {
        tinycvirt_rv_vcpu_terminate(v);
        return TINYCVIRT_EXIT_TERMINATE;
    }
    plic_pump();
    return TINYCVIRT_EXIT_RESUME;
}

/* -------------------------------------------------------------- main */

int main(void)
{
    unsigned long gpa;
    int rc;
    unsigned i;

    tinycplat_puts("[vmm] round166 minimal VMM (riscv HS): Linux under "
                   "the public virt surface\n");
    if (!tinycvirt_rv_supported()) {
        tinycplat_puts("[vmm] H extension not available\n");
        return 11;
    }

    /* Sstc for the guest timer: henvcfg.STCE must take. */
    tinycvirt_rv_henvcfg_write(tinycvirt_rv_henvcfg_read() |
                               (1ull << 63));
    if (!(tinycvirt_rv_henvcfg_read() & (1ull << 63))) {
        tinycplat_puts("[vmm] Sstc unavailable (henvcfg.STCE reads 0)\n");
        return 17;
    }
    /* Counters for the guest: rdtime and perf CSRs. */
    tinycvirt_rv_hcounteren_write(0xFFFFFFFFu);
    /* HS takes its own timer and external interrupts out of VS. */
    tinycvirt_rv_sie_write((1ull << 5) | (1ull << 9));

    rc = tinycvirt_rv_vm_create(&vm, g_pool, sizeof(g_pool));
    if (rc != TINYCVIRT_OK) {
        tinycplat_puts("[vmm] vm_create failed\n");
        return 12;
    }
    for (gpa = GUEST_RAM; gpa < 0xA0000000ul; gpa += 4096) {
        rc = tinycvirt_rv_vm_map(&vm, gpa, gpa, TINYCVIRT_RV_G_RWX);
        if (rc != TINYCVIRT_OK) {
            tinycplat_puts("[vmm] vm_map failed\n");
            return 13;
        }
    }

    /* Physical PLIC, HS context (1): UART source 10 at priority 1,
     * and the physical UART raises receive interrupts. */
    tinycplat_mmio_write32(PLIC_PA + 4 * 10, 1);
    tinycplat_mmio_write32(PLIC_PA + 0x2000 + 0x80, 1u << 10);
    tinycplat_mmio_write32(PLIC_PA + 0x200000 + 0x1000, 0);
    tinycplat_serial_reg_write(1, 0x01);       /* IER: RX interrupt on */

    rc = tinycvirt_rv_vcpu_create(&vm, &vcpu);
    if (rc != TINYCVIRT_OK) {
        tinycplat_puts("[vmm] vcpu_create failed\n");
        return 16;
    }
    tinycvirt_rv_vcpu_reset(&vcpu, GUEST_RAM, GUEST_SP);
    tinycvirt_rv_vcpu_set_reg(&vcpu, 11, DTB_GPA);   /* a1 = dtb */

    tinycplat_puts("[vmm] entering guest (Image at 0x81000000, "
                   "dtb 0x82000000)\n");
    rc = tinycvirt_rv_vcpu_run(&vcpu, on_exit, 0);
    tinycplat_puts("[vmm] run ended rc=");
    print_u32((unsigned long)rc);
    tinycplat_puts(" off=");
    print_u32((unsigned long)guest_off);
    tinycplat_puts(" reset=");
    print_u32((unsigned long)guest_reset);
    tinycplat_puts(" exits=");
    print_u32(n_exits);
    tinycplat_puts(" irq=");
    print_u32(n_irq);
    tinycplat_puts("\n[vmm] mmio plic=");
    print_u32(n_mmio_plic);
    tinycplat_puts(" uart=");
    print_u32(n_mmio_uart);
    tinycplat_puts(" other=");
    print_u32(n_mmio_other);
    tinycplat_puts(" sbi=");
    print_u32(n_sbi_time + n_sbi_ipi + n_sbi_rfence + n_sbi_hsm +
              n_sbi_base + n_sbi_legacy + n_sbi_other);
    tinycplat_puts(" bad=");
    print_u32(n_bad);
    tinycplat_puts(" reflect=");
    print_u32(n_reflect);
    tinycplat_puts("\n[vmm] sbi time=");
    print_u32(n_sbi_time);
    tinycplat_puts(" ipi=");
    print_u32(n_sbi_ipi);
    tinycplat_puts(" rfence=");
    print_u32(n_sbi_rfence);
    tinycplat_puts(" hsm=");
    print_u32(n_sbi_hsm);
    tinycplat_puts(" base=");
    print_u32(n_sbi_base);
    tinycplat_puts(" legacy=");
    print_u32(n_sbi_legacy);
    tinycplat_puts(" other=");
    print_u32(n_sbi_other);
    tinycplat_puts("\n[vmm] plic touched words:");
    for (i = 0; i < 528; i++)
        if (touch_plic_lo[i]) {
            tinycplat_puts(" 0x");
            tinycplat_print_hex((unsigned long)i * 4);
        }
    tinycplat_puts("\n[vmm] plic ctx touched thr=");
    print_u32(touch_plic_ctx[0]);
    tinycplat_puts(" claim=");
    print_u32(touch_plic_ctx[1]);
    tinycplat_puts("\n[vmm] uart touched regs:");
    for (i = 0; i < 8; i++)
        if (touch_uart[i]) {
            tinycplat_puts(" ");
            print_u32(i);
        }
    tinycplat_puts("\n");
    if (guest_off)
        return 0;
    if (n_bad)
        return 22;
    return 21;
}
