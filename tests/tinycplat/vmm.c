/* Round 153: a minimal VMM written against the platform
 * library's public virtualization surface (tinycvirt.h) and
 * the platform device surface (tinycplat.h) - nothing else.
 * It boots a real arm64 Linux kernel (Image + initramfs +
 * device tree, all placed in memory by qemu's generic loader
 * before entry) at EL1 under stage-2 and services the guest
 * from the exit callback:
 *
 *   - PSCI over SMC (version, features, system off/reset;
 *     the single-vCPU subset),
 *   - a GICv2 distributor model (the guest's CPU interface
 *     is the real GICV, reached through a stage-2 mapping;
 *     the distributor page is trapped and emulated),
 *   - the guest's virtual and physical EL1 timers, presented
 *     through GIC list registers, with the hypervisor timer
 *     (CNTHP) as the wake source while the guest idles,
 *   - a PL011 model whose output goes straight to the VMM's
 *     own console and whose input is fed from the physical
 *     UART's receive FIFO.
 *
 * Address contract (qemu virt, gic-version=2,
 * virtualization=on):
 *
 *   0x40000000-0x40800000  the VMM itself - never mapped to
 *                          the guest, absent from the DT
 *   0x40800000-0x60000000  guest RAM (identity stage-2)
 *   0x41F00000             device tree blob (loader)
 *   0x42000000             kernel Image (loader)
 *   0x50000000             initramfs (loader)
 *   IPA 0x08010000         guest GICC -> PA 0x08040000 (GICV)
 *   IPA 0x08000000         GICD - trapped, emulated here
 *   IPA 0x09000000         PL011 - trapped, emulated here
 *
 * Exit codes: 0 = the guest powered itself off through
 * PSCI; 11-19 = setup failures in main's order; 21 = the
 * run loop ended without a PSCI power-off; 22 = an exit the
 * model does not cover (the log line above the summary names
 * it).
 */
#include "tinycvirt.h"

#define RAM_IPA     0x40800000ul
#define RAM_SIZE    0x1F800000ul
#define DTB_IPA     0x41F00000ul
#define KERNEL_IPA  0x42000000ul
#define GUEST_SP    0x4F000000ul

#define GICD_IPA    0x08000000ul
#define GICC_IPA    0x08010000ul
#define GICV_PA     0x08040000ul
#define UART_IPA    0x09000000ul
#define UART_PA     0x09000000ul

#define INTID_CNTHP 26u
#define INTID_VTIM  27u
#define INTID_UART  33u
#define INTID_PTIM  30u

static struct tinycvirt_vm vm;
static struct tinycvirt_vcpu vcpu;
static uint8_t s2_pool[4 * 1024 * 1024] __attribute__((aligned(16384)));

/* ---------------- console helpers ---------------- */

static void log_s(const char *s) { tinycplat_puts(s); }
static void log_h(uint64_t v) { tinycplat_print_hex((long)v); }
static void log_d(uint64_t v) { tinycplat_print_dec((long)v); }

/* ---------------- statistics ---------------- */

static uint64_t n_exits, n_irq_exits, n_mmio_gicd, n_mmio_uart,
    n_mmio_other, n_psci, n_hvc, n_inj_vtim, n_inj_ptim,
    n_inj_uart, n_bad;
static int guest_off, guest_reset;

/* first-touch record for the two emulated devices: one bit
 * per register word in the device's 4 KiB page */
static uint8_t gicd_touch[128], uart_touch[128];
static void touch(uint8_t *bm, unsigned off)
{
    bm[(off >> 2) >> 3] |= (uint8_t)(1u << ((off >> 2) & 7));
}
static void print_touched(const char *name, const uint8_t *bm)
{
    unsigned i;
    int any = 0;
    log_s(name);
    for (i = 0; i < 1024; i++) {
        if (bm[i >> 3] & (1u << (i & 7))) {
            log_s(any ? "," : " ");
            log_h(i * 4);
            any = 1;
        }
    }
    if (!any)
        log_s(" (none)");
    log_s("\n");
}

/* ---------------- host physical UART input ---------------- */

static uint8_t rxq[512];
static unsigned rx_head, rx_tail;   /* head: next in, tail: next out */

