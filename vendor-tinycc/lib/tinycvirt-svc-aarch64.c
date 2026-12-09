/* tinycvirt-svc-aarch64.c - the service machine, aarch64:
 * the framework-internal half of the service component.
 *
 * It builds one VM on the public virt and passthrough
 * surfaces and runs a service Linux in it: RAM identity-
 * mapped at 0x60000000, the image's kernel / initramfs /
 * device tree copied in, the machine's storage and network
 * devices assigned whole through the passthrough surface
 * (SMMU-isolated, config-mediated, INTx forwarded), a GIC
 * distributor model and a PL011 model of the same shape the
 * round-153 minimal VMM used, PSCI answered for the single
 * vCPU, and the service channel: a shared window mapped at
 * IPA 0x0B000000 and a doorbell page at IPA 0x0B200000 whose
 * translation is absent, so a guest write to it traps here.
 *
 * Every exit of this VM is serviced by the static handler
 * in this file.  The handler is not registered anywhere a
 * user program can reach, the VM and vCPU objects are
 * static to this unit, and the handler never calls the
 * interception chain's forward leg: no callback a user
 * registered - per-vCPU or as the chain backend - can ever
 * be invoked for the service VM.
 *
 * The guest is run in slices from tinycvirt_svc_machine_
 * pump(): the handler counts exits against the slice budget
 * and pauses the vCPU when it is spent, so a pump always
 * returns - a guest that stops exiting (idle in WFI) still
 * exits on its timers, which the timer service below keeps
 * armed through the hypervisor timer.
 */
#include "tinycvirt-svc-int.h"
#include "tinycvirt-pt.h"
#include "tinycplat-pci.h"

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* the service machine's fixed layout (the device tree in
 * the service image describes the same addresses) */
#define SVC_RAM_IPA    0x60000000ul
#define SVC_RAM_SIZE   0x10000000ul
#define SVC_KERNEL_IPA 0x60200000ul
#define SVC_INITRD_IPA 0x62000000ul
#define SVC_DTB_IPA    0x64000000ul
#define SVC_GUEST_SP   0x6F000000ul
#define SVC_WIN_IPA    0x0B000000ul
#define SVC_WIN_PA     0x70000000ul
#define SVC_BELL_IPA   0x0B200000ul
#define SVC_IOWIN_IPA  0x0C000000ul   /* PCI I/O window (DT ranges) */
#define SVC_IOWIN_SIZE 0x10000ul
#define SVC_ECAM_IPA   0x3F000000ul
#define SVC_SMMU_BASE  0x09050000ul

#define GICD_IPA  0x08000000ul
#define GICC_IPA  0x08010000ul
#define GICV_PA   0x08040000ul
#define V2M_IPA   0x08020000ul
#define UART_IPA  0x09000000ul
#define UART_PA   0x09000000ul

#define INTID_CNTHP 26u
#define INTID_VTIM  27u
#define INTID_PTIM  30u
#define INTID_UART  33u
#define INTID_CHAN  72u    /* SPI 40: the channel doorbell */
#define MSI_FIRST   80u
#define MSI_LAST    143u

static struct tinycvirt_vm svc_vm;
static struct tinycvirt_vcpu svc_vcpu;

static uint8_t svc_s2_pool[4 * 1024 * 1024]
    __attribute__((aligned(16384)));
static struct tinycvirt_a64_smmu svc_smmu;
static int svc_smmu_ok;

#define SVC_MAX_ASSIGN 4
static struct tinycvirt_a64_pt_assign svc_assign[SVC_MAX_ASSIGN];
static int svc_n_assign;

static int svc_up;            /* the VM exists */
static int svc_guest_off;     /* PSCI off/reset or bad exit */
static uint64_t svc_n_exits;
static uint64_t svc_n_doorbells;
static unsigned long svc_budget;   /* exits left in this pump */
static int svc_budget_hit;
static uint64_t svc_pump_fuse;   /* counter value by which the
                                  * current pump call must have
                                  * returned; 0 = no pump active */


/* ---------------- console input queue ---------------- */

static uint8_t svc_rxq[512];
static unsigned svc_rx_head, svc_rx_tail;

static void svc_rx_push(uint8_t b)
{
    unsigned n = (svc_rx_head + 1) & 511;
    if (n != svc_rx_tail) {
        svc_rxq[svc_rx_head] = b;
        svc_rx_head = n;
    }
}
static int svc_rx_pop(void)
{
    int b;
    if (svc_rx_tail == svc_rx_head)
        return -1;
    b = svc_rxq[svc_rx_tail];
    svc_rx_tail = (svc_rx_tail + 1) & 511;
    return b;
}
static int svc_rx_any(void) { return svc_rx_tail != svc_rx_head; }

/* ---------------- GIC distributor model ----------------
 * The register semantics of the round-153 model, unchanged:
 * set/clear families keep their state in side arrays, active
 * state is not modelled (it lives in the list registers). */

static uint8_t svc_gicd_mem[4096];
static uint8_t svc_gicd_en[32];
static uint8_t svc_gicd_pend[32];

