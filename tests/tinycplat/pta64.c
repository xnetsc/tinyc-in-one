/* aarch64 device passthrough acceptance: a flat hypervisor
 * payload assigns two real PCIe devices to a guest through
 * the passthrough layer (tinycvirt-pt.h) and the guest drives
 * them.  Machine: qemu virt with iommu=smmuv3 and
 * virtualization=on; devices: an e1000 on a socket netdev
 * (host peer in pt-peer.py) and an edu.
 *
 * What is proven, in order:
 *   HV  the SMMU opens (stage 2 supported), both devices are
 *       found by the round-144 pci face, the e1000 MAC is read
 *       from the real BAR on the host side.
 *   G0  config mediation: the guest reads the e1000's ids
 *       through the mediated ECAM view, sees its BAR at the
 *       assigned guest address, writes the BAR to a new guest
 *       address and finds the device there (stage 2 followed
 *       the shadow); an MSI capability write is swallowed
 *       (read-back unchanged); an unassigned function reads
 *       back all-ones (HIDDEN).
 *   G1  the guest brings the e1000 up at its new address:
 *       reset, MAC read back equal to the host-side value,
 *       rings built in guest RAM, interrupts unmasked.
 *   G2  the guest sends one probe frame (the host peer checks
 *       it byte for byte and answers), receives the reply,
 *       checks it byte for byte, and the receive interrupt
 *       arrives through the forwarding path: the guest's own
 *       handler runs with the virtual INTx id, reads the
 *       device cause register and EOIs its virtual CPU
 *       interface.
 *   G3  the guest DMAs with the edu both ways through the
 *       SMMU: RAM -> device buffer -> RAM, byte-checked.
 *   G4  the guest aims an edu DMA at an IPA the VM does not
 *       map; the hypervisor reads the SMMU event queue and
 *       finds the stage-2 translation fault naming the edu's
 *       stream and the target address.
 *   G5  MSI delivery: the hypervisor programmed the edu's
 *       MSI capability at the GICv2m doorbell before the run
 *       (the edu's raise path sends an MSI message; its
 *       MSI-X table is not consulted on that path) and mapped
 *       the doorbell page into the guest's IOVA space, since
 *       the message is a DMA write under the edu's stream id.
 *       The guest raises it and the hypervisor polls the
 *       physical acknowledge for the v2m SPI.  The outcome is
 *       reported either way (PT-MSI line); it is not part of
 *       the pass gate - the INTx path above is the proven
 *       forwarding mechanism.
 *
 * Prints PTA64-OK and returns 0 when G0-G4 all hold.
 */
#include "tinycvirt.h"
#include "tinycvirt-pt.h"

#define CODE_BASE 0x40100000ul
#define CODE_SIZE 0x200000ul
#define RAM_BASE  0x41000000ul
#define RAM_SIZE  0x1000000ul
#define GUEST_STACK 0x42000000ul
#define MAILBOX ((volatile uint64_t *)RAM_BASE)

#define ECAM_IPA   0x3F000000ull
#define SMMU_BASE  0x09050000ull
#define GICV_IPA   0x08040000ul

#define E1000_BAR_IPA 0x50000000ull
#define E1000_BAR_NEW 0x58000000ull
#define EDU_BAR_IPA   0x52000000ull

/* edu DMA playground: guest IPA window onto spare host RAM */
#define DMA_IPA  0x0E000000ull
#define DMA_PA   0x43000000ul
#define DMA_SPAN 0x10000ul
#define DMA_BAD  0x0F000000ull

#define VINT_E1000 40

static struct tinycvirt_vm vm;
static struct tinycvirt_vcpu vcpu;
static uint8_t s2_pool[1024 * 1024] __attribute__((aligned(8192)));
static struct tinycvirt_a64_smmu smmu;
static struct tinycvirt_a64_pt_assign as_e1000, as_edu;
static uint32_t edu_sid;
static int hv_fault_ok, hv_msi_id;