static void rx_push(uint8_t b)
{
    unsigned n = (rx_head + 1) & 511;
    if (n != rx_tail) {
        rxq[rx_head] = b;
        rx_head = n;
    }
}
static int rx_pop(void)
{
    int b;
    if (rx_tail == rx_head)
        return -1;
    b = rxq[rx_tail];
    rx_tail = (rx_tail + 1) & 511;
    return b;
}
static int rx_any(void) { return rx_tail != rx_head; }

/* ---------------- GIC distributor model ----------------
 * The register file is a byte array; the set/clear register
 * families (enable, pending) keep their state in side arrays
 * the way the hardware does: writing ISENABLER sets enable
 * bits, writing ICENABLER clears them, both read back the
 * enable state.  Active state is never reported (an
 * interrupt's activity lives in the list registers, which
 * the guest observes through its own CPU interface). */

static uint8_t gicd_mem[4096];
static uint8_t gicd_en[32];       /* 256 intids */
static uint8_t gicd_pend[32];

static int gicd_enabled(unsigned id)
{
    return (gicd_en[id >> 3] >> (id & 7)) & 1;
}
static unsigned gicd_prio(unsigned id)
{
    return gicd_mem[0x400 + id];
}
static int gicd_dist_on(void)
{
    uint32_t ctlr;
    ctlr = gicd_mem[0] | (gicd_mem[1] << 8)
         | (gicd_mem[2] << 16) | ((uint32_t)gicd_mem[3] << 24);
    return (ctlr & 3) != 0;
}

static uint32_t gicd_read(unsigned off, unsigned size)
{
    uint32_t v = 0;
    unsigned i;
    if (off == 0x004)                 /* TYPER: 1 CPU, 256 intids */
        return size == 4 ? 7 : (7 >> (8 * (off & 3))) & 0xFF;
    if (off >= 0x100 && off < 0x120) {          /* ISENABLER */
        for (i = 0; i < size; i++)
            v |= (uint32_t)gicd_en[off - 0x100 + i] << (8 * i);
        return v;
    }
    if (off >= 0x180 && off < 0x1A0) {          /* ICENABLER */
        for (i = 0; i < size; i++)
            v |= (uint32_t)gicd_en[off - 0x180 + i] << (8 * i);
        return v;
    }
    if (off >= 0x200 && off < 0x220) {          /* ISPENDR */
        for (i = 0; i < size; i++)
            v |= (uint32_t)gicd_pend[off - 0x200 + i] << (8 * i);
        return v;
    }
    if (off >= 0x280 && off < 0x2A0) {          /* ICPENDR */
        for (i = 0; i < size; i++)
            v |= (uint32_t)gicd_pend[off - 0x280 + i] << (8 * i);
        return v;
    }
    if ((off >= 0x300 && off < 0x320) || (off >= 0x380 && off < 0x3A0))
        return 0;                               /* IS/ICACTIVER */
    for (i = 0; i < size; i++)
        v |= (uint32_t)gicd_mem[off + i] << (8 * i);
    return v;
}

static void gicd_write(unsigned off, uint32_t val, unsigned size)
{
    unsigned i;
    if (off >= 0xF00 && off < 0xF10)
        return;                     /* SGIR: no second CPU */
    for (i = 0; i < size; i++) {
        unsigned o = off + i;
        uint8_t b = (uint8_t)(val >> (8 * i));
        if (o >= 0x100 && o < 0x120)
            gicd_en[o - 0x100] |= b;
        else if (o >= 0x180 && o < 0x1A0)
            gicd_en[o - 0x180] &= (uint8_t)~b;
        else if (o >= 0x200 && o < 0x220)
            gicd_pend[o - 0x200] |= b;
        else if (o >= 0x280 && o < 0x2A0)
            gicd_pend[o - 0x280] &= (uint8_t)~b;
        else if ((o >= 0x300 && o < 0x320) || (o >= 0x380 && o < 0x3A0))
            ;                       /* active state: not modelled */
        else if (o >= 0xF00)
            ;                       /* SGI pending banks: dropped */
        else
            gicd_mem[o] = b;
    }
}

/* ---------------- PL011 model ----------------
 * Output bytes go straight to the physical UART (the VMM's
 * own console wire); input bytes come from the receive
 * queue the host interrupt service fills.  The transmit
 * FIFO drains instantly, so the transmit interrupt status
 * reads permanently asserted (FIFO below its trigger
 * level); the one-outstanding list-register discipline in
 * the pump keeps that level condition from re-presenting
 * until the guest has consumed it (a DR access, a mask
 * change, or the status going quiet retires the copy). */