static int svc_gicd_enabled(unsigned id)
{
    return (svc_gicd_en[id >> 3] >> (id & 7)) & 1;
}
static unsigned svc_gicd_prio(unsigned id)
{
    return svc_gicd_mem[0x400 + id];
}
static int svc_gicd_dist_on(void)
{
    uint32_t ctlr = svc_gicd_mem[0] | (svc_gicd_mem[1] << 8)
        | (svc_gicd_mem[2] << 16) | ((uint32_t)svc_gicd_mem[3] << 24);
    return (ctlr & 3) != 0;
}

/* The passthrough forwarder's view of this guest's
 * distributor: the model above is the only distributor the
 * guest has, so its enable bits and priorities are what
 * forwarding must honour (the MSI path further down and the
 * locally presented lines already read the same model). */
static int svc_pt_virt_enabled(void *ctx, int vintid)
{
    (void)ctx;
    return svc_gicd_enabled((unsigned)vintid);
}
static unsigned svc_pt_virt_prio(void *ctx, int vintid)
{
    (void)ctx;
    return svc_gicd_prio((unsigned)vintid);
}


static uint32_t svc_gicd_read(unsigned off, unsigned size)
{
    uint32_t v = 0;
    unsigned i;
    if (off == 0x004)
        return size == 4 ? 7 : (7 >> (8 * (off & 3))) & 0xFF;
    if (off >= 0x100 && off < 0x120) {
        for (i = 0; i < size; i++)
            v |= (uint32_t)svc_gicd_en[off - 0x100 + i] << (8 * i);
        return v;
    }
    if (off >= 0x180 && off < 0x1A0) {
        for (i = 0; i < size; i++)
            v |= (uint32_t)svc_gicd_en[off - 0x180 + i] << (8 * i);
        return v;
    }
    if (off >= 0x200 && off < 0x220) {
        for (i = 0; i < size; i++)
            v |= (uint32_t)svc_gicd_pend[off - 0x200 + i] << (8 * i);
        return v;
    }
    if (off >= 0x280 && off < 0x2A0) {
        for (i = 0; i < size; i++)
            v |= (uint32_t)svc_gicd_pend[off - 0x280 + i] << (8 * i);
        return v;
    }
    if ((off >= 0x300 && off < 0x320) || (off >= 0x380 && off < 0x3A0))
        return 0;
    for (i = 0; i < size; i++)
        v |= (uint32_t)svc_gicd_mem[off + i] << (8 * i);
    return v;
}

static void svc_gicd_write(unsigned off, uint32_t val, unsigned size)
{
    unsigned i;
    if (off >= 0xF00 && off < 0xF10)
        return;
    for (i = 0; i < size; i++) {
        unsigned o = off + i;
        uint8_t b = (uint8_t)(val >> (8 * i));
        if (o >= 0x100 && o < 0x120)
            svc_gicd_en[o - 0x100] |= b;
        else if (o >= 0x180 && o < 0x1A0)
            svc_gicd_en[o - 0x180] &= (uint8_t)~b;
        else if (o >= 0x200 && o < 0x220)
            svc_gicd_pend[o - 0x200] |= b;
        else if (o >= 0x280 && o < 0x2A0)
            svc_gicd_pend[o - 0x280] &= (uint8_t)~b;
        else if ((o >= 0x300 && o < 0x320) || (o >= 0x380 && o < 0x3A0))
            ;
        else if (o >= 0xF00)
            ;
        else
            svc_gicd_mem[o] = b;
    }
}

/* ---------------- PL011 model ----------------
 * Output goes to the physical UART (the framework's own
 * console wire); input comes from the receive queue the
 * host interrupt service fills.  Same shape as round 153. */

static uint8_t svc_pl011_mem[256];
static int svc_lr_uart, svc_lr_vtim, svc_lr_ptim, svc_lr_chan;
static int svc_pend_vtim, svc_pend_ptim;
static int svc_bell_owed;
static uint64_t svc_msi_deferred[2];  /* physical MSIs taken
                          * but not yet presentable (the guest
                          * has not enabled the intid, no list
                          * register was free, or a copy of the
                          * same intid is still in flight): an
                          * MSI is an edge, so dropping one
                          * would lose the completion it
                          * announces; the upkeep retries the
                          * presentation until it lands, and
                          * while any presentation is owed the
                          * hypervisor timer is clamped to a
                          * short fuse so the retries are driven
                          * even when the guest is idle */


static uint32_t svc_pl011_ris(void)
{
    uint32_t ris = 1u << 5;
    if (svc_rx_any())
        ris |= (1u << 4) | (1u << 6);
    return ris;
}
static uint32_t svc_pl011_mis(void)
{
    uint32_t imsc = 0;
    unsigned i;
    for (i = 0; i < 4; i++)
        imsc |= (uint32_t)svc_pl011_mem[0x38 + i] << (8 * i);
    return svc_pl011_ris() & imsc;
}

static uint32_t svc_pl011_read(unsigned off, unsigned size)
{
    uint32_t v = 0;
    unsigned i;
    (void)size;
    switch (off & ~3u) {
    case 0x000: {
        int b = svc_rx_pop();
        return b < 0 ? 0 : (uint32_t)b;
    }
    case 0x018:
        return (1u << 7) | (svc_rx_any() ? 0 : (1u << 4));
    case 0x03C:
        return svc_pl011_ris();
    case 0x040:
        return svc_pl011_mis();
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
                v |= (uint32_t)svc_pl011_mem[off + i] << (8 * i);
            return v;
        }
        return 0;
    }
}