/* mailbox slots */
#define MB_G0   0
#define MB_G1   1
#define MB_G2   2
#define MB_G3   3
#define MB_G4   4
#define MB_IRQ  5
#define MB_ICR  6
#define MB_FAIL 7
#define MB_MAC0 10
#define MB_MAC1 11
#define MB_FAULT 13
#define MB_FTYPE 14
#define MB_FSID  15
#define MB_MSI  16

/* ---------------- shared helpers ---------------- */

static void hv_hvc(struct tinycvirt_a64_smc_args *a, uint64_t fn)
{
    int i;
    for (i = 0; i < 8; i++)
        a->x[i] = 0;
    a->x[0] = fn;
}

/* ---------------- the guest (EL1) ---------------- */

static volatile uint64_t g_bar;      /* current e1000 BAR IPA */
static volatile int g_irq_seen;
static uint8_t g_mac[6];

static void guest_fail(uint64_t code)
{
    struct tinycvirt_a64_smc_args a;
    MAILBOX[MB_FAIL] = code;
    hv_hvc(&a, 0xFF);
    a.x[1] = code;
    tinycvirt_a64_hvc_call(&a);
    for (;;)
        ;
}

static uint32_t rd32(uint64_t a)
{
    return *(volatile uint32_t *)(unsigned long)a;
}

static void wr32(uint64_t a, uint32_t v)
{
    *(volatile uint32_t *)(unsigned long)a = v;
}

static uint32_t ecam_rd(int bus, int dev, int fn, unsigned off)
{
    uint64_t a = ECAM_IPA + ((uint64_t)bus << 20)
        + ((uint64_t)dev << 15) + ((uint64_t)fn << 12) + off;
    return rd32(a);
}

static void ecam_wr(int bus, int dev, int fn, unsigned off, uint32_t v)
{
    uint64_t a = ECAM_IPA + ((uint64_t)bus << 20)
        + ((uint64_t)dev << 15) + ((uint64_t)fn << 12) + off;
    wr32(a, v);
}

/* find a capability of the given id in a function's mediated
 * config view; returns its offset or 0 */
static int guest_find_cap(int bus, int dev, int cap_id)
{
    int ptr = (int)(ecam_rd(bus, dev, 0, 0x34) & 0xFF);
    int guard;
    for (guard = 0; guard < 16 && ptr >= 0x40; guard++) {
        uint32_t hdr = ecam_rd(bus, dev, 0, (unsigned)ptr);
        if ((hdr & 0xFF) == (uint32_t)cap_id)
            return ptr;
        ptr = (int)((hdr >> 8) & 0xFF);
    }
    return 0;
}

/* the guest's own e1000 BDF + edu BDF, discovered in G0 */
static int g_e_bus, g_e_dev, g_edu_bus, g_edu_dev;

static void guest_find_devices(void)
{
    int dev;
    g_e_dev = g_edu_dev = -1;
    for (dev = 0; dev < 8; dev++) {
        uint32_t id = ecam_rd(0, dev, 0, 0x00);
        if (id == 0x100E8086ul) { g_e_bus = 0; g_e_dev = dev; }
        if (id == 0x11E81234ul) { g_edu_bus = 0; g_edu_dev = dev; }
    }
    if (g_e_dev < 0 || g_edu_dev < 0)
        guest_fail(50);
}