static uint8_t pl011_mem[256];
static int lr_uart;               /* defined here, used by the pump */

static uint32_t pl011_ris(void)
{
    uint32_t ris = 1u << 5;                   /* TX: always room */
    if (rx_any())
        ris |= (1u << 4) | (1u << 6);         /* RX | RT */
    return ris;
}
static uint32_t pl011_mis(void)
{
    uint32_t imsc = 0;
    unsigned i;
    for (i = 0; i < 4; i++)
        imsc |= (uint32_t)pl011_mem[0x38 + i] << (8 * i);
    return pl011_ris() & imsc;
}

static uint32_t pl011_read(unsigned off, unsigned size)
{
    uint32_t v = 0;
    unsigned i;
    (void)size;
    switch (off & ~3u) {
    case 0x000: {                   /* DR */
        int b = rx_pop();
        return b < 0 ? 0 : (uint32_t)b;
    }
    case 0x018:                     /* FR */
        return (1u << 7) | (rx_any() ? 0 : (1u << 4));
    case 0x03C:                     /* RIS */
        return pl011_ris();
    case 0x040:                     /* MIS */
        return pl011_mis();
    case 0xFE0: return 0x11;
    case 0xFE4: return 0x10;
    case 0xFE8: return 0x14;
    case 0xFEC: return 0x00;
    case 0xFF0: return 0x0D;
    case 0xFF4: return 0xF0;
    case 0xFF8: return 0x05;
    case 0xFFC: return 0xB1;
    default:
        if (off < 0x100) {
            for (i = 0; i < size; i++)
                v |= (uint32_t)pl011_mem[off + i] << (8 * i);
            return v;
        }
        return 0;
    }
}

static void pl011_write(unsigned off, uint32_t val, unsigned size)
{
    unsigned i;
    if (off == 0x000) {                       /* DR */
        tinycplat_mmio_write32(UART_PA, val & 0xFF);
        lr_uart = 0;          /* the TX handler is draining */
        return;
    }
    if (off == 0x038)                         /* IMSC */
        lr_uart = 0;          /* mask change: re-present afresh */
    if (off == 0x044)                         /* ICR */
        return;
    if (off < 0x100)
        for (i = 0; i < size; i++)
            pl011_mem[off + i] = (uint8_t)(val >> (8 * i));
}

/* ---------------- host interrupt service ----------------
 * The physical lines the VMM itself consumes: CNTHP (PPI
 * 26, the guest timers' wake source) and the PL011 receive
 * line (SPI 33).  Called at the top of every exit; an
 * interrupt that arrived while host code ran is still
 * pending at the CPU interface and is picked up here. */

static void host_service(void)
{
    int guard;
    for (guard = 0; guard < 64; guard++) {
        uint32_t iar = tinycplat_gic_ack();
        unsigned id = iar & 0x3FF;
        if (id == 1023)
            break;
        if (id == INTID_UART) {
            while (!(tinycplat_mmio_read32(UART_PA + 0x18) & (1u << 4))) {
                uint32_t dr = tinycplat_mmio_read32(UART_PA);
                rx_push((uint8_t)dr);
            }
        }
        /* INTID_CNTHP: nothing to drain - the timer service
         * below re-evaluates the guest's timers */
        tinycplat_gic_eoi(iar);
    }
}

/* ---------------- guest timer service ---------------- */

static int pend_vtim, pend_ptim, lr_vtim, lr_ptim;

static void timer_service(void)
{
    uint64_t vctl = tinycvirt_a64_cntv_ctl_el0_read();
    if ((vctl & 1) && !(vctl & 2)) {
        if (vctl & 4)
            pend_vtim = 1;
        else
            lr_vtim = 0;      /* reprogrammed: LR consumed */
    }
    {
        uint32_t pctl = tinycplat_cntp_ctl_read();
        if ((pctl & 1) && !(pctl & 2)) {
            if (pctl & 4)
                pend_ptim = 1;
            else
                lr_ptim = 0;
        }
    }
    if (!pl011_mis())
        lr_uart = 0;
}