static void svc_pl011_write(unsigned off, uint32_t val, unsigned size)
{
    unsigned i;
    if (off == 0x000) {
        tinycplat_mmio_write32(UART_PA, val & 0xFF);
        svc_lr_uart = 0;
        return;
    }
    if (off == 0x038)
        svc_lr_uart = 0;
    if (off == 0x044)
        return;
    if (off < 0x100)
        for (i = 0; i < size; i++)
            svc_pl011_mem[off + i] = (uint8_t)(val >> (8 * i));
}

/* ---------------- host interrupt service ---------------- */

/* A physical MSI (a GICv2m SETSPI pulse from an assigned
 * device) is re-presented to the guest as the same intid:
 * the guest allocated that intid from its own v2m domain
 * and programmed the device with it.  The physical line is
 * never masked: an MSI is an edge, so a pulse on an enabled
 * line always interrupts the hypervisor and produces an
 * exit to present it.  Masking the line while a copy is in
 * flight would make its re-presentation depend on upkeep
 * running at some later exit - but the guest consumes the
 * copy without exiting and then idles, so the next
 * completion on that line would pend at the distributor,
 * disabled, and could never wake it: the exit the upkeep
 * waits for is exactly the one the masked line was supposed
 * to cause.  A pulse that arrives while a copy of the same
 * intid is still in flight joins the deferred set instead,
 * and is presented once the copy retires. */

static int svc_lr_holds(unsigned intid)
{
    uint32_t vtr = tinycplat_mmio_read32(
        svc_vm.gich_base + TINYCVIRT_A64_GICH_VTR);
    unsigned nlr = ((vtr & 0x1F) + 1), i;
    for (i = 0; i < nlr; i++) {
        uint32_t lr = tinycplat_mmio_read32(
            svc_vm.gich_base + TINYCVIRT_A64_GICH_LR0 + 4 * i);
        if ((lr & 0x3FF) == intid && ((lr >> 28) & 3) != 0)
            return 1;
    }
    return 0;
}

static void svc_msi_upkeep(void)
{
    unsigned id;
    for (id = MSI_FIRST; id <= MSI_LAST; id++) {
        uint64_t bit = 1ull << (id - MSI_FIRST < 64
                                ? id - MSI_FIRST : id - MSI_FIRST - 64);
        unsigned w = id - MSI_FIRST >= 64;
        if (svc_msi_deferred[w] & bit) {
            /* retry a deferred presentation: the guest may
             * have enabled the intid since, a list register
             * may be free now, and the copy that was in
             * flight may have retired */
            if (svc_gicd_enabled(id) && !svc_lr_holds(id)
                && tinycvirt_vcpu_inject_irq(
                       &svc_vcpu, id, svc_gicd_prio(id))
                       == TINYCVIRT_OK)
                svc_msi_deferred[w] &= ~bit;

        }
    }
}

static void svc_host_service(void)
{
    int guard;
    for (guard = 0; guard < 64; guard++) {
        int id = tinycvirt_a64_pt_irq_read_ack();
        unsigned uid;
        if (id < 0)
            break;
        uid = (unsigned)id;
        if (uid == INTID_UART) {
            while (!(tinycplat_mmio_read32(UART_PA + 0x18)
                     & (1u << 4))) {
                uint32_t dr = tinycplat_mmio_read32(UART_PA);
                svc_rx_push((uint8_t)dr);
            }
            tinycvirt_a64_pt_irq_drop(id);
        } else if (uid == INTID_CNTHP) {
            tinycvirt_a64_pt_irq_drop(id);
        } else if (uid >= MSI_FIRST && uid <= MSI_LAST) {
            /* present the virtual copy and finish the
             * physical interrupt; the physical line stays
             * enabled, so the next pulse interrupts again
             * however the guest is running.  When the copy
             * cannot be presented yet the physical interrupt
             * is still finished, but the event is kept in
             * the deferred set: an MSI is an edge, and the

             * completion it announces must reach the guest
             * exactly once, however late. */
            unsigned w = uid - MSI_FIRST >= 64;
            uint64_t bit = 1ull << (uid - MSI_FIRST - (w ? 64 : 0));
            if (svc_gicd_enabled(uid) && !svc_lr_holds(uid)
                && tinycvirt_vcpu_inject_irq(
                       &svc_vcpu, uid, svc_gicd_prio(uid))
                       == TINYCVIRT_OK) {
                /* presented */

            } else {
                /* not presented: either the guest has not
                 * enabled the intid or no list register was
                 * free - and also when a copy is already in
                 * flight, since this pulse may announce a
                 * completion the in-flight copy predates.
                 * A deferred copy presented after the
                 * in-flight one retires costs at worst a
                 * spurious interrupt; a lost one costs the
                 * completion. */
                svc_msi_deferred[w] |= bit;
            }
            tinycvirt_a64_pt_irq_drop(id);
        } else {
            /* a device INTx nobody forwarded (the
             * passthrough handler runs before this service
             * and claims its own), or a stray line: finish
             * it so it cannot storm */
            tinycvirt_a64_pt_irq_drop(id);
        }
    }
}