/* --- G0: config mediation --- */
static void guest_g0(void)
{
    uint32_t id, bar, msi_ctl_before;
    int msi_cap;

    guest_find_devices();
    id = ecam_rd(g_e_bus, g_e_dev, 0, 0x00);
    if (id != 0x100E8086ul)
        guest_fail(51);
    bar = ecam_rd(g_e_bus, g_e_dev, 0, 0x10);
    if (bar != (uint32_t)E1000_BAR_IPA)
        guest_fail(52);
    /* move the BAR: the shadow takes the new address and the
     * stage-2 window must follow */
    ecam_wr(g_e_bus, g_e_dev, 0, 0x10, (uint32_t)E1000_BAR_NEW);
    bar = ecam_rd(g_e_bus, g_e_dev, 0, 0x10);
    if (bar != (uint32_t)E1000_BAR_NEW)
        guest_fail(53);
    g_bar = E1000_BAR_NEW;
    /* the device answers at the new address: read the MAC */
    {
        uint32_t lo = rd32(g_bar + 0x5400), hi = rd32(g_bar + 0x5404);
        if ((uint16_t)lo != (uint16_t)MAILBOX[MB_MAC0]
            || (uint16_t)(lo >> 16) != (uint16_t)(MAILBOX[MB_MAC0] >> 16)
            || (uint16_t)hi != (uint16_t)MAILBOX[MB_MAC1])
            guest_fail(54);
        g_mac[0] = (uint8_t)lo; g_mac[1] = (uint8_t)(lo >> 8);
        g_mac[2] = (uint8_t)(lo >> 16); g_mac[3] = (uint8_t)(lo >> 24);
        g_mac[4] = (uint8_t)hi; g_mac[5] = (uint8_t)(hi >> 8);
    }
    /* MSI capability write must not take effect: qemu's
     * e1000 model carries no capability list at all, so the
     * swallow proof runs on the edu's MSI capability (the
     * mechanism is the same filter) */
    msi_cap = guest_find_cap(g_edu_bus, g_edu_dev, 0x05);
    if (!msi_cap)
        guest_fail(55);
    msi_ctl_before = ecam_rd(g_edu_bus, g_edu_dev, 0, (unsigned)msi_cap);
    ecam_wr(g_edu_bus, g_edu_dev, 0, (unsigned)msi_cap,
            msi_ctl_before ^ 0x00010000ul);   /* flip MSI enable */
    if (ecam_rd(g_edu_bus, g_edu_dev, 0, (unsigned)msi_cap)
        != msi_ctl_before)
        guest_fail(56);
    /* an unassigned function is hidden: all-ones reads */
    if (ecam_rd(0, 7, 0, 0x00) != 0xFFFFFFFFul)
        guest_fail(57);
    MAILBOX[MB_G0] = 0x600D6000ul;
}

/* --- e1000 plumbing (guest side) --- */
#define E_CTRL  0x0000
#define E_ICR   0x00C0
#define E_IMS   0x00D0
#define E_RCTL  0x0100
#define E_TCTL  0x0400
#define E_TIPG  0x0410
#define E_RDBAL 0x2800
#define E_RDBAH 0x2804
#define E_RDLEN 0x2808
#define E_RDH   0x2810
#define E_RDT   0x2818
#define E_TDBAL 0x3800
#define E_TDBAH 0x3804
#define E_TDLEN 0x3808
#define E_TDH   0x3810
#define E_TDT   0x3818

#define RX_RING 0x41001000ull
#define TX_RING 0x41002000ull
#define RX_BUF  0x41010000ull
#define TX_BUF  0x41020000ull
#define NDES    8

struct desc {
    uint64_t addr;
    uint16_t length, csum;
    uint8_t status, errors;
    uint16_t special;
};

static int guest_irq_handler(int irq, struct tinycplat_regs *frame,
                             void *ctx)
{
    (void)frame; (void)ctx;
    g_irq_seen = irq;
    /* reading the cause register deasserts the device line */
    MAILBOX[MB_ICR] = rd32(g_bar + E_ICR);
    return 0;
}