/* Point CNTHP at the nearest guest timer deadline so an
 * idling guest (WFI) wakes when its timer falls due. */
static void rearm_cnthp(void)
{
    uint64_t now = tinycplat_cntpct();
    uint64_t voff = tinycvirt_a64_cntvoff_el2_read();
    uint64_t next = ~0ull;
    uint64_t vctl = tinycvirt_a64_cntv_ctl_el0_read();
    if ((vctl & 1) && !(vctl & 2)) {
        uint64_t d = tinycvirt_a64_cntv_cval_el0_read() + voff;
        if (d > now && d < next)
            next = d;
    }
    {
        uint32_t pctl = tinycplat_cntp_ctl_read();
        if ((pctl & 1) && !(pctl & 2)) {
            int32_t tv = (int32_t)tinycplat_cntp_tval_read();
            if (tv > 0) {
                uint64_t d = now + (uint64_t)(uint32_t)tv;
                if (d < next)
                    next = d;
            }
        }
    }
    if (next != ~0ull) {
        tinycvirt_a64_cnthp_cval_el2_write(next);
        tinycvirt_a64_cnthp_ctl_el2_write(1);
    } else {
        tinycvirt_a64_cnthp_ctl_el2_write(0);
    }
}

static void pump(struct tinycvirt_vcpu *v)
{
    if (!gicd_dist_on())
        return;
    if (pend_vtim && !lr_vtim && gicd_enabled(INTID_VTIM)
        && tinycvirt_vcpu_inject_irq(v, INTID_VTIM,
                                         gicd_prio(INTID_VTIM))
               == TINYCVIRT_OK) {
        pend_vtim = 0;
        lr_vtim = 1;
        n_inj_vtim++;
    }
    if (pend_ptim && !lr_ptim && gicd_enabled(INTID_PTIM)
        && tinycvirt_vcpu_inject_irq(v, INTID_PTIM,
                                         gicd_prio(INTID_PTIM))
               == TINYCVIRT_OK) {
        pend_ptim = 0;
        lr_ptim = 1;
        n_inj_ptim++;
    }
    if (!lr_uart && pl011_mis() && gicd_enabled(INTID_UART)
        && tinycvirt_vcpu_inject_irq(v, INTID_UART,
                                         gicd_prio(INTID_UART))
               == TINYCVIRT_OK) {
        lr_uart = 1;
        n_inj_uart++;
    }
}

/* ---------------- PSCI (SMC) ---------------- */

#define PSCI_VERSION      0x84000000u
#define PSCI_FEATURES     0x8400000Au
#define PSCI_SYSTEM_OFF   0x84000008u
#define PSCI_SYSTEM_RESET 0x84000009u
#define MIGRATE_INFO_TYPE 0x84000006u
#define SMCCC_VERSION     0x80000000u
#define SMCCC_ARCH_FEAT   0x80000001u

static int psci(struct tinycvirt_vcpu *v)
{
    uint32_t fid = (uint32_t)v->regs.x[0];
    n_psci++;
    switch (fid) {
    case SMCCC_VERSION:
        v->regs.x[0] = 0x10000;               /* SMCCC v1.0 */
        return 0;
    case PSCI_VERSION:
        v->regs.x[0] = 0x10000;               /* PSCI v1.0 */
        return 0;
    case MIGRATE_INFO_TYPE:
        v->regs.x[0] = 2;                     /* no migration */
        return 0;
    case PSCI_FEATURES: {
        uint32_t q = (uint32_t)v->regs.x[1];
        v->regs.x[0] = (q == PSCI_VERSION) ? 0
                       : (uint64_t)(int64_t)-1;
        return 0;
    }
    case SMCCC_ARCH_FEAT:
        v->regs.x[0] = (uint64_t)(int64_t)-1; /* none offered */
        return 0;
    case PSCI_SYSTEM_OFF:
        guest_off = 1;
        return 1;
    case PSCI_SYSTEM_RESET:
        guest_reset = 1;
        return 1;
    default:
        v->regs.x[0] = (uint64_t)(int64_t)-1; /* NOT_SUPPORTED */
        return 0;
    }
}

/* ---------------- MMIO emulation ---------------- */