/* ---------------- guest timer service ---------------- */

static void svc_timer_service(void)
{
    /* The pending level is recomputed from the timer's current
     * control register on every pass, and the in-flight level
     * is read back from the list registers themselves: the
     * guest may reprogram the compare value and let it expire
     * again entirely between two exits, so an in-flight flag
     * cleared only when an exit happens to observe the status
     * bit low would wedge the line asserted-but-unpresented. */
    uint64_t vctl = tinycvirt_a64_cntv_ctl_el0_read();
    svc_pend_vtim = ((vctl & 1) && !(vctl & 2) && (vctl & 4)) ? 1 : 0;
    svc_lr_vtim = svc_lr_holds(INTID_VTIM);
    {
        uint32_t pctl = tinycplat_cntp_ctl_read();
        svc_pend_ptim = ((pctl & 1) && !(pctl & 2) && (pctl & 4)) ? 1 : 0;
        svc_lr_ptim = svc_lr_holds(INTID_PTIM);
    }
    if (!svc_pl011_mis())
        svc_lr_uart = 0;
}

static void svc_rearm_cnthp(void)
{
    uint64_t now = tinycplat_cntpct();
    uint64_t voff = tinycvirt_a64_cntvoff_el2_read();
    uint64_t next = ~0ull;
    uint64_t vctl = tinycvirt_a64_cntv_ctl_el0_read();
    if ((vctl & 1) && !(vctl & 2)) {
        /* the virtual counter reads physical + voff, so the
         * compare value falls due at physical cval - voff */
        uint64_t d = tinycvirt_a64_cntv_cval_el0_read() - voff;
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
    if (svc_msi_deferred[0] | svc_msi_deferred[1]) {
        /* a deferred MSI presentation is owed: clamp the
         * hypervisor timer to a short fuse so the upkeep
         * retries it even if the guest has no timer of its
         * own coming due - an idle guest produces no exits
         * for the retry to ride on.  The firing itself
         * presents nothing; the timer service recomputes
         * the guest-visible pending levels from the timer
         * registers, so an early wake is harmless. */
        uint64_t fuse = now + tinycplat_cntfrq() / 1000;
        if (fuse < next)
            next = fuse;
    }
    if (svc_pump_fuse && svc_pump_fuse < next) {
        /* a pump call is outstanding.  The client half of
         * the framework shares this CPU and can only make
         * progress between pump calls, so the call carries
         * a time bound as well as its exit budget: never
         * let the hypervisor timer sleep past the pump's
         * deadline.  Without the clamp, a guest that has
         * finished its work and idled in WFI - no exits, no
         * timer of its own due - would keep one pump call
         * waiting inside the guest forever, and the client
         * would never observe the completions the guest
         * already posted. */
        next = svc_pump_fuse;
    }

    if (next != ~0ull) {
        tinycvirt_a64_cnthp_cval_el2_write(next);
        tinycvirt_a64_cnthp_ctl_el2_write(1);
    } else {
        tinycvirt_a64_cnthp_ctl_el2_write(0);
    }
}

/* present the pending virtual lines, one list-register copy
 * each, the round-153 discipline */
static void svc_pump_lines(struct tinycvirt_vcpu *v)

{
    if (!svc_gicd_dist_on())
        return;
    if (svc_pend_vtim && !svc_lr_vtim && svc_gicd_enabled(INTID_VTIM)
        && tinycvirt_vcpu_inject_irq(v, INTID_VTIM,

                                         svc_gicd_prio(INTID_VTIM))
               == TINYCVIRT_OK) {
        svc_pend_vtim = 0;
        svc_lr_vtim = 1;
    }
    if (svc_pend_ptim && !svc_lr_ptim && svc_gicd_enabled(INTID_PTIM)
        && tinycvirt_vcpu_inject_irq(v, INTID_PTIM,

                                         svc_gicd_prio(INTID_PTIM))
               == TINYCVIRT_OK) {
        svc_pend_ptim = 0;
        svc_lr_ptim = 1;
    }
    if (!svc_lr_uart && svc_pl011_mis() && svc_gicd_enabled(INTID_UART)
        && tinycvirt_vcpu_inject_irq(v, INTID_UART,

                                         svc_gicd_prio(INTID_UART))
               == TINYCVIRT_OK)
        svc_lr_uart = 1;
    if (svc_bell_owed && !svc_lr_chan && svc_gicd_enabled(INTID_CHAN)
        && tinycvirt_vcpu_inject_irq(v, INTID_CHAN,

                                         svc_gicd_prio(INTID_CHAN))
               == TINYCVIRT_OK) {
        svc_bell_owed = 0;
        svc_lr_chan = 1;
        svc_n_doorbells++;
    }
}

/* ---------------- PSCI (SMC) ---------------- */

#define SVC_PSCI_VERSION      0x84000000u
#define SVC_PSCI_FEATURES     0x8400000Au
#define SVC_PSCI_SYSTEM_OFF   0x84000008u
#define SVC_PSCI_SYSTEM_RESET 0x84000009u
#define SVC_MIGRATE_INFO_TYPE 0x84000006u
#define SVC_SMCCC_VERSION     0x80000000u
#define SVC_SMCCC_ARCH_FEAT   0x80000001u

static int svc_psci(struct tinycvirt_vcpu *v)

{
    uint32_t fid = (uint32_t)v->regs.x[0];
    switch (fid) {
    case SVC_SMCCC_VERSION:
        v->regs.x[0] = 0x10000;
        return 0;
    case SVC_PSCI_VERSION:
        v->regs.x[0] = 0x10000;
        return 0;
    case SVC_MIGRATE_INFO_TYPE:
        v->regs.x[0] = 2;
        return 0;
    case SVC_PSCI_FEATURES: {
        uint32_t q = (uint32_t)v->regs.x[1];
        v->regs.x[0] = (q == SVC_PSCI_VERSION) ? 0
                       : (uint64_t)(int64_t)-1;
        return 0;
    }
    case SVC_SMCCC_ARCH_FEAT:
        v->regs.x[0] = (uint64_t)(int64_t)-1;
        return 0;
    case SVC_PSCI_SYSTEM_OFF:
    case SVC_PSCI_SYSTEM_RESET:
        svc_guest_off = 1;
        return 1;
    default:
        v->regs.x[0] = (uint64_t)(int64_t)-1;
        return 0;
    }
}

/* ---------------- MMIO dispatch ---------------- */

static int svc_mmio(struct tinycvirt_vcpu *v, uint64_t ipa)

{
    uint64_t esr = v->exit.esr;
    unsigned sas, srt, size;
    int wnr, sse;
    uint64_t val = 0;

    if (v->exit.ec == 0x20)
        return 0;
    if (!(esr & (1ull << 24)))
        return 0;
    sas = (unsigned)(esr >> 22) & 3;
    srt = (unsigned)(esr >> 16) & 31;
    sse = (int)(esr >> 21) & 1;
    wnr = (int)(esr >> 6) & 1;
    size = 1u << sas;

    if (ipa >= SVC_BELL_IPA && ipa < SVC_BELL_IPA + 0x1000) {
        /* the guest->framework doorbell: the daemon rang
         * after posting completions.  The ring scan is the
         * client's business (it happens when this pump
         * returns); here the write is simply retired, and
         * the outstanding doorbell copy is consumed. */
        svc_lr_chan = 0;
        v->regs.pc += 4;
        return 1;
    }
    if (ipa >= SVC_IOWIN_IPA && ipa < SVC_IOWIN_IPA + SVC_IOWIN_SIZE) {
        /* PCI I/O space: the device tree gives the guest's
         * host bridge an I/O window at this IPA, so the
         * guest's port accesses arrive here as MMIO.  The
         * offset within the window is the port; the assigned
         * device whose I/O BAR currently covers that port
         * receives the access at its physical BAR address. */
        uint64_t port = ipa - SVC_IOWIN_IPA;
        uint64_t pa = 0;
        int ai, bi, hit = 0;
        for (ai = 0; ai < svc_n_assign && !hit; ai++) {
            for (bi = 0; bi < 6; bi++) {
                struct tinycvirt_a64_pt_bar *b =
                    &svc_assign[ai].bars[bi];
                uint64_t base;
                if (!b->size || !(b->guest_raw & 1))
                    continue;
                base = b->guest_raw & ~(b->size - 1) & ~0x3ull;
                if (port >= base && port < base + b->size) {
                    /* b->pa is the port the host side assigned
                     * this BAR; the device itself sits behind
                     * the host I/O window at pio_base + port */
                    pa = tinycplat_pci_state.pio_base + b->pa
                        + (port - base);
                    hit = 1;
                    break;
                }
            }
        }
        if (!hit)
            return 0;
        if (wnr) {
            if (srt != 31)
                val = v->regs.x[srt];
            switch (size) {
            case 1: tinycplat_mmio_write8(pa, (uint8_t)val); break;
            case 2: tinycplat_mmio_write16(pa, (uint16_t)val); break;
            case 4: tinycplat_mmio_write32(pa, (uint32_t)val); break;
            default: tinycplat_mmio_write64(pa, val); break;
            }
        } else {
            switch (size) {
            case 1: val = tinycplat_mmio_read8(pa); break;
            case 2: val = tinycplat_mmio_read16(pa); break;
            case 4: val = tinycplat_mmio_read32(pa); break;
            default: val = tinycplat_mmio_read64(pa); break;
            }
        }
    } else if (ipa >= GICD_IPA && ipa < GICD_IPA + 0x10000) {
        if (wnr) {
            if (srt != 31)
                val = v->regs.x[srt];
            svc_gicd_write((unsigned)(ipa - GICD_IPA),
                           (uint32_t)val, size);
        } else {
            val = svc_gicd_read((unsigned)(ipa - GICD_IPA), size);
        }
    } else if (ipa >= UART_IPA && ipa < UART_IPA + 0x1000) {
        if (wnr) {
            if (srt != 31)
                val = v->regs.x[srt];
            svc_pl011_write((unsigned)(ipa - UART_IPA),
                            (uint32_t)val, size);
        } else {
            val = svc_pl011_read((unsigned)(ipa - UART_IPA), size);
            if ((ipa - UART_IPA) == 0)
                svc_lr_uart = 0;
        }
    } else {
        return 0;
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

/* ---------------- the internal exit handler ----------------
 * Static, unregistered, and the only handler this VM ever
 * runs under.  It never calls tinycvirt_exit_forward:

 * the service VM's exits have no backend leg and no user
 * leg - they are the framework's own housekeeping. */

static enum tinycvirt_exit_decision svc_on_exit(
    struct tinycvirt_vcpu *v, void *ctx)

{
    int i;
    (void)ctx;
    svc_n_exits++;

    /* the passthrough mechanisms first: interrupt
     * forwarding and config mediation for the assigned
     * devices, plus their mask upkeep on every exit */
    for (i = 0; i < svc_n_assign; i++) {
        if (tinycvirt_a64_pt_handle_exit(&svc_assign[i], v,
                                         &v->exit))
            goto serviced;
    }
    svc_host_service();
    svc_msi_upkeep();

    switch (v->exit.reason) {
    case TINYCVIRT_EXIT_INTERRUPT:
        break;
    case TINYCVIRT_EXIT_HYPERCALL:
        if (v->exit.ec == 0x17) {             /* SMC */
            int off = svc_psci(v);
            v->regs.pc += 4;   /* the exit names the SMC */
            if (off) {
                tinycvirt_vcpu_terminate(v);

                return TINYCVIRT_EXIT_TERMINATE;
            }
        } else {                              /* HVC / SVC */
            v->regs.x[0] = (uint64_t)(int64_t)-1;
        }
        break;
    case TINYCVIRT_EXIT_MMIO: {
        uint64_t ipa = ((v->exit.hpfar >> 4) << 12)
                       | (v->exit.far & 0xFFF);
        if (!svc_mmio(v, ipa)) {
            if (ipa >= SVC_ECAM_IPA
                && ipa < SVC_ECAM_IPA + 0x10000000ul
                && tinycvirt_a64_pt_cfg_absent_handle(
                       v, &v->exit, SVC_ECAM_IPA))
                break;
            svc_guest_off = 1;
            tinycvirt_vcpu_terminate(v);

            return TINYCVIRT_EXIT_TERMINATE;
        }
        break;
    }
    case TINYCVIRT_EXIT_HLT:
        break;
    default:
        svc_guest_off = 1;
        tinycvirt_vcpu_terminate(v);

        return TINYCVIRT_EXIT_TERMINATE;
    }

serviced:
    svc_timer_service();
    svc_pump_lines(v);
    svc_rearm_cnthp();
    if (svc_pump_fuse && tinycplat_cntpct() >= svc_pump_fuse) {
        /* the pump's time bound is spent (the rearm above
         * has already presented whatever this pass owed
         * the guest): end the call so the client regains
         * the CPU.  Guest work is never dropped by this -
         * the client pumps again on its next slice. */
        svc_budget_hit = 1;
        tinycvirt_vcpu_pause(v);
    }
    if (svc_budget && --svc_budget == 0) {
        svc_budget_hit = 1;
        tinycvirt_vcpu_pause(v);

    }
    return TINYCVIRT_EXIT_RESUME;
}

/* ---------------- the machine contract ---------------- */

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    return (volatile uint8_t *)(unsigned long)SVC_WIN_PA;
}

void tinycvirt_svc_machine_doorbell(void)
{
    svc_bell_owed = 1;
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    *exits = svc_n_exits;
    *doorbells = svc_n_doorbells;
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
    svc_budget = budget_exits;
    svc_budget_hit = 0;
    /* Bound the call in time as well as in exits: the exit
     * budget alone starves the client whenever the guest
     * idles (an idle guest produces no exits, so the budget
     * is never consumed and the call never returns).  Arm
     * the hypervisor timer at the deadline if nothing
     * sooner is programmed; svc_rearm_cnthp keeps it
     * clamped there for the rest of the call, and the exit
     * handler pauses the vCPU when it fires. */
    svc_pump_fuse = tinycplat_cntpct() + tinycplat_cntfrq() / 50;
    if (!(tinycvirt_a64_cnthp_ctl_el2_read() & 1)
        || tinycvirt_a64_cnthp_cval_el2_read() > svc_pump_fuse) {
        tinycvirt_a64_cnthp_cval_el2_write(svc_pump_fuse);
        tinycvirt_a64_cnthp_ctl_el2_write(1);
    }
    rc = tinycvirt_vcpu_run(&svc_vcpu, svc_on_exit, 0);
    svc_pump_fuse = 0;

    if (svc_guest_off)
        return -1;
    if (rc == TINYCVIRT_RUN_TERMINATED)
        return -1;
    return 0;
}

/* assign one enumerated device to the service VM */
static int svc_assign_one(struct tinycplat_pci_dev *d)
{
    struct tinycvirt_a64_pt_options po;
    struct tinycvirt_a64_pt_assign *a;
    unsigned pin;
    int rc, i;

    if (svc_n_assign >= SVC_MAX_ASSIGN)
        return TINYCVIRT_E_NOMEM;
    a = &svc_assign[svc_n_assign];
    for (i = 0; i < (int)sizeof po; i++)
        ((uint8_t *)&po)[i] = 0;
    po.bar_ipa = 0;                    /* host addresses */
    po.cfg_ipa_base = SVC_ECAM_IPA;
    po.cfg_policy = TINYCVIRT_PT_CFG_MEDIATED;
    po.dma_mode = TINYCVIRT_PT_DMA_REQUIRE;
    pin = tinycplat_pci_cfg_read8(d->bus, d->dev, d->fn, 0x3D);
    if (pin >= 1 && pin <= 4) {
        /* the virt INTx swizzle, as the device tree in the
         * service image also describes it */
        po.pintid = 35 + (int)((d->dev + pin - 1) % 4);
        po.vintid = po.pintid;
    } else {
        po.pintid = -1;
        po.vintid = 0;
    }
    rc = tinycvirt_a64_pt_assign_device(a, &svc_vm,
                                        svc_smmu_ok ? &svc_smmu
                                                    : 0,
                                        d, &po);
    if (rc != TINYCVIRT_OK)
        return rc;
    a->virt_enabled = svc_pt_virt_enabled;
    a->virt_prio = svc_pt_virt_prio;
    a->virt_ctx = 0;

    svc_n_assign++;
    /* an NVMe speaks MSI-X; the guest cannot program the
     * capability itself (mediation keeps interrupt
     * programming with the framework), so enable it here -
     * the guest still writes the table entries through the
     * BAR and picks its own intids from its v2m domain */
    if (d->base_class == 0x01 && d->subclass == 0x08) {
        int entries, tbar, pbar;
        uint32_t toff, poff;
        if (tinycplat_pci_msix_info(d, &entries, &tbar, &toff,
                                    &pbar, &poff) == 0)
            tinycplat_pci_msix_enable(d, 1, 0);
    }
    return TINYCVIRT_OK;
}



int tinycvirt_svc_machine_start(const void *image,
                                unsigned long image_size)
{
    const struct tinycvirt_svc_image_hdr *h =
        (const struct tinycvirt_svc_image_hdr *)image;
    const uint8_t *img = (const uint8_t *)image;
    unsigned long off;
    unsigned i;
    int rc;

    (void)image_size;
    if (svc_up)
        return TINYCVIRT_E_STATE;

    /* model + channel state starts empty */
    memset(svc_gicd_mem, 0, sizeof svc_gicd_mem);
    memset(svc_gicd_en, 0, sizeof svc_gicd_en);
    memset(svc_gicd_pend, 0, sizeof svc_gicd_pend);
    memset(svc_pl011_mem, 0, sizeof svc_pl011_mem);
    svc_rx_head = svc_rx_tail = 0;
    svc_lr_uart = svc_lr_vtim = svc_lr_ptim = svc_lr_chan = 0;
    svc_pend_vtim = svc_pend_ptim = 0;
    svc_bell_owed = 0;

    svc_msi_deferred[0] = svc_msi_deferred[1] = 0;
    svc_guest_off = 0;
    svc_n_assign = 0;
    for (i = 0; i < 32; i++)
        svc_gicd_mem[0x800 + i] = 1;   /* banked target bytes */

    /* the channel window: header first, rings empty */
    {
        volatile struct tinycsvc_hdr *wh =
            (volatile struct tinycsvc_hdr *)
            (unsigned long)SVC_WIN_PA;
        memset((void *)(unsigned long)SVC_WIN_PA, 0,
               TINYCSVC_WINDOW_SIZE);
        wh->magic = TINYCSVC_MAGIC;
        wh->version = TINYCSVC_PROTO_VER;
        wh->data_off = TINYCSVC_DATA_OFF;
        wh->data_size = TINYCSVC_DATA_SIZE;
    }

    /* the image's three parts into guest RAM */
    memcpy((void *)(unsigned long)SVC_KERNEL_IPA,
           img + h->kernel_off, (unsigned long)h->kernel_size);
    memcpy((void *)(unsigned long)SVC_INITRD_IPA,
           img + h->initrd_off, (unsigned long)h->initrd_size);
    memcpy((void *)(unsigned long)SVC_DTB_IPA,
           img + h->dtb_off, (unsigned long)h->dtb_size);

    if (!tinycvirt_supported())

        return TINYCVIRT_E_NODEV;
    tinycvirt_a64_cnthctl_el2_write(
        tinycvirt_a64_cnthctl_el2_read() | 3);
    tinycvirt_a64_cnthp_ctl_el2_write(0);

    /* the framework's own physical lines: the console UART's
     * receive sources and the hypervisor timer */
    tinycplat_mmio_write32(UART_PA + 0x38, (1u << 4) | (1u << 6));
    tinycplat_state.ctrl_base = 0x08000000ul;
    tinycplat_state.ctrl_base2 = 0x08010000ul;
    tinycplat_controller_init();
    tinycplat_gic_set_priority((int)INTID_CNTHP, 0xA0);
    tinycplat_gic_set_priority((int)INTID_UART, 0xA0);
    tinycplat_gic_set_target((int)INTID_UART, 1);
    tinycplat_gic_enable_intid((int)INTID_CNTHP, 1);
    tinycplat_gic_enable_intid((int)INTID_UART, 1);
    /* the v2m MSI range: edge-triggered, toward CPU 0 */
    for (i = MSI_FIRST; i <= MSI_LAST; i++) {
        unsigned long cfgr = 0x08000000ul + 0xC00 + 4 * (i / 16);
        uint32_t v = tinycplat_mmio_read32(cfgr);
        v |= 1u << (2 * (i % 16) + 1);
        tinycplat_mmio_write32(cfgr, v);
        tinycplat_gic_set_priority((int)i, 0xA0);
        tinycplat_gic_set_target((int)i, 1);
        tinycplat_gic_enable_intid((int)i, 1);
    }

    rc = tinycvirt_vm_create(&svc_vm, svc_s2_pool,

                                 sizeof svc_s2_pool, 1);
    if (rc != TINYCVIRT_OK)
        return rc;
    for (off = 0; off < SVC_RAM_SIZE; off += 4096) {
        rc = tinycvirt_vm_map(&svc_vm, SVC_RAM_IPA + off,
                                  SVC_RAM_IPA + off,
                                  TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            goto fail_vm;
    }
    rc = tinycvirt_vm_map(&svc_vm, GICC_IPA, GICV_PA,
                              TINYCVIRT_S2_RW
                              | TINYCVIRT_S2_DEVICE);
    if (rc != TINYCVIRT_OK)
        goto fail_vm;
    rc = tinycvirt_vm_map(&svc_vm, GICC_IPA + 0x1000,
                              GICV_PA + 0x1000,
                              TINYCVIRT_S2_RW
                              | TINYCVIRT_S2_DEVICE);

    if (rc != TINYCVIRT_OK)
        goto fail_vm;
    /* the v2m frame page: a device's MSI message is a DMA
     * write under its own stream id, so the doorbell must be
     * reachable in the guest's IOVA space */
    rc = tinycvirt_vm_map(&svc_vm, V2M_IPA, V2M_IPA,
                              TINYCVIRT_S2_RW
                              | TINYCVIRT_S2_DEVICE);

    if (rc != TINYCVIRT_OK)
        goto fail_vm;
    /* the channel window */
    for (off = 0; off < TINYCSVC_WINDOW_SIZE; off += 4096) {
        rc = tinycvirt_vm_map(&svc_vm,
                                  SVC_WIN_IPA + off,
                                  SVC_WIN_PA + off,
                                  TINYCVIRT_S2_RW);

        if (rc != TINYCVIRT_OK)
            goto fail_vm;
    }
    tinycvirt_a64_tlbi_stage2_all();

    /* devices: enumerate, open the SMMU, assign */
    {
        struct tinycplat_pci_options popts;
        memset(&popts, 0, sizeof popts);
        rc = tinycplat_pci_bringup(&popts);
        if (rc != 0)
            goto fail_vm;
    }
    if (tinycplat_pci_scan() <= 0) {
        rc = TINYCVIRT_SVC_E_NODEV;
        goto fail_vm;
    }
    rc = tinycvirt_a64_smmu_open(&svc_smmu, SVC_SMMU_BASE);
    svc_smmu_ok = rc == TINYCVIRT_OK;
    {
        int n = 0, found = 0;
        struct tinycplat_pci_dev *d;
        while ((d = tinycplat_pci_find_class(0x02, n++)) != 0) {
            rc = svc_assign_one(d);
            if (rc != TINYCVIRT_OK)
                goto fail_assign;
            found = 1;
        }
        n = 0;
        while ((d = tinycplat_pci_find_class(0x01, n++)) != 0) {
            if (d->subclass != 0x08)
                continue;          /* NVMe only */
            rc = svc_assign_one(d);
            if (rc != TINYCVIRT_OK)
                goto fail_assign;
            found = 1;
        }
        if (!found) {
            rc = TINYCVIRT_SVC_E_NODEV;
            goto fail_assign;
        }
    }

    rc = tinycvirt_vcpu_create(&svc_vm, &svc_vcpu);
    if (rc != TINYCVIRT_OK)
        goto fail_assign;
    tinycvirt_vcpu_reset(&svc_vcpu, SVC_KERNEL_IPA,
                             SVC_GUEST_SP);
    tinycvirt_vcpu_set_reg(&svc_vcpu, TINYCVIRT_REG_X0,

                               SVC_DTB_IPA);
    svc_up = 1;
    return TINYCVIRT_OK;

fail_assign:
    while (svc_n_assign > 0) {
        svc_n_assign--;
        tinycvirt_a64_pt_release_device(&svc_assign[svc_n_assign]);
    }
fail_vm:
    tinycvirt_vm_destroy(&svc_vm);

    return rc;
}

void tinycvirt_svc_machine_stop(void)
{
    if (!svc_up)
        return;
    tinycvirt_vcpu_destroy(&svc_vcpu);

    while (svc_n_assign > 0) {
        svc_n_assign--;
        tinycvirt_a64_pt_release_device(&svc_assign[svc_n_assign]);
    }
    tinycvirt_vm_destroy(&svc_vm);

    svc_up = 0;
    svc_guest_off = 0;
}