static void guest_g1(void)
{
    struct desc *rx = (struct desc *)(unsigned long)RX_RING;
    struct desc *tx = (struct desc *)(unsigned long)TX_RING;
    int i;
    uint64_t guard = 0;

    wr32(g_bar + E_CTRL, 1u << 26);            /* RST */
    while (rd32(g_bar + E_CTRL) & (1u << 26)) {
        if (++guard > 10000000ull)
            guest_fail(60);
    }
    for (i = 0; i < 200000; i++)
        ;                                       /* settle */
    for (i = 0; i < NDES; i++) {
        rx[i].addr = RX_BUF + (uint64_t)i * 2048;
        rx[i].status = 0;
        tx[i].addr = 0;
        tx[i].status = 0;
    }
    wr32(g_bar + E_RDBAL, (uint32_t)RX_RING);
    wr32(g_bar + E_RDBAH, 0);
    wr32(g_bar + E_RDLEN, NDES * 16);
    wr32(g_bar + E_RDH, 0);
    wr32(g_bar + E_RDT, NDES - 1);
    wr32(g_bar + E_TDBAL, (uint32_t)TX_RING);
    wr32(g_bar + E_TDBAH, 0);
    wr32(g_bar + E_TDLEN, NDES * 16);
    wr32(g_bar + E_TDH, 0);
    wr32(g_bar + E_TDT, 0);
    wr32(g_bar + E_TIPG, 0x0060200Aul);
    wr32(g_bar + E_TCTL, 0xA);                  /* EN | PSP */
    wr32(g_bar + E_RCTL, 0x801A);               /* EN|UPE|MPE|BAM */
    wr32(g_bar + E_IMS, 0x85);                  /* TXDW|LSC|RXT0 */
    MAILBOX[MB_G1] = 0x600D6001ul;
}

static const char probe_tag[11] = "PTA64-PROBE";
static const char reply_tag[11] = "PTA64-REPLY";

static void guest_g2(void)
{
    struct desc *rx = (struct desc *)(unsigned long)RX_RING;
    struct desc *tx = (struct desc *)(unsigned long)TX_RING;
    uint8_t *fb = (uint8_t *)(unsigned long)TX_BUF;
    uint8_t *rb;
    int i;
    uint64_t guard = 0;

    for (i = 0; i < 6; i++)
        fb[i] = 0xFF;                           /* broadcast */
    for (i = 0; i < 6; i++)
        fb[6 + i] = g_mac[i];
    fb[12] = 0x88; fb[13] = 0xB5;
    for (i = 0; i < 11; i++)
        fb[14 + i] = (uint8_t)probe_tag[i];
    for (i = 0; i < 32; i++)
        fb[25 + i] = (uint8_t)i;
    for (i = 57; i < 60; i++)
        fb[i] = 0;
    tx[0].addr = TX_BUF;
    tx[0].length = 60;
    tx[0].csum = 0;
    tx[0].status = 0;
    tx[0].special = 0;
    ((uint8_t *)tx)[11] = 0x0B;                 /* cmd: EOP|IFCS|RS */
    g_irq_seen = 0;
    wr32(g_bar + E_TDT, 1);
    while (!(tx[0].status & 1)) {               /* DD */
        if (++guard > 100000000ull)
            guest_fail(61);
    }
    guard = 0;
    while (!(rx[0].status & 1)) {               /* reply landed */
        if (++guard > 600000000ull)
            guest_fail(62);
    }
    rb = (uint8_t *)(unsigned long)RX_BUF;
    if (rb[12] != 0x88 || rb[13] != 0xB5)
        guest_fail(63);
    for (i = 0; i < 11; i++)
        if (rb[14 + i] != (uint8_t)reply_tag[i])
            guest_fail(64);
    for (i = 0; i < 32; i++)
        if (rb[25 + i] != (uint8_t)i)
            guest_fail(65);
    /* the interrupt must have come through the forwarder */
    guard = 0;
    while (!g_irq_seen) {
        if (++guard > 100000000ull)
            guest_fail(66);
    }
    if (g_irq_seen != VINT_E1000)
        guest_fail(67);
    MAILBOX[MB_IRQ] = (uint64_t)g_irq_seen;
    MAILBOX[MB_G2] = 0x600D6002ul;
}

/* --- edu plumbing (guest side) --- */
static uint64_t g_edu_bar;

static void wr64(uint64_t a, uint64_t v)
{
    *(volatile uint64_t *)(unsigned long)a = v;
}