static int mmio_emulate(struct tinycvirt_vcpu *v)
{
    uint64_t esr = v->exit.esr;
    unsigned sas, srt, size;
    int wnr, sse;
    uint64_t ipa, val = 0;
    int is_uart, is_gicd;

    if (v->exit.ec == 0x20)
        return 0;                   /* instruction fetch on a device */
    if (!(esr & (1ull << 24)))
        return 0;                   /* no valid syndrome */
    sas = (unsigned)(esr >> 22) & 3;
    srt = (unsigned)(esr >> 16) & 31;
    sse = (int)(esr >> 21) & 1;
    wnr = (int)(esr >> 6) & 1;
    size = 1u << sas;
    ipa = ((v->exit.hpfar >> 4) << 12) | (v->exit.far & 0xFFF);

    is_gicd = ipa >= GICD_IPA && ipa < GICD_IPA + 0x10000;
    is_uart = ipa >= UART_IPA && ipa < UART_IPA + 0x1000;
    if (!is_gicd && !is_uart) {
        n_mmio_other++;
        log_s("[vmm] mmio outside the model: ipa=");
        log_h(ipa);
        log_s(" pc=");
        log_h(v->regs.pc);
        log_s("\n");
        return 0;
    }
    if (is_gicd) {
        n_mmio_gicd++;
        touch(gicd_touch, (unsigned)(ipa - GICD_IPA));
        if (wnr) {
            if (srt != 31)
                val = v->regs.x[srt];
            gicd_write((unsigned)(ipa - GICD_IPA), (uint32_t)val, size);
        } else {
            val = gicd_read((unsigned)(ipa - GICD_IPA), size);
        }
    } else {
        n_mmio_uart++;
        touch(uart_touch, (unsigned)(ipa - UART_IPA));
        if (wnr) {
            if (srt != 31)
                val = v->regs.x[srt];
            pl011_write((unsigned)(ipa - UART_IPA), (uint32_t)val, size);
        } else {
            val = pl011_read((unsigned)(ipa - UART_IPA), size);
            /* a guest draining the receive queue retires the
             * outstanding list-register copy of the UART
             * interrupt */
            if ((ipa - UART_IPA) == 0)
                lr_uart = 0;
        }
    }
    if (!wnr && srt != 31) {
        if (sse && size < 8) {
            unsigned sh = 8 * size;
            if (val & (1ull << (sh - 1)))
                val |= ~0ull << sh;
        }
        v->regs.x[srt] = val;
    }
    v->regs.pc += 4;
    return 1;
}

/* ---------------- the exit callback ---------------- */

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_vcpu *v,
                                            void *ctx)
{
    (void)ctx;
    n_exits++;
    host_service();
    switch (v->exit.reason) {
    case TINYCVIRT_EXIT_INTERRUPT:
        n_irq_exits++;
        break;
    case TINYCVIRT_EXIT_HYPERCALL:
        if (v->exit.ec == 0x17) {             /* SMC */
            int off = psci(v);
            /* the exit's pc names the SMC instruction
             * itself (an HVC exit names the following
             * instruction), so the call is retired by hand */
            v->regs.pc += 4;
            if (off) {
                tinycvirt_vcpu_terminate(v);
                return TINYCVIRT_EXIT_TERMINATE;
            }
        } else {                              /* HVC / SVC */
            n_hvc++;
            v->regs.x[0] = (uint64_t)(int64_t)-1;
        }
        break;
    case TINYCVIRT_EXIT_MMIO:
        if (!mmio_emulate(v)) {
            n_bad++;
            return TINYCVIRT_EXIT_TERMINATE;
        }
        break;
    case TINYCVIRT_EXIT_HLT:
        break;
    default:
        n_bad++;
        log_s("[vmm] unhandled exit: reason=");
        log_d((uint64_t)v->exit.reason);
        log_s(" ec=");
        log_h(v->exit.ec);
        log_s(" esr=");
        log_h(v->exit.esr);
        log_s(" far=");
        log_h(v->exit.far);
        log_s(" pc=");
        log_h(v->regs.pc);
        log_s("\n");
        return TINYCVIRT_EXIT_TERMINATE;
    }
    timer_service();
    pump(v);
    rearm_cnthp();
    return TINYCVIRT_EXIT_RESUME;
}

/* ---------------- main ---------------- */

