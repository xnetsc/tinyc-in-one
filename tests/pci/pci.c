/* pci.c - acceptance payload for the PCIe host bridge surface.
 *
 * One bare program per architecture, written purely against the
 * C surface (tinycplat.h + tinycplat-pci.h).  It brings the host
 * bridge up, enumerates the bus, finds qemu's edu device,
 * maps its BAR, proves MMIO read/write against the device,
 * runs a DMA round trip through the device's DMA engine and
 * verifies the data, and finally takes a device interrupt
 * through the platform library's IRQ machinery (MSI where the
 * platform has an MSI target, INTx otherwise).
 *
 * Exit codes name the failing step:
 *   10 page tables (x86)   11 console        12 pci bring-up
 *   13 scan                14 edu not found  15 BAR map
 *   16 edu id              17 factorial      18 dma alloc
 *   19 dma transfer 1      20 dma transfer 2 21 dma data
 *   22 irq setup           23 irq delivery   24 msix readback
 */

#include "tinycplat.h"
#include "tinycplat-pci.h"

/* edu device (qemu educational device, 1234:11e8) registers,
 * per qemu's hw/misc/edu.c: 0x04 is a scratch register that
 * stores the complement of what was written, 0x08 is the
 * factorial in/out register (write starts the computation,
 * the result overwrites it), 0x20 the status register
 * (bit 0: computing), 0x24 the interrupt status, 0x60 raises
 * the interrupt bits written to it, 0x64 lowers the bits
 * written to it; the DMA buffer inside the device is
 * addressed at 0x40000 and the DMA direction bit selects
 * buffer->RAM when set, RAM->buffer when clear. */
#define EDU_ID        0x00
#define EDU_ADDR4     0x04
#define EDU_FACT      0x08
#define EDU_STATUS    0x20
#define EDU_IRQ_STAT  0x24
#define EDU_IRQ_RAISE 0x60
#define EDU_IRQ_ACK   0x64
#define EDU_DMA_SRC   0x80
#define EDU_DMA_DST   0x88
#define EDU_DMA_CNT   0x90
#define EDU_DMA_CMD   0x98
#define EDU_DMA_BUF   0x40000 /* the device-side DMA buffer */
#define EDU_DMA_START 0x01
#define EDU_DMA_TO_RAM 0x02  /* bit set: device buffer -> RAM;
                                clear: RAM -> device buffer */
#define EDU_DMA_IRQ   0x04

static uint64_t edu; /* BAR0 address of the edu device */