static void edu_dma(uint32_t src, uint32_t dst, uint32_t cnt, uint32_t dir)
{
    uint64_t guard = 0;
    wr64(g_edu_bar + 0x80, src);
    wr64(g_edu_bar + 0x88, dst);
    wr64(g_edu_bar + 0x90, cnt);
    wr32(g_edu_bar + 0x98, 1u | (dir << 1));    /* RUN | dir */
    while (rd32(g_edu_bar + 0x98) & 1u) {
        if (++guard > 100000000ull)
            guest_fail(70);
    }
}

static void guest_g3(void)
{
    uint8_t *ram = (uint8_t *)(unsigned long)DMA_IPA;
    int i;
    if (rd32(g_edu_bar + 0x00) != 0x010000EDul)
        guest_fail(71);
    /* the edu's 4 KiB buffer (at DMA address 0x40000 in the
     * device's own DMA space) is not mapped into its BAR -
     * the BAR carries registers only - so both directions
     * are proven by round trip: RAM -> buffer -> a second
     * RAM page, byte-compared there.  Two rounds with
     * different patterns keep a stuck-at buffer from passing
     * the second comparison. */
    for (i = 0; i < 64; i++)
        ram[i] = (uint8_t)(0xA0 + i);
    edu_dma((uint32_t)DMA_IPA, 0x40000, 64, 0);  /* RAM -> buffer */
    edu_dma(0x40000, (uint32_t)(DMA_IPA + 0x1000), 64, 1); /* -> RAM */
    for (i = 0; i < 64; i++)
        if (ram[0x1000 + i] != (uint8_t)(0xA0 + i))
            guest_fail(72);
    for (i = 0; i < 64; i++)
        ram[0x2000 + i] = (uint8_t)(0x50 + i);
    edu_dma((uint32_t)(DMA_IPA + 0x2000), 0x40000, 64, 0);
    edu_dma(0x40000, (uint32_t)(DMA_IPA + 0x3000), 64, 1);
    for (i = 0; i < 64; i++)
        if (ram[0x3000 + i] != (uint8_t)(0x50 + i))
            guest_fail(73);
    MAILBOX[MB_G3] = 0x600D6003ul;
}

static void guest_g4(void)
{
    struct tinycvirt_a64_smc_args a;
    uint8_t *ram = (uint8_t *)(unsigned long)DMA_IPA;
    int i;
    edu_dma(0x40000, (uint32_t)DMA_BAD, 64, 1);  /* -> unmapped IPA */
    hv_hvc(&a, 4);
    tinycvirt_a64_hvc_call(&a);
    if (MAILBOX[MB_FAULT] != 1)
        guest_fail(74);
    for (i = 0; i < 64; i++)                     /* nothing leaked */
        if (ram[i] != (uint8_t)(0xA0 + i))
            guest_fail(75);
    MAILBOX[MB_G4] = 0x600D6004ul;
}

static void guest_g5(void)
{
    struct tinycvirt_a64_smc_args a;
    wr32(g_edu_bar + 0x60, 1);                   /* raise (MSI) */
    hv_hvc(&a, 5);
    tinycvirt_a64_hvc_call(&a);
}

static void guest_main(void)
{
    struct tinycvirt_a64_smc_args a;

    /* virtual CPU interface only.  The distributor is the
     * hypervisor's on this surface: on this GIC model a
     * guest access to the distributor address reaches the
     * physical distributor (there is no separate virtual
     * distributor state behind the stage-2 map), so a guest
     * controller init would clear the hypervisor's physical
     * routing.  The guest therefore programs only GICV
     * (priority mask + enable) and takes what the list
     * registers deliver; the round-141 virta64 guest's PPI
     * delivery works the same way. */
    tinycplat_state.ctrl_base2 = GICV_IPA;
    wr32(GICV_IPA + 0x004, 0xFF);                /* PMR */
    wr32(GICV_IPA + 0x000, 1);                   /* CTLR */
    tinycplat_vectors_install();
    tinycplat_irq_register(VINT_E1000, guest_irq_handler, 0);
    tinycplat_irq_enable();

    guest_g0();
    g_edu_bar = ecam_rd(g_edu_bus, g_edu_dev, 0, 0x10) & ~0xFull;
    if (g_edu_bar != EDU_BAR_IPA)
        guest_fail(58);
    guest_g1();
    guest_g2();
    guest_g3();
    guest_g4();
    guest_g5();
    hv_hvc(&a, 6);
    tinycvirt_a64_hvc_call(&a);
    guest_fail(76);                              /* not reached */
}

