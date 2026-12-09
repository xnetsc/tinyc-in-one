/* tinycvirt-svc-riscv64.c - the riscv64 service machine:
 * the framework's internal half of the service component on
 * this architecture (contract: tinycvirt-svc-int.h).
 *
 * The machine builds one VM beside the flat program, loads
 * the combined service image into it (kernel at the guest
 * RAM base, device tree and initramfs at the addresses the
 * tree names), and services the guest's exits with its own
 * handler for the program's whole life: an SBI implementation
 * (BASE / TIME / IPI / RFENCE / HSM / SRST and the legacy
 * console extensions), a PLIC model and a 16550 model, in the
 * shapes the round-166 VMM payload proved against a real
 * Linux 6.6.58 - the device models and the SBI implementation
 * are that payload's, moved behind the machine contract; the
 * library's virt surface carries the mechanisms (G-stage,
 * entry/exit glue, injection, CSR accessors), as there.
 *
 * The channel window is a fixed carve-out of the guest's
 * RAM address space (SVC_RV_WINDOW_GPA below, just above
 * the memory the guest's device tree advertises, so the
 * guest kernel never allocates it; the stage-2 map covers
 * it, so the guest reaches it as ordinary memory through
 * its channel device).  The guest's doorbell is a page at
 * SVC_RV_DOORBELL_GPA whose stage-2 translation is
 * absent: a store to it traps here and is counted as the
 * guest's signal; a load from it is the guest component's
 * wait - when no request is pending the machine parks the
 * vCPU inside the fault instead of resuming it, and
 * tinycvirt_svc_machine_doorbell() completes the load and
 * makes the vCPU runnable again, which is how the doorbell
 * interrupt is presented on this machine.  Neither side
 * polls: the client pumps the machine while it waits, and
 * every wakeup on either side is one of these traps or a
 * completion the pump observes.
 *
 * The guest's console is the modelled 16550: its transmit
 * bytes are forwarded to the host's debug console (SBI
 * DBCN), buffered per pump slice.  Console input is not
 * modelled - the framework's components in the guest are
 * driven through the channel, not the console, and nothing
 * in the guest reads it.
 *
 * The guest timer rides Sstc (vstimecmp) when the platform
 * provides it - the machine asks at start, by writing
 * henvcfg.STCE and reading it back, the round-166 payload's
 * own check.  Where Sstc does not take, the machine falls
 * back to injecting VSTIP from the host's time CSR at pump
 * boundaries: the guest's deadlines are kept here and the
 * virtual timer interrupt is raised when one passes.  The
 * guest cannot tell the two apart; its SBI TIME calls land
 * in the same dispatch.
 */
#include "tinycvirt.h"
#include "tinycvirt-svc.h"
#include "tinycvirt-svc-int.h"

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* The SBI RFENCE fences, spelt by encoding: the compiler's
 * assembler does not take the mnemonic for either (the
 * round-166 payload's helper file established the encodings
 * against GNU as, rv64g_h). */
static void svc_fence_i(void)
{
    __asm__ volatile(".long 0x0000100F" ::: "memory"); /* fence.i */
}

static void svc_hfence_vvma_all(void)
{
    __asm__ volatile(".long 0x22000073" ::: "memory");
    /* hfence.vvma zero, zero */
}

/* guest-physical contract (the service device tree the
 * image carries names the same addresses) */
#define SVC_RV_RAM_GPA     0x81000000ul  /* kernel Image here */
#define SVC_RV_DTB_GPA     0x82000000ul
#define SVC_RV_INITRD_GPA  0x86000000ul
#define SVC_RV_RAM_END     0xA0000000ul  /* stage-2 map covers
                                            RAM through here */
#define SVC_RV_GUEST_SP    0x81F00000ul
#define SVC_RV_WINDOW_GPA  0x88000000ul  /* the channel window */
#define SVC_RV_DOORBELL_GPA 0x10020000ul /* unmapped: traps */
#define SVC_RV_UART_PA     0x10000000ul
#define SVC_RV_PLIC_PA     0x0C000000ul

#define HVIP_VSSIP (1ull << 2)
#define HVIP_VSTIP (1ull << 6)
#define HVIP_VSEIP (1ull << 10)