int main(void)
{
    unsigned long off;
    unsigned i;
    int rc;

    tinycplat_console_bringup(0);
    log_s("[vmm] round153 minimal VMM: Linux under the public virt surface\n");

    if (!tinycvirt_supported())
        return 11;

    /* the guest may use its EL1 timers; EL2 observes them */
    tinycvirt_a64_cnthctl_el2_write(tinycvirt_a64_cnthctl_el2_read() | 3);
    tinycvirt_a64_cnthp_ctl_el2_write(0);
    log_s("[vmm] cntfrq=");
    log_h(tinycplat_cntfrq());
    log_s(" cntvoff=");
    log_h(tinycvirt_a64_cntvoff_el2_read());
    log_s("\n");

    rc = tinycvirt_vm_create(&vm, s2_pool, sizeof s2_pool, 1);
    if (rc != TINYCVIRT_OK)
        return 12;

    for (off = 0; off < RAM_SIZE; off += 4096) {
        rc = tinycvirt_vm_map(&vm, RAM_IPA + off, RAM_IPA + off,
                                  TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return 13;
    }
    rc = tinycvirt_vm_map(&vm, GICC_IPA, GICV_PA,
                              TINYCVIRT_S2_RW | TINYCVIRT_S2_DEVICE);
    if (rc != TINYCVIRT_OK)
        return 14;
    rc = tinycvirt_vm_map(&vm, GICC_IPA + 0x1000, GICV_PA + 0x1000,
                              TINYCVIRT_S2_RW | TINYCVIRT_S2_DEVICE);
    if (rc != TINYCVIRT_OK)
        return 15;
    tinycvirt_a64_tlbi_stage2_all();

    /* the distributor model starts empty except the banked
     * target bytes, which hardware reads back as the running
     * CPU's mask */
    for (i = 0; i < 32; i++)
        gicd_mem[0x800 + i] = 1;

    /* the VMM's own interrupt lines on the physical GIC;
     * the physical UART raises its line only for the receive
     * sources its own mask register enables */
    tinycplat_mmio_write32(UART_PA + 0x38, (1u << 4) | (1u << 6));
    tinycplat_state.ctrl_base = 0x08000000ul;
    tinycplat_state.ctrl_base2 = 0x08010000ul;
    tinycplat_controller_init();
    tinycplat_gic_set_priority((int)INTID_CNTHP, 0xA0);
    tinycplat_gic_set_priority((int)INTID_UART, 0xA0);
    tinycplat_gic_set_target((int)INTID_UART, 1);
    tinycplat_gic_enable_intid((int)INTID_CNTHP, 1);
    tinycplat_gic_enable_intid((int)INTID_UART, 1);

    rc = tinycvirt_vcpu_create(&vm, &vcpu);
    if (rc != TINYCVIRT_OK)
        return 16;
    tinycvirt_vcpu_reset(&vcpu, KERNEL_IPA, GUEST_SP);
    tinycvirt_vcpu_set_reg(&vcpu, TINYCVIRT_REG_X0, DTB_IPA);

    log_s("[vmm] entering guest: kernel=");
    log_h(KERNEL_IPA);
    log_s(" dtb=");
    log_h(DTB_IPA);
    log_s("\n");
    rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);

    log_s("[vmm] run ended rc=");
    log_d((uint64_t)(int64_t)rc);
    log_s(" off=");
    log_d((uint64_t)guest_off);
    log_s(" reset=");
    log_d((uint64_t)guest_reset);
    log_s(" exits=");
    log_d(n_exits);
    log_s(" irq=");
    log_d(n_irq_exits);
    log_s("\n[vmm] mmio gicd=");
    log_d(n_mmio_gicd);
    log_s(" uart=");
    log_d(n_mmio_uart);
    log_s(" other=");
    log_d(n_mmio_other);
    log_s(" psci=");
    log_d(n_psci);
    log_s(" hvc=");
    log_d(n_hvc);
    log_s(" bad=");
    log_d(n_bad);
    log_s("\n[vmm] injected vtim=");
    log_d(n_inj_vtim);
    log_s(" ptim=");
    log_d(n_inj_ptim);
    log_s(" uart=");
    log_d(n_inj_uart);
    log_s("\n");
    print_touched("[vmm] gicd touched:", gicd_touch);
    print_touched("[vmm] uart touched:", uart_touch);

    if (guest_off)
        return 0;
    if (n_bad)
        return 22;
    return 21;
}