/* ---------------- the hypervisor (EL2) ---------------- */

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_vcpu *v,
                                            void *ctx)
{
    (void)ctx;
    if (v->exit.reason == TINYCVIRT_EXIT_HYPERCALL) {
        uint64_t fn = v->regs.x[0];
        if (fn == 0xFF)
            return TINYCVIRT_EXIT_TERMINATE;
        if (fn == 4) {
            /* the guest's attack DMA has completed: the SMMU
             * event queue must hold its stage-2 fault */
            struct tinycvirt_a64_smmu_fault f;
            uint64_t guard = 0;
            hv_fault_ok = 0;
            while (guard++ < 1000000ull) {
                if (!tinycvirt_a64_smmu_fault_read(&smmu, &f))
                    break;
                if (f.type == 0x10 && f.sid == edu_sid
                    && (f.flags & TINYCVIRT_A64_SMMU_F_STAGE2)
                    && f.iova >= DMA_BAD && f.iova < DMA_BAD + 64) {
                    hv_fault_ok = 1;
                    MAILBOX[MB_FTYPE] = f.type;
                    MAILBOX[MB_FSID] = f.sid;
                    break;
                }
            }
            MAILBOX[MB_FAULT] = hv_fault_ok;
            return TINYCVIRT_EXIT_RESUME;
        }
        if (fn == 5) {
            /* poll the physical acknowledge for the v2m SPI
             * (the interrupt exit path below may already have
             * recorded it while the guest was running) */
            uint64_t guard = 0;
            while (hv_msi_id < 0 && guard++ < 20000000ull) {
                int id = tinycvirt_a64_pt_irq_read_ack();
                if (id < 0)
                    continue;
                tinycvirt_a64_pt_irq_drop(id);
                if (id == 80)
                    hv_msi_id = id;
            }
            MAILBOX[MB_MSI] = (uint64_t)(int64_t)hv_msi_id;
            return TINYCVIRT_EXIT_RESUME;
        }
        if (fn == 6)
            return TINYCVIRT_EXIT_TERMINATE;
        return TINYCVIRT_EXIT_TERMINATE;
    }
    if (tinycvirt_a64_pt_handle_exit(&as_e1000, v, &v->exit))
        return TINYCVIRT_EXIT_RESUME;
    if (tinycvirt_a64_pt_handle_exit(&as_edu, v, &v->exit))
        return TINYCVIRT_EXIT_RESUME;
    if (v->exit.reason == TINYCVIRT_EXIT_INTERRUPT) {
        int id = tinycvirt_a64_pt_irq_read_ack();
        if (id >= 0) {
            if (id == 80 && hv_msi_id < 0) {
                hv_msi_id = id;    /* the G5 MSI, seen early */
                MAILBOX[MB_MSI] = 80;
            }
            tinycvirt_a64_pt_irq_drop(id);
        }
        return TINYCVIRT_EXIT_RESUME;
    }
    if (v->exit.reason == TINYCVIRT_EXIT_MMIO
        && tinycvirt_a64_pt_cfg_absent_handle(v, &v->exit, ECAM_IPA))
        return TINYCVIRT_EXIT_RESUME;
    return TINYCVIRT_EXIT_TERMINATE;
}