#define EID_DBCN 0x4442434Eul    /* "DBCN" */

static struct tinycvirt_vm svc_vm;
static struct tinycvirt_vcpu svc_vcpu;
static uint8_t svc_pool[2 * 1024 * 1024] __attribute__((aligned(16384)));
static int svc_up;               /* machine_start succeeded */
static int svc_guest_off;        /* the guest powered off / reset */
static int svc_timer_sstc;       /* 1: vstimecmp, 0: VSTIP fallback */
static unsigned long svc_timer_deadline;
static uint64_t svc_n_exits;
static uint64_t svc_n_doorbells;

/* ------------------------------------------------------------ */
/* Host console (SBI DBCN), buffered                            */
/* ------------------------------------------------------------ */

static char svc_con_buf[512];
static unsigned svc_con_len;

static void svc_con_flush(void)
{
    unsigned long a;
    if (!svc_con_len)
        return;
    a = (unsigned long)svc_con_buf;
    tinycvirt_rv_sbi_call(EID_DBCN, 0, svc_con_len,
                          a & 0xFFFFFFFFul, a >> 32, 0, 0, 0);
    svc_con_len = 0;
}

static void svc_con_putc(char c)
{
    svc_con_buf[svc_con_len++] = c;
    if (svc_con_len >= sizeof svc_con_buf)
        svc_con_flush();
}

static void svc_con_puts(const char *s)
{
    while (*s)
        svc_con_putc(*s++);
}

/* ------------------------------------------------------------ */
/* Guest instruction fetch (for MMIO / doorbell emulation)      */
/* ------------------------------------------------------------ */

/* Fetch one halfword of guest instruction stream at a guest
 * virtual address, walking the guest's own tables in
 * software (guest RAM is identity-mapped).  The round-166
 * payload's walk, unchanged: HLV faults into the HS host
 * path on QEMU for this guest's block-mapped kernel tables,
 * so the walk is spelt out. */