static void die(int code, const char *what)
{
    tinycplat_puts("PCI-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts(" ");
    tinycplat_puts(what);
    tinycplat_puts("\n");
    /* main returns this via a global to keep the flow simple */
    extern int __pci_rc;
    __pci_rc = code;
}

int __pci_rc;

static void out_s(const char *s) { tinycplat_puts(s); }
static void out_h(uint64_t v) { tinycplat_print_hex(v); }
static void out_d(long v) { tinycplat_print_dec(v); }
static void out_nl(void) { tinycplat_puts("\n"); }

static void spin(unsigned long n)
{
    volatile unsigned long i;
    for (i = 0; i < n; i++)
        ;
}

/* ---------------------------------------------------------------- */
/* x86: the boot stub identity-maps 0..8 MiB plus the APIC pages.   */
/* The ACPI tables, the ECAM window (0xB0000000) and the BAR window */
/* live higher; extend the identity map to the full 4 GiB here,     */
/* walking the tables the stub built (CR3 -> PML4 -> PDPT).         */
/* ---------------------------------------------------------------- */
#if defined(TINYCPLAT_ARCH_X86_64)
static uint64_t pd_extra[2][512] __attribute__((aligned(4096)));

static int map_full_4g(void)
{
    uint64_t cr3 = tinycplat_read_cr3() & ~0xFFFul;
    uint64_t *pml4 = (uint64_t *)(unsigned long)cr3;
    uint64_t *pdpt, *pd;
    int i, g;
    if (!pml4[0])
        return -1;
    pdpt = (uint64_t *)(unsigned long)(pml4[0] & ~0xFFFul);
    for (g = 0; g < 4; g++) {
        if (pdpt[g]) {
            pd = (uint64_t *)(unsigned long)(pdpt[g] & ~0xFFFul);
        } else {
            if (g == 0 || g > 2)
                return -1;
            pd = pd_extra[g - 1];
            for (i = 0; i < 512; i++)
                pd[i] = 0;
            pdpt[g] = (uint64_t)(unsigned long)pd | 3;
        }
        for (i = 0; i < 512; i++) {
            uint64_t want = ((uint64_t)g << 30) +
                            ((uint64_t)i << 21) | 0x83;
            if (!pd[i])
                pd[i] = want;
        }
    }
    tinycplat_tlb_flush_all();
    return 0;
}
#endif

/* ---------------------------------------------------------------- */
/* edu interrupt handler                                             */
/* ---------------------------------------------------------------- */
static volatile int irq_hits;
static volatile int irq_seen_no;

static int edu_irq(int irq, struct tinycplat_regs *frame, void *ctx)
{
    uint32_t st;
    (void)frame; (void)ctx;
    irq_seen_no = irq;
    irq_hits++;
    /* ack at the device: lower exactly the bits it raised */
    st = tinycplat_mmio_read32((unsigned long)edu + EDU_IRQ_STAT);
    tinycplat_mmio_write32((unsigned long)edu + EDU_IRQ_ACK, st);
    return 0;
}

/* ---------------------------------------------------------------- */
/* edu DMA register helpers (64-bit registers via 32-bit halves)     */
/* ---------------------------------------------------------------- */
static void edu_dma_reg(unsigned off, uint64_t v)
{
    tinycplat_mmio_write32((unsigned long)edu + off, (uint32_t)v);
    tinycplat_mmio_write32((unsigned long)edu + off + 4,
                            (uint32_t)(v >> 32));
}

static uint32_t edu_dma_cmd(void)
{
    return tinycplat_mmio_read32((unsigned long)edu + EDU_DMA_CMD);
}

static int edu_dma_wait(void)
{
    unsigned long guard = 5000000;
    while (edu_dma_cmd() & EDU_DMA_START) {
        if (--guard == 0)
            return -1;
    }
    return 0;
}

/* ---------------------------------------------------------------- */

int main(void)
{
    struct tinycplat_pci_dev *ed;
    uint64_t bar0;
    int n, i, irq;

    if (tinycplat_console_bringup(0) != 0)
        return 11;
    out_s("PCI-TEST\n");

#if defined(TINYCPLAT_ARCH_X86_64)
    if (map_full_4g() != 0) {
        die(10, "page tables");
        return __pci_rc;
    }
#endif

    /* interrupt machinery the device interrupt will land on:
     * layer 1 pieces, no timer (the tick is not needed here) */
    tinycplat_vectors_install();
    tinycplat_controller_init();

    /* host bring-up */
    {
        struct tinycplat_pci_options opts;
        int rc;
        for (i = 0; i < (int)sizeof(opts); i++)
            ((uint8_t *)&opts)[i] = 0;
#if defined(TINYCPLAT_ARCH_X86_64)
        opts.parse_acpi = 1; /* ECAM base from the MCFG table */
#endif
        rc = tinycplat_pci_bringup(&opts);
        if (rc != 0) {
            die(12, "pci bringup");
            out_s("rc="); out_d(rc); out_nl();
            return __pci_rc;
        }
    }
    out_s("PCI-ACCESS ");
    out_d(tinycplat_pci_state.access);
    out_s(" ecam=");
    out_h(tinycplat_pci_state.ecam_base);
    out_nl();

    n = tinycplat_pci_scan();
    if (n <= 0) {
        die(13, "scan");
        return __pci_rc;
    }
    out_s("PCI-SCAN devices="); out_d(n); out_nl();
    for (i = 0; i < tinycplat_pci_state.ndevs; i++) {
        struct tinycplat_pci_dev *d = &tinycplat_pci_state.devs[i];
        out_s("PCI-DEV ");
        out_d(d->bus); out_s(":"); out_d(d->dev); out_s(".");
        out_d(d->fn); out_s(" ");
        out_h(d->vendor); out_s(":"); out_h(d->device);
        out_s(" class="); out_h(d->base_class);
        out_s(" bar0="); out_h(d->bar_base[0]);
        out_s(" size="); out_h(d->bar_size[0]);
        out_s(" msi="); out_d(d->msi_cap);
        out_s(" msix="); out_d(d->msix_cap);
        out_s(" pin="); out_d(d->int_pin);
        out_nl();
    }

    ed = tinycplat_pci_find(0x1234, 0x11e8, 0);
    if (!ed) {
        die(14, "edu not found");
        return __pci_rc;
    }
    bar0 = tinycplat_pci_bar_addr(ed, 0);
    if (!bar0) {
        die(15, "bar map");
        return __pci_rc;
    }
    edu = bar0;

    /* MMIO proof: identification register (read), the scratch
     * register (write + readback of the complement), then the
     * factorial engine (write 7, the device computes, read
     * back 5040) */
    if (tinycplat_mmio_read32((unsigned long)edu + EDU_ID) !=
        0x010000edu) {
        die(16, "edu id");
        return __pci_rc;
    }
    tinycplat_mmio_write32((unsigned long)edu + EDU_ADDR4,
                           0x12345678u);
    if (tinycplat_mmio_read32((unsigned long)edu + EDU_ADDR4) !=
        ~0x12345678u) {
        die(16, "edu scratch");
        return __pci_rc;
    }
    tinycplat_mmio_write32((unsigned long)edu + EDU_FACT, 7);
    {
        /* the device computes on its own thread: STATUS bit 0
         * is set while computing, but a fast computation can
         * start and finish between the write and the first
         * poll - so "started" is awaited only briefly, and the
         * wait is for the bit to clear OR the result to land */
        unsigned long guard = 2000000;
        while (guard) {
            if (tinycplat_mmio_read32((unsigned long)edu + EDU_STATUS) & 1)
                break;
            if (tinycplat_mmio_read32((unsigned long)edu + EDU_FACT) ==
                5040)
                break;
            guard--;
        }
        guard = 20000000;
        while (tinycplat_mmio_read32((unsigned long)edu + EDU_STATUS) & 1) {
            if (--guard == 0) {
                die(17, "factorial timeout");
                return __pci_rc;
            }
        }
    }
    if (tinycplat_mmio_read32((unsigned long)edu + EDU_FACT) != 5040) {
        die(17, "factorial result");
        return __pci_rc;
    }
    out_s("PCI-MMIO-OK\n");

    /* MSI-X configuration proof on any device that has the
     * capability (edu has none; a virtio device does): program
     * entry 0 masked, read it back through MMIO, leave it
     * masked and the function disabled. */
    {
        int done = 0;
        for (i = 0; i < tinycplat_pci_state.ndevs && !done; i++) {
            struct tinycplat_pci_dev *d = &tinycplat_pci_state.devs[i];
            int entries, tb, pb;
            uint32_t toff, poff;
            uint64_t table, a;
            uint32_t data, ctrl;
            if (!d->msix_cap)
                continue;
            if (tinycplat_pci_msix_info(d, &entries, &tb, &toff,
                                        &pb, &poff) != 0)
                continue;
            table = tinycplat_pci_bar_addr(d, tb);
            if (!table)
                continue;
            table += toff;
            tinycplat_pci_msix_entry_write(table, 0, 0xFEE00000ull,
                                           0x42, 1);
            tinycplat_pci_msix_entry_read(table, 0, &a, &data, &ctrl);
            if (a != 0xFEE00000ull || data != 0x42 || !(ctrl & 1)) {
                die(24, "msix readback");
                return __pci_rc;
            }
            out_s("PCI-MSIX-OK entries="); out_d(entries); out_nl();
            done = 1;
        }
        if (!done)
            out_s("PCI-MSIX-SKIP no msix device\n");
    }

    /* DMA round trip: RAM -> edu buffer -> other RAM, verify */
    {
        uint8_t *src, *dst;
        uint64_t src_phys, dst_phys;
        int k, bad = 0;
        src = tinycplat_pci_dma_alloc(256, &src_phys);
        dst = tinycplat_pci_dma_alloc(256, &dst_phys);
        if (!src || !dst) {
            die(18, "dma alloc");
            return __pci_rc;
        }
        for (k = 0; k < 256; k++) {
            src[k] = (uint8_t)(k * 7 + 3);
            dst[k] = 0;
        }
        tinycplat_pci_dma_sync_dev(src, 256);
        edu_dma_reg(EDU_DMA_SRC, src_phys);
        edu_dma_reg(EDU_DMA_DST, EDU_DMA_BUF);
        edu_dma_reg(EDU_DMA_CNT, 256);
        edu_dma_reg(EDU_DMA_CMD, EDU_DMA_START); /* RAM -> buffer */
        if (edu_dma_wait() != 0) {
            die(19, "dma to-device timeout");
            return __pci_rc;
        }
        edu_dma_reg(EDU_DMA_SRC, EDU_DMA_BUF);
        edu_dma_reg(EDU_DMA_DST, dst_phys);
        edu_dma_reg(EDU_DMA_CNT, 256);
        edu_dma_reg(EDU_DMA_CMD, EDU_DMA_START | EDU_DMA_TO_RAM);
        if (edu_dma_wait() != 0) {
            die(20, "dma from-device timeout");
            return __pci_rc;
        }
        tinycplat_pci_dma_sync_cpu(dst, 256);
        for (k = 0; k < 256; k++)
            if (dst[k] != (uint8_t)(k * 7 + 3))
                bad = 1;
        if (bad) {
            die(21, "dma data mismatch");
            return __pci_rc;
        }
        out_s("PCI-DMA-OK\n");
    }

    /* device interrupt through the library IRQ machinery */
    irq = -1;
#if defined(TINYCPLAT_ARCH_RISCV64)
    /* No MSI target on the PLIC platform: discover the INTx
     * source by triggering the device with the CPU still
     * masked, then claim from the PLIC (layer 1 throughout). */
    {
        int ctx = (int)tinycplat_state.arch[0];
        int s, found = 0;
        /* the wire from the device's INTx pin to a PLIC source
         * is a platform routing fact (on qemu's riscv virt the
         * PCIe INTx sources are 32..35); enable a wide sweep
         * and let the claim register name the real source */
        for (s = 1; s < 64; s++) {
            tinycplat_plic_set_priority(s, 1);
            tinycplat_plic_enable(ctx, s, 1);
        }
        tinycplat_plic_set_threshold(ctx, 0);
        tinycplat_mmio_write32((unsigned long)edu + EDU_IRQ_RAISE, 1);
        spin(200000);
        for (s = 0; s < 64 && !found; s++) {
            int c = tinycplat_plic_claim(ctx);
            if (c) {
                found = c;
                tinycplat_plic_complete(ctx, c);
            }
        }
        tinycplat_mmio_write32((unsigned long)edu + EDU_IRQ_ACK, 1);
        if (found)
            irq = tinycplat_pci_irq_setup(ed, edu_irq, 0, found);
    }
#else
    irq = tinycplat_pci_irq_setup(ed, edu_irq, 0, -1);
#endif
    if (irq < 0) {
        die(22, "irq setup");
        out_s("rc="); out_d(irq); out_nl();
        return __pci_rc;
    }
    tinycplat_irq_enable();
    tinycplat_mmio_write32((unsigned long)edu + EDU_IRQ_RAISE, 1);
    {
        unsigned long guard = 3000000;
        while (!irq_hits) {
            if (--guard == 0)
                break;
        }
    }
    tinycplat_irq_disable();
    if (!irq_hits) {
        die(23, "irq delivery");
        out_s("device irq_status=");
        out_h(tinycplat_mmio_read32((unsigned long)edu + EDU_IRQ_STAT));
        out_nl();
        return __pci_rc;
    }
    out_s("PCI-IRQ-OK irq="); out_d(irq_seen_no); out_nl();

    out_s("PCI-OK\n");
    return 0;
}