int main(void)
{
    struct tinycvirt_run_options opts;
    struct tinycplat_pci_dev *e1000, *edu;
    struct tinycvirt_a64_pt_options po;
    unsigned long off;
    uint64_t exits = 0;
    int rc, i;

    tinycplat_console_bringup(0);
    for (i = 0; i < 32; i++)
        MAILBOX[i] = 0;
    MAILBOX[MB_MSI] = (uint64_t)-1;
    hv_msi_id = -1;

    /* host-side device face: enumerate, then read the e1000
     * MAC from the real BAR before the guest ever runs */
    {
        struct tinycplat_pci_options popts;
        for (i = 0; i < (int)sizeof popts; i++)
            ((uint8_t *)&popts)[i] = 0;
        rc = tinycplat_pci_bringup(&popts);
        if (rc)
            return 31;
    }
    if (tinycplat_pci_scan() <= 0)
        return 32;
    e1000 = tinycplat_pci_find(0x8086, 0x100E, 0);
    edu = tinycplat_pci_find(0x1234, 0x11E8, 0);
    if (!e1000 || !edu)
        return 33;
    {
        uint64_t bar0 = tinycplat_pci_bar_addr(e1000, 0);
        uint32_t lo, hi;
        if (!bar0)
            return 34;
        lo = *(volatile uint32_t *)(unsigned long)(bar0 + 0x5400);
        hi = *(volatile uint32_t *)(unsigned long)(bar0 + 0x5404);
        MAILBOX[MB_MAC0] = lo;
        MAILBOX[MB_MAC1] = hi & 0xFFFFu;
    }
    edu_sid = ((uint32_t)edu->bus << 8) | ((uint32_t)edu->dev << 3)
        | edu->fn;

    rc = tinycvirt_a64_smmu_open(&smmu, SMMU_BASE);
    if (rc != TINYCVIRT_OK)
        return 35;

    if (!tinycvirt_supported())
        return 36;
    rc = tinycvirt_vm_create(&vm, s2_pool, sizeof s2_pool, 1);
    if (rc != TINYCVIRT_OK)
        return 37;
    for (off = 0; off < CODE_SIZE; off += 4096) {
        rc = tinycvirt_vm_map(&vm, CODE_BASE + off, CODE_BASE + off,
                                  TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return 38;
    }
    rc = tinycvirt_vm_map(&vm, GICV_IPA, GICV_IPA,
                              TINYCVIRT_S2_RW
                              | TINYCVIRT_S2_DEVICE);
    if (rc != TINYCVIRT_OK)
        return 39;
    /* the distributor page is deliberately NOT mapped into
     * the guest: it stays hypervisor-owned (see guest_main) */
    /* the MSI doorbell page: a device's MSI message is a DMA
     * write under its own stream id, so the GICv2m frame must
     * be reachable in the guest's IOVA space at the address
     * the capability is programmed with, or the SMMU faults
     * the message like any other out-of-window write */
    rc = tinycvirt_vm_map(&vm, 0x08020000ul, 0x08020000ul,
                              TINYCVIRT_S2_RW
                              | TINYCVIRT_S2_DEVICE);
    if (rc != TINYCVIRT_OK)
        return 49;
    for (off = 0; off < DMA_SPAN; off += 4096) {
        rc = tinycvirt_vm_map(&vm, DMA_IPA + off, DMA_PA + off,
                                  TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return 40;
    }

    /* assign both devices: isolated DMA required, config
     * mediated, e1000 INTx routed to virtual id 40 */
    for (i = 0; i < (int)sizeof po; i++)
        ((uint8_t *)&po)[i] = 0;
    po.bar_ipa = E1000_BAR_IPA;
    po.cfg_policy = TINYCVIRT_PT_CFG_MEDIATED;
    po.dma_mode = TINYCVIRT_PT_DMA_REQUIRE;
    po.pintid = 32 + 3 + (int)((0 + e1000->dev) % 4);   /* virt rule */
    po.vintid = VINT_E1000;
    rc = tinycvirt_a64_pt_assign_device(&as_e1000, &vm, &smmu, e1000, &po);
    if (rc != TINYCVIRT_OK)
        return 41;
    po.bar_ipa = EDU_BAR_IPA;
    po.pintid = -1;
    po.vintid = 0;
    rc = tinycvirt_a64_pt_assign_device(&as_edu, &vm, &smmu, edu, &po);
    if (rc != TINYCVIRT_OK)
        return 42;

    /* MSI delivery set-up: program the edu's MSI capability
     * at the GICv2m doorbell from the hypervisor side and
     * enable the physical line; the guest cannot do this
     * itself (its config writes to the capability are
     * swallowed by the mediation).  The edu's raise path
     * sends an MSI message (vector 0), not an MSI-X one -
     * its MSI-X table is never consulted on that path.  On
     * the v2m frame the message data is the INTID itself
     * (the frame's TYPER reads back base SPI 48 in its
     * [15:10] field - an identity base, not an offset base -
     * and 64 SPIs): data 80 asserts INTID 80 directly. */
    {
        int is64, maxv, pvm;
        if (tinycplat_pci_msi_info(edu, &is64, &maxv, &pvm) == 0)
            tinycplat_pci_msi_program(edu, 0x08020000ull + 0x40, 80, 1);
        /* enable SPI 80 at the physical distributor, CPU 0,
         * and configure it edge-triggered: a SETSPI_NS write
         * is a pulse, and a level-sensitive input drops it
         * before the CPU interface can take it (the round-144
         * pci layer's irq_setup does the same configuration
         * for its MSI allocations) */
        tinycplat_mmio_write32(0x08000000ul + 0x100 + 4 * (80 / 32),
                               1u << (80 % 32));
        *(volatile uint8_t *)(unsigned long)(0x08000000ul + 0x800 + 80)
            = 0x1;
        {
            unsigned long cfgr = 0x08000000ul + 0xC00
                + 4 * (80 / 16);
            uint32_t v = tinycplat_mmio_read32(cfgr);
            v |= 1u << (2 * (80 % 16) + 1);     /* edge */
            tinycplat_mmio_write32(cfgr, v);
        }
    }

    rc = tinycvirt_vcpu_create(&vm, &vcpu);
    if (rc != TINYCVIRT_OK)
        return 43;

    opts.vm = &vm;
    opts.vcpu = &vcpu;
    opts.s2_pool = 0;
    opts.s2_pool_size = 0;
    opts.vmid = 1;
    opts.guest_base = RAM_BASE;
    opts.ram_size = RAM_SIZE;
    opts.image = 0;
    opts.image_size = 0;
    opts.entry = (uint64_t)(unsigned long)guest_main;
    opts.stack_top = GUEST_STACK;
    opts.on_exit = on_exit;
    opts.ctx = 0;
    rc = tinycvirt_guest_run(&opts, &exits);
    if (rc != TINYCVIRT_RUN_TERMINATED)
        return 44;
    if (MAILBOX[MB_FAIL])
        return (int)MAILBOX[MB_FAIL];
    if (MAILBOX[MB_G0] != 0x600D6000ul || MAILBOX[MB_G1] != 0x600D6001ul
        || MAILBOX[MB_G2] != 0x600D6002ul || MAILBOX[MB_G3] != 0x600D6003ul
        || MAILBOX[MB_G4] != 0x600D6004ul)
        return 45;
    if (MAILBOX[MB_IRQ] != VINT_E1000)
        return 46;
    if (!as_e1000.irq_forwards)
        return 47;
    if (!hv_fault_ok)
        return 48;

    tinycplat_puts("PTA64-OK forwards=");
    tinycplat_print_dec((long)as_e1000.irq_forwards);
    tinycplat_puts(" exits=");
    tinycplat_print_dec((long)exits);
    tinycplat_puts("\nPT-MSI: ");
    tinycplat_puts(hv_msi_id == 80 ? "DELIVERED spi=80"
                                    : "NOT-DELIVERED");
    tinycplat_puts("\n");
    tinycvirt_vm_destroy(&vm);
    return 0;
}