static int svc_insn_half(unsigned long gva, unsigned *out)
{
    uint64_t vsatp = tinycvirt_rv_vsatp_read();
    unsigned long gpa;
    int level;

    if ((vsatp >> 60) == 0) {
        gpa = gva;                             /* bare */
    } else if ((vsatp >> 60) >= 8 && (vsatp >> 60) <= 10) {
        unsigned long table = (unsigned long)(vsatp & 0xFFFFFFFFFFull)
                              << 12;
        int top = (int)(vsatp >> 60) - 6;
        gpa = 0;
        for (level = top; level >= 0; level--) {
            unsigned vpn = (unsigned)((gva >> (12 + 9 * level))
                                      & 0x1FF);
            uint64_t pte = *(const uint64_t *)(table + vpn * 8);
            unsigned long mask;
            if (!(pte & 1))
                return -1;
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
        return -1;
    }
    if (gpa < SVC_RV_RAM_GPA || gpa >= SVC_RV_RAM_END)
        return -1;
    *out = *(const uint16_t *)(gpa);
    return 0;
}

static uint64_t svc_get_x(struct tinycvirt_vcpu *v, int n)
{
    if (n <= 0)
        return 0;
    return (&v->regs.ra)[n - 1];
}

static void svc_set_x(struct tinycvirt_vcpu *v, int n, uint64_t val)
{
    if (n > 0)
        (&v->regs.ra)[n - 1] = val;
}

struct svc_insn_info {
    int is_store;
    int size;
    int is_signed;
    int reg;
    int len;
};

static int svc_decode_insn(unsigned long pc, struct svc_insn_info *out)
{
    unsigned h, h2;
    unsigned w;

    if (svc_insn_half(pc, &h) != 0)
        return 0;

    if ((h & 3) != 3) {                        /* compressed */
        unsigned q = h & 3, f3 = (h >> 13) & 7;
        out->len = 2;
        if (q == 0) {
            switch (f3) {
            case 2:
                out->is_store = 0; out->size = 4; out->is_signed = 1;
                out->reg = 8 + ((h >> 2) & 7);
                return 1;
            case 3:
                out->is_store = 0; out->size = 8; out->is_signed = 1;
                out->reg = 8 + ((h >> 2) & 7);
                return 1;
            case 6:
                out->is_store = 1; out->size = 4;
                out->reg = 8 + ((h >> 2) & 7);
                return 1;
            case 7:
                out->is_store = 1; out->size = 8;
                out->reg = 8 + ((h >> 2) & 7);
                return 1;
            }
            return 0;
        }
        if (q == 2) {
            switch (f3) {
            case 2:
                out->is_store = 0; out->size = 4; out->is_signed = 1;
                out->reg = (h >> 7) & 31;
                return out->reg != 0;
            case 3:
                out->is_store = 0; out->size = 8; out->is_signed = 1;
                out->reg = (h >> 7) & 31;
                return out->reg != 0;
            case 6:
                out->is_store = 1; out->size = 4;
                out->reg = (h >> 2) & 31;
                return 1;
            case 7:
                out->is_store = 1; out->size = 8;
                out->reg = (h >> 2) & 31;
                return 1;
            }
        }
        return 0;
    }

    if (svc_insn_half(pc + 2, &h2) != 0)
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

/* ------------------------------------------------------------ */
/* 16550 model                                                  */
/* ------------------------------------------------------------ */

/* The receive queue is always empty (console input is not
 * modelled, see the header comment), so the receive side of
 * the model only ever reports THR-empty state. */
static unsigned char gu_ier, gu_lcr, gu_mcr, gu_fcr, gu_scr;
static unsigned char gu_dll, gu_dlm;

static int svc_uart_irq_cond(void)
{
    if (gu_ier & 2)
        return 1;                              /* THR empty */
    return 0;
}

static unsigned char svc_uart_iir(void)
{
    if (gu_ier & 2) {
        unsigned char id = 0x02;               /* THR empty */
        if (gu_fcr & 1)
            id |= 0xC0;
        return id;
    }
    return 0x01;                               /* none pending */
}

static unsigned char svc_uart_read(unsigned off)
{
    int dlab = (gu_lcr & 0x80) != 0;

    switch (off) {
    case 0:
        return dlab ? gu_dll : 0;              /* RBR: no input */
    case 1:
        return dlab ? gu_dlm : gu_ier;
    case 2:
        return svc_uart_iir();
    case 3:
        return gu_lcr;
    case 4:
        return gu_mcr;
    case 5:
        return 0x60;                           /* LSR: THR empty */
    case 6:
        return 0;                              /* MSR */
    case 7:
        return gu_scr;
    }
    return 0;
}

static void svc_uart_write(unsigned off, unsigned char val)
{
    int dlab = (gu_lcr & 0x80) != 0;

    switch (off) {
    case 0:
        if (dlab) {
            gu_dll = val;
            break;
        }
        svc_con_putc((char)val);               /* THR: forward */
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
        break;
    }
}

/* ------------------------------------------------------------ */
/* PLIC model                                                   */
/* ------------------------------------------------------------ */

#define SVC_PLIC_NSOURCES 32
static uint32_t svc_plic_prio[SVC_PLIC_NSOURCES];
static uint32_t svc_plic_enable[2];
static uint32_t svc_plic_threshold[2];
static int svc_plic_inservice[SVC_PLIC_NSOURCES];

static int svc_plic_pending(unsigned src)
{
    if (src == 10)
        return svc_uart_irq_cond();
    return 0;
}

static int svc_plic_asserted(void)
{
    /* the guest's one context is context 0 (the device tree
     * carries a single interrupts-extended entry), as the
     * round-166 payload measured */
    return svc_plic_pending(10) && (svc_plic_enable[0] & (1u << 10)) &&
           !svc_plic_inservice[10] &&
           svc_plic_prio[10] > svc_plic_threshold[0];
}

static uint32_t svc_plic_read(unsigned long off)
{
    if (off < 0x1000) {
        unsigned src = (unsigned)(off >> 2);
        return src < SVC_PLIC_NSOURCES ? svc_plic_prio[src] : 0;
    }
    if (off < 0x2000)
        return svc_plic_pending(10) ? (1u << 10) : 0;
    if (off < 0x200000) {
        unsigned ctx = (unsigned)((off - 0x2000) >> 7);
        if (((off - 0x2000) & 0x7F) != 0 || ctx > 1)
            return 0;
        return svc_plic_enable[ctx];
    }
    {
        unsigned ctx = (unsigned)((off - 0x200000) >> 12);
        unsigned reg = (unsigned)(off & 0xFFF);
        if (ctx > 1)
            return 0;
        if (reg == 0)
            return svc_plic_threshold[ctx];
        if (reg == 4) {                        /* claim */
            if (ctx == 0 && svc_plic_asserted()) {
                svc_plic_inservice[10] = 1;
                return 10;
            }
            return 0;
        }
        return 0;
    }
}

static void svc_plic_write(unsigned long off, uint32_t val)
{
    if (off < 0x1000) {
        unsigned src = (unsigned)(off >> 2);
        if (src >= 1 && src < SVC_PLIC_NSOURCES)
            svc_plic_prio[src] = val & 7;
        return;
    }
    if (off < 0x2000)
        return;
    if (off < 0x200000) {
        unsigned ctx = (unsigned)((off - 0x2000) >> 7);
        if (((off - 0x2000) & 0x7F) == 0 && ctx <= 1)
            svc_plic_enable[ctx] = val;
        return;
    }
    {
        unsigned ctx = (unsigned)((off - 0x200000) >> 12);
        unsigned reg = (unsigned)(off & 0xFFF);
        if (ctx > 1)
            return;
        if (reg == 0)
            svc_plic_threshold[ctx] = val & 7;
        else if (reg == 4) {                   /* complete */
            if (val < SVC_PLIC_NSOURCES)
                svc_plic_inservice[val] = 0;
        }
    }
}

static void svc_plic_pump(void)
{
    uint64_t hvip = tinycvirt_rv_hvip_read();
    uint64_t want = svc_plic_asserted() ? hvip | HVIP_VSEIP
                                        : hvip & ~HVIP_VSEIP;

    if (want != hvip)
        tinycvirt_rv_hvip_write(want);
}

/* ------------------------------------------------------------ */
/* SBI implementation (the guest's firmware face)               */
/* ------------------------------------------------------------ */

#define SBI_SUCCESS              0
#define SBI_ERR_FAILURE          (-1)
#define SBI_ERR_NOT_SUPPORTED    (-2)
#define SBI_ERR_INVALID_PARAM    (-3)
#define SBI_ERR_ALREADY_AVAIL    (-6)

static int svc_guest_reset;

static long svc_sbi_probe(unsigned long eid)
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

static unsigned long svc_rdtime(void)
{
    unsigned long t;
    __asm__ volatile("csrr %0, time" : "=r"(t));
    return t;
}

static void svc_timer_set(unsigned long deadline)
{
    if (svc_timer_sstc) {
        tinycvirt_rv_vstimecmp_write(deadline);
    } else {
        svc_timer_deadline = deadline;
        tinycvirt_rv_hvip_write(
            tinycvirt_rv_hvip_read() & ~HVIP_VSTIP);
    }
}

/* the VSTIP fallback's pump-boundary half: raise the virtual
 * timer interrupt when a kept deadline has passed */
static void svc_timer_pump(void)
{
    if (svc_timer_sstc)
        return;
    if (svc_timer_deadline != ~(unsigned long)0
        && svc_rdtime() >= svc_timer_deadline) {
        tinycvirt_rv_hvip_write(
            tinycvirt_rv_hvip_read() | HVIP_VSTIP);
        svc_timer_deadline = ~(unsigned long)0;
    }
}

/* returns 1 when the run must terminate (poweroff / reset) */
static int svc_sbi_dispatch(struct tinycvirt_vcpu *v)
{
    unsigned long eid = v->regs.a7, fid = v->regs.a6;
    unsigned long a0 = v->regs.a0, a1 = v->regs.a1;
    long err = SBI_SUCCESS;
    unsigned long value = 0;

    if (eid < 0x10) {                          /* legacy extensions */
        switch (eid) {
        case 0x00:                             /* SET_TIMER */
            svc_timer_set(a0);
            break;
        case 0x01:                             /* CONSOLE_PUTCHAR */
            svc_con_putc((char)a0);
            break;
        case 0x02:                             /* CONSOLE_GETCHAR */
            v->regs.a0 = (uint64_t)-1;         /* no input */
            v->regs.pc += 4;
            return 0;
        case 0x03:                             /* CLEAR_IPI */
            tinycvirt_rv_hvip_write(
                tinycvirt_rv_hvip_read() & ~HVIP_VSSIP);
            break;
        case 0x04: {                           /* SEND_IPI */
            const unsigned long *maskp = (const unsigned long *)a0;
            if (maskp && (*maskp & 1))
                tinycvirt_vcpu_inject_irq(v, TINYCVIRT_VI_SOFTWARE);
            break;
        }
        case 0x08:                             /* SHUTDOWN */
            svc_guest_off = 1;
            break;
        default:
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        v->regs.a0 = (uint64_t)err;
        v->regs.pc += 4;
        return svc_guest_off;
    }

    switch (eid) {
    case 0x10:                                 /* BASE */
        switch (fid) {
        case 0:
            value = 0x02000000;                /* spec v2.0 */
            break;
        case 1:
            value = 0x175;                     /* implementation id */
            break;
        case 2:
            value = 175;                       /* implementation ver */
            break;
        case 3:
            value = (unsigned long)svc_sbi_probe(a0);
            break;
        default:
            value = 0;
            break;
        }
        break;

    case 0x54494D45:                           /* TIME */
        if (fid == 0)
            svc_timer_set(a0);
        else
            err = SBI_ERR_NOT_SUPPORTED;
        break;

    case 0x735049:                             /* IPI */
        if (fid == 0) {
            if ((a1 == 0 || a1 == (unsigned long)-1) && (a0 & 1))
                tinycvirt_vcpu_inject_irq(v, TINYCVIRT_VI_SOFTWARE);
        } else {
            err = SBI_ERR_NOT_SUPPORTED;
        }
        break;

    case 0x52464E43:                           /* RFENCE */
        switch (fid) {
        case 0:
            svc_fence_i();
            break;
        case 1:
        case 2:
        case 5:
        case 6:
            svc_hfence_vvma_all();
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
        switch (fid) {
        case 0:                                /* hart_start */
            err = (a0 == 0) ? SBI_ERR_ALREADY_AVAIL
                            : SBI_ERR_INVALID_PARAM;
            break;
        case 1:                                /* hart_stop */
            svc_guest_off = 1;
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
                svc_guest_off = 1;
            else if (a0 == 1 || a0 == 2)
                svc_guest_reset = 1;
            else
                err = SBI_ERR_INVALID_PARAM;
        } else {
            err = SBI_ERR_NOT_SUPPORTED;
        }
        break;

    default:
        err = SBI_ERR_NOT_SUPPORTED;
        break;
    }

    v->regs.a0 = (uint64_t)err;
    v->regs.a1 = value;
    v->regs.pc += 4;
    return svc_guest_off || svc_guest_reset;
}

/* ------------------------------------------------------------ */
/* Doorbell and MMIO exits                                      */
/* ------------------------------------------------------------ */

/* a parked doorbell load: the guest component is blocked in
 * the faulting load until the machine releases it */
static int svc_parked;
static int svc_park_rd;
static int svc_park_len;

static int svc_request_pending(void)
{
    volatile struct tinycsvc_hdr *h = (volatile struct tinycsvc_hdr *)
        (unsigned long)SVC_RV_WINDOW_GPA;
    return h->req_head != h->req_tail;
}

/* returns 0 when the access was emulated */
static int svc_doorbell_access(struct tinycvirt_vcpu *v,
                               int is_store)
{
    struct svc_insn_info in;

    if (!svc_decode_insn(v->regs.pc, &in))
        return -1;
    if (is_store) {
        /* the guest's signal: the write itself is the whole
         * message; the completion it announces is already in
         * the window, where the pump's caller looks */
        v->regs.pc += in.len;
        return 0;
    }
    if (svc_request_pending()) {
        /* a request is already there: the wait is over */
        svc_set_x(v, in.reg, 0);
        v->regs.pc += in.len;
        svc_n_doorbells++;
        return 0;
    }
    /* no request yet: park the vCPU inside the fault.  The
     * run returns PAUSED; tinycvirt_svc_machine_doorbell()
     * completes the load when a request has been posted. */
    svc_parked = 1;
    svc_park_rd = in.reg;
    svc_park_len = in.len;
    tinycvirt_vcpu_pause(v);
    return 0;
}

static uint64_t svc_dev_read(unsigned long gpa, int size)
{
    if (gpa >= SVC_RV_UART_PA && gpa < SVC_RV_UART_PA + 8) {
        unsigned off = (unsigned)(gpa - SVC_RV_UART_PA);
        uint64_t val = 0;
        int i;
        for (i = 0; i < size; i++)
            val |= (uint64_t)svc_uart_read(off + (unsigned)i) << (8 * i);
        return val;
    }
    if (gpa >= SVC_RV_PLIC_PA && gpa < SVC_RV_PLIC_PA + 0x4000000) {
        unsigned long off = gpa - SVC_RV_PLIC_PA;
        uint32_t word = svc_plic_read(off & ~3ul);
        return (word >> (8 * (off & 3))) & ((size >= 4) ? 0xFFFFFFFFull
                                        : ((1ull << (8 * size)) - 1));
    }
    return 0;
}

static void svc_dev_write(unsigned long gpa, uint64_t val, int size)
{
    if (gpa >= SVC_RV_UART_PA && gpa < SVC_RV_UART_PA + 8) {
        unsigned off = (unsigned)(gpa - SVC_RV_UART_PA);
        int i;
        for (i = 0; i < size; i++)
            svc_uart_write(off + (unsigned)i,
                           (unsigned char)(val >> (8 * i)));
        return;
    }
    if (gpa >= SVC_RV_PLIC_PA && gpa < SVC_RV_PLIC_PA + 0x4000000) {
        unsigned long off = gpa - SVC_RV_PLIC_PA;
        uint32_t word;
        if (size >= 4) {
            svc_plic_write(off & ~3ul, (uint32_t)val);
            return;
        }
        word = svc_plic_read(off & ~3ul);
        {
            uint32_t mask = (uint32_t)(((1ull << (8 * size)) - 1)
                                       << (8 * (off & 3)));
            word = (word & ~mask) |
                   ((uint32_t)(val << (8 * (off & 3))) & mask);
        }
        svc_plic_write(off & ~3ul, word);
    }
}

/* returns 0 when the access was emulated */
static int svc_mmio_emulate(struct tinycvirt_vcpu *v)
{
    unsigned long gpa = (v->exit.htval << 2) | (v->exit.tval & 3);
    struct svc_insn_info in;
    uint64_t cause = v->exit.cause;

    if (cause == 20)                           /* insn guest-page fault */
        return -1;
    if (gpa >= SVC_RV_DOORBELL_GPA
        && gpa < SVC_RV_DOORBELL_GPA + 4096)
        return svc_doorbell_access(v, cause == 23);
    if (!svc_decode_insn(v->regs.pc, &in))
        return -1;
    if (!(gpa >= SVC_RV_UART_PA && gpa < SVC_RV_UART_PA + 8)
        && !(gpa >= SVC_RV_PLIC_PA
             && gpa < SVC_RV_PLIC_PA + 0x4000000))
        return -1;                             /* outside the model */
    if (in.is_store) {
        svc_dev_write(gpa, svc_get_x(v, in.reg), in.size);
    } else {
        uint64_t val = svc_dev_read(gpa, in.size);
        if (in.is_signed) {
            if (in.size == 1)
                val = (uint64_t)(int64_t)(int8_t)val;
            else if (in.size == 2)
                val = (uint64_t)(int64_t)(int16_t)val;
            else if (in.size == 4)
                val = (uint64_t)(int64_t)(int32_t)val;
        }
        svc_set_x(v, in.reg, val);
    }
    v->regs.pc += in.len;
    return 0;
}

/* ------------------------------------------------------------ */
/* The exit handler (the framework's own; no user callback)     */
/* ------------------------------------------------------------ */

static unsigned long svc_pump_exits;
static unsigned long svc_pump_budget;
static int svc_bad;

static enum tinycvirt_exit_decision svc_on_exit(
    struct tinycvirt_vcpu *v, void *ctx)
{
    (void)ctx;
    svc_n_exits++;
    svc_pump_exits++;

    switch (v->exit.reason) {
    case TINYCVIRT_EXIT_INTERRUPT:
        break;
    case TINYCVIRT_EXIT_HYPERCALL:
        if (v->exit.cause == 10) {             /* ecall from VS */
            if (svc_sbi_dispatch(v)) {
                tinycvirt_vcpu_terminate(v);
                return TINYCVIRT_EXIT_TERMINATE;
            }
        } else if (v->exit.cause == 8) {
            /* ecall from VU: a guest userspace syscall; the
             * guest kernel owns it - reflect it (the library
             * delegates nothing, hedeleg 0) */
            tinycvirt_vcpu_inject_exception(v, 8, 0, v->regs.pc);
        } else {
            svc_bad = 1;
        }
        break;
    case TINYCVIRT_EXIT_MMIO:
        if (svc_mmio_emulate(v) != 0)
            svc_bad = 1;
        break;
    case TINYCVIRT_EXIT_EXCEPTION:
        if (v->exit.cause == 22) {             /* virtual instruction */
            unsigned h, h2, w;
            if (svc_insn_half(v->regs.pc, &h) != 0 ||
                svc_insn_half(v->regs.pc + 2, &h2) != 0)
                h = h2 = 0;
            w = h | (h2 << 16);
            if (w == 0x10500073ul) {           /* WFI: idle as NOP */
                v->regs.pc += 4;
                break;
            }
        }
        /* the guest's own synchronous traps are its kernel's
         * business: reflect them verbatim */
        tinycvirt_vcpu_inject_exception(v, v->exit.cause,
                                           v->exit.tval, v->regs.pc);
        break;
    default:
        svc_bad = 1;
        break;
    }

    if (svc_bad) {
        tinycvirt_vcpu_terminate(v);
        return TINYCVIRT_EXIT_TERMINATE;
    }
    svc_plic_pump();
    if (svc_pump_exits >= svc_pump_budget)
        tinycvirt_vcpu_pause(v);
    return TINYCVIRT_EXIT_RESUME;
}

/* ------------------------------------------------------------ */
/* The machine contract                                         */
/* ------------------------------------------------------------ */

int tinycvirt_svc_machine_start(const void *image,
                                unsigned long image_size)
{
    const struct tinycvirt_svc_image_hdr *hdr = image;
    const uint8_t *base = (const uint8_t *)image;
    unsigned long gpa;
    int rc;

    if (svc_up)
        return TINYCVIRT_E_STATE;
    if (!image)
        return TINYCVIRT_SVC_E_NOIMAGE;  /* this machine
        builds the service from a combined image; the boot
        handoff carries none it could use */
    /* No presence probe here: the library's probe reads
     * hstatus, whose premise is the bare seat's boot
     * contract (a payload that runs at all runs in HS).
     * This machine's seat is the CoVE host VM, where the
     * hypervisor state is virtual: on the round's rig the
     * read is delivered to the payload's own trap vector
     * as an illegal instruction, which a payload without
     * a guest in flight has no handler for (measured -
     * see the round's CHECK).  Presence in this seat is
     * proven by operation instead: the VM creation below
     * either takes or reports its own failure. */

    /* place the image's three parts at the contract
     * addresses (the client validated the header already;
     * the bounds are re-checked here because the machine is
     * the side that copies) */
    if (hdr->kernel_off + hdr->kernel_size > image_size
        || hdr->initrd_off + hdr->initrd_size > image_size
        || hdr->dtb_off + hdr->dtb_size > image_size)
        return TINYCVIRT_SVC_E_BADIMAGE;
    memcpy((void *)SVC_RV_RAM_GPA, base + hdr->kernel_off,
           hdr->kernel_size);
    memcpy((void *)SVC_RV_DTB_GPA, base + hdr->dtb_off,
           hdr->dtb_size);
    memcpy((void *)SVC_RV_INITRD_GPA, base + hdr->initrd_off,
           hdr->initrd_size);

    /* the channel window starts zeroed; its header is the
     * machine's to lay down, the rings and the daemon's
     * fields are the daemon's from there */
    memset((void *)SVC_RV_WINDOW_GPA, 0, TINYCSVC_WINDOW_SIZE);
    {
        volatile struct tinycsvc_hdr *h =
            (volatile struct tinycsvc_hdr *)
            (unsigned long)SVC_RV_WINDOW_GPA;
        h->magic = TINYCSVC_MAGIC;
        h->version = TINYCSVC_PROTO_VER;
        h->data_off = TINYCSVC_DATA_OFF;
        h->data_size = TINYCSVC_DATA_SIZE;
    }

    /* Sstc for the guest timer, asked for by name: henvcfg.
     * STCE must take; where it does not, the VSTIP fallback
     * in the SBI dispatch carries the timer instead */
    tinycvirt_rv_henvcfg_write(tinycvirt_rv_henvcfg_read()
                               | (1ull << 63));
    svc_timer_sstc =
        (tinycvirt_rv_henvcfg_read() & (1ull << 63)) != 0;
    svc_timer_deadline = ~(unsigned long)0;
    /* Counters for the guest: rdtime and perf CSRs. */
    tinycvirt_rv_hcounteren_write(0xFFFFFFFFu);
    /* HS takes its own timer and external interrupts out of VS. */
    tinycvirt_rv_sie_write((1ull << 5) | (1ull << 9));

    rc = tinycvirt_vm_create(&svc_vm, svc_pool, sizeof svc_pool);
    if (rc != TINYCVIRT_OK)
        return rc;
    for (gpa = SVC_RV_RAM_GPA; gpa < SVC_RV_RAM_END; gpa += 4096) {
        rc = tinycvirt_vm_map(&svc_vm, gpa, gpa,
                                 TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return rc;
    }
    rc = tinycvirt_vcpu_create(&svc_vm, &svc_vcpu);
    if (rc != TINYCVIRT_OK)
        return rc;
    tinycvirt_vcpu_reset(&svc_vcpu, SVC_RV_RAM_GPA,
                            SVC_RV_GUEST_SP);
    tinycvirt_vcpu_set_reg(&svc_vcpu, 11, SVC_RV_DTB_GPA);

    svc_guest_off = 0;
    svc_guest_reset = 0;
    svc_bad = 0;
    svc_parked = 0;
    svc_up = 1;
    svc_con_puts("[svc-rv] service machine up, guest timer ");
    svc_con_puts(svc_timer_sstc ? "sstc\n" : "vstip-fallback\n");
    svc_con_flush();
    return 0;
}

void tinycvirt_svc_machine_stop(void)
{
    svc_con_flush();
    svc_up = 0;
}

int tinycvirt_svc_machine_alive(void)
{
    return svc_up && !svc_guest_off;
}

int tinycvirt_svc_machine_pump(unsigned long budget_exits)
{
    int rc;

    if (!svc_up || svc_guest_off)
        return -1;
    svc_pump_exits = 0;
    svc_pump_budget = budget_exits;
    svc_timer_pump();
    rc = tinycvirt_vcpu_run(&svc_vcpu, svc_on_exit, 0);
    svc_timer_pump();
    svc_con_flush();
    if (svc_guest_off || svc_bad || rc < 0)
        return -1;
    return 0;
}

void tinycvirt_svc_machine_doorbell(void)
{
    if (!svc_parked)
        return;
    /* complete the parked doorbell load: the guest component
     * wakes to find its wait over and the request in the ring */
    tinycvirt_vcpu_set_reg(&svc_vcpu, svc_park_rd, 0);
    svc_vcpu.regs.pc += svc_park_len;
    svc_parked = 0;
    svc_n_doorbells++;
}

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    return (volatile uint8_t *)(unsigned long)SVC_RV_WINDOW_GPA;
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    if (exits) *exits = svc_n_exits;
    if (doorbells) *doorbells = svc_n_doorbells;
}
