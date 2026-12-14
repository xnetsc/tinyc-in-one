/* tinycplat-pci.c - PCIe / PCI host bridge surface of the
 * platform library (see tinycplat-pci.h for the contract).
 *
 * Layer 1 is written directly on the tinycplat.h machine layer
 * (MMIO accessors everywhere; port IO for the x86 CF8/CFC
 * configuration mechanism).  Layer 2 (bring-up, scan, find,
 * bar_addr, irq_setup) calls layer 1 only.
 *
 * Platform defaults follow the convention of tinycplat.h: the
 * addresses below are the qemu reference machines' (q35 on
 * x86_64, virt on aarch64 / riscv64), named here once and
 * overridable through the bring-up options or by direct
 * layer 1 calls before bring-up.
 */

#include "tinycplat-pci.h"
#include "tinycplat-internal.h"

struct tinycplat_pci_state tinycplat_pci_state;

struct tinycplat_pci_state *tinycplat_pci_get_state(void)
{
    return &tinycplat_pci_state;
}

/* ---------------------------------------------------------------- */
/* Layer 1: configuration space access                               */
/* ---------------------------------------------------------------- */

#if defined(TINYCPLAT_ARCH_X86_64)
#define PCI_PORT_ADDR 0xCF8
#define PCI_PORT_DATA 0xCFC

static uint32_t __tinycplat_pci_portio_addr(int bus, int dev, int fn,
                                            unsigned off)
{
    return 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) |
           ((uint32_t)fn << 8) | (off & 0xFCu);
}
#endif

static uint64_t __tinycplat_pci_cfg_ptr(int bus, int dev, int fn,
                                        unsigned off)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    return ps->ecam_base +
           (((uint64_t)(bus - ps->bus_start)) << 20) +
           (((uint64_t)dev) << 15) + (((uint64_t)fn) << 12) + off;
}

uint32_t tinycplat_pci_cfg_read32(int bus, int dev, int fn, unsigned off)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    if (ps->access == TINYCPLAT_PCI_ACCESS_ECAM)
        return tinycplat_mmio_read32(
            (unsigned long)__tinycplat_pci_cfg_ptr(bus, dev, fn, off));
#if defined(TINYCPLAT_ARCH_X86_64)
    if (ps->access == TINYCPLAT_PCI_ACCESS_PORTIO) {
        tinycplat_outl(PCI_PORT_ADDR,
                       __tinycplat_pci_portio_addr(bus, dev, fn, off));
        return tinycplat_inl(PCI_PORT_DATA);
    }
#endif
    return 0xFFFFFFFFu;
}

uint16_t tinycplat_pci_cfg_read16(int bus, int dev, int fn, unsigned off)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    if (ps->access == TINYCPLAT_PCI_ACCESS_ECAM)
        return tinycplat_mmio_read16(
            (unsigned long)__tinycplat_pci_cfg_ptr(bus, dev, fn, off));
    {
        uint32_t v = tinycplat_pci_cfg_read32(bus, dev, fn, off & ~3u);
        return (uint16_t)(v >> ((off & 2u) * 8));
    }
}

uint8_t tinycplat_pci_cfg_read8(int bus, int dev, int fn, unsigned off)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    if (ps->access == TINYCPLAT_PCI_ACCESS_ECAM)
        return tinycplat_mmio_read8(
            (unsigned long)__tinycplat_pci_cfg_ptr(bus, dev, fn, off));
    {
        uint32_t v = tinycplat_pci_cfg_read32(bus, dev, fn, off & ~3u);
        return (uint8_t)(v >> ((off & 3u) * 8));
    }
}

void tinycplat_pci_cfg_write32(int bus, int dev, int fn, unsigned off,
                               uint32_t v)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    if (ps->access == TINYCPLAT_PCI_ACCESS_ECAM) {
        tinycplat_mmio_write32(
            (unsigned long)__tinycplat_pci_cfg_ptr(bus, dev, fn, off), v);
        return;
    }
#if defined(TINYCPLAT_ARCH_X86_64)
    if (ps->access == TINYCPLAT_PCI_ACCESS_PORTIO) {
        tinycplat_outl(PCI_PORT_ADDR,
                       __tinycplat_pci_portio_addr(bus, dev, fn, off));
        tinycplat_outl(PCI_PORT_DATA, v);
    }
#endif
}

void tinycplat_pci_cfg_write16(int bus, int dev, int fn, unsigned off,
                               uint16_t v)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    if (ps->access == TINYCPLAT_PCI_ACCESS_ECAM) {
        tinycplat_mmio_write16(
            (unsigned long)__tinycplat_pci_cfg_ptr(bus, dev, fn, off), v);
        return;
    }
    {
        uint32_t cur = tinycplat_pci_cfg_read32(bus, dev, fn, off & ~3u);
        unsigned sh = (off & 2u) * 8;
        cur = (cur & ~(0xFFFFu << sh)) | ((uint32_t)v << sh);
        tinycplat_pci_cfg_write32(bus, dev, fn, off & ~3u, cur);
    }
}

void tinycplat_pci_cfg_write8(int bus, int dev, int fn, unsigned off,
                              uint8_t v)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    if (ps->access == TINYCPLAT_PCI_ACCESS_ECAM) {
        tinycplat_mmio_write8(
            (unsigned long)__tinycplat_pci_cfg_ptr(bus, dev, fn, off), v);
        return;
    }
    {
        uint32_t cur = tinycplat_pci_cfg_read32(bus, dev, fn, off & ~3u);
        unsigned sh = (off & 3u) * 8;
        cur = (cur & ~(0xFFu << sh)) | ((uint32_t)v << sh);
        tinycplat_pci_cfg_write32(bus, dev, fn, off & ~3u, cur);
    }
}

void tinycplat_pci_use_ecam(uint64_t base, int bus_start, int bus_end)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    ps->access = TINYCPLAT_PCI_ACCESS_ECAM;
    ps->ecam_base = base;
    ps->bus_start = bus_start;
    ps->bus_end = bus_end;
    ps->flags |= TINYCPLAT_PCI_F_HOST;
}

#if defined(TINYCPLAT_ARCH_X86_64)
void tinycplat_pci_use_portio(void)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    ps->access = TINYCPLAT_PCI_ACCESS_PORTIO;
    ps->flags |= TINYCPLAT_PCI_F_HOST;
}
#endif

/* ---------------------------------------------------------------- */
/* Layer 1: device I/O space                                         */
/* ---------------------------------------------------------------- */

void tinycplat_pci_use_pio(uint64_t base)
{
    tinycplat_pci_state.pio_base = base;
}

uint8_t tinycplat_pci_pio_read8(uint16_t port)
{
#if defined(TINYCPLAT_ARCH_X86_64)
    return tinycplat_inb(port);
#else
    uint64_t base = tinycplat_pci_state.pio_base;
    if (!base)
        return 0;
    return tinycplat_mmio_read8((unsigned long)(base + port));
#endif
}

void tinycplat_pci_pio_write8(uint16_t port, uint8_t v)
{
#if defined(TINYCPLAT_ARCH_X86_64)
    tinycplat_outb(port, v);
#else
    uint64_t base = tinycplat_pci_state.pio_base;
    if (!base)
        return;
    tinycplat_mmio_write8((unsigned long)(base + port), v);
#endif
}

/* ---------------------------------------------------------------- */
/* Layer 1: header, command, BARs, capabilities, bridges             */
/* ---------------------------------------------------------------- */

#define PCI_CFG_VENDOR   0x00
#define PCI_CFG_COMMAND  0x04
#define PCI_CFG_STATUS   0x06
#define PCI_CFG_CLASS    0x08
#define PCI_CFG_HDRTYPE  0x0E
#define PCI_CFG_BAR0     0x10
#define PCI_CFG_INTLINE  0x3C
#define PCI_CFG_SUBSYS   0x2C

int tinycplat_pci_cap_next(const struct tinycplat_pci_dev *d, int off,
                           int cap_id)
{
    int guard = 48; /* the list is short; a broken list must not loop */
    while (off >= 0x40 && off < 0x100 && guard-- > 0) {
        uint8_t id = tinycplat_pci_cfg_read8(d->bus, d->dev, d->fn, off);
        uint8_t next = tinycplat_pci_cfg_read8(d->bus, d->dev, d->fn,
                                               off + 1);
        if (id == cap_id)
            return off;
        if (next == 0)
            break;
        off = next;
    }
    return 0;
}

int tinycplat_pci_find_cap(const struct tinycplat_pci_dev *d, int cap_id)
{
    uint16_t status = tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn,
                                               PCI_CFG_STATUS);
    uint8_t ptr;
    if (!(status & 0x0010))
        return 0; /* no capability list */
    ptr = tinycplat_pci_cfg_read8(d->bus, d->dev, d->fn, 0x34) & 0xFC;
    return tinycplat_pci_cap_next(d, ptr, cap_id);
}

int tinycplat_pci_read_header(int bus, int dev, int fn,
                              struct tinycplat_pci_dev *out)
{
    uint32_t id = tinycplat_pci_cfg_read32(bus, dev, fn, PCI_CFG_VENDOR);
    uint32_t cls;
    int i, nbar;
    if ((id & 0xFFFFu) == 0xFFFFu)
        return -1;
    for (i = 0; i < (int)sizeof(*out); i++)
        ((uint8_t *)out)[i] = 0;
    out->bus = (uint8_t)bus;
    out->dev = (uint8_t)dev;
    out->fn = (uint8_t)fn;
    out->vendor = (uint16_t)(id & 0xFFFFu);
    out->device = (uint16_t)(id >> 16);
    cls = tinycplat_pci_cfg_read32(bus, dev, fn, PCI_CFG_CLASS);
    out->revision = (uint8_t)cls;
    out->prog_if = (uint8_t)(cls >> 8);
    out->subclass = (uint8_t)(cls >> 16);
    out->base_class = (uint8_t)(cls >> 24);
    out->header_type = tinycplat_pci_cfg_read8(bus, dev, fn,
                                               PCI_CFG_HDRTYPE);
    out->int_line = tinycplat_pci_cfg_read8(bus, dev, fn, PCI_CFG_INTLINE);
    out->int_pin = tinycplat_pci_cfg_read8(bus, dev, fn,
                                           PCI_CFG_INTLINE + 1);
    nbar = ((out->header_type & 0x7F) == 1) ? 2 : 6;
    if ((out->header_type & 0x7F) == 0) {
        uint32_t ss = tinycplat_pci_cfg_read32(bus, dev, fn, PCI_CFG_SUBSYS);
        out->subsystem_vendor = (uint16_t)ss;
        out->subsystem = (uint16_t)(ss >> 16);
    }
    for (i = 0; i < nbar; i++)
        tinycplat_pci_bar_readback(out, i);
    out->msi_cap = tinycplat_pci_find_cap(out, TINYCPLAT_PCI_CAP_MSI);
    out->msix_cap = tinycplat_pci_find_cap(out, TINYCPLAT_PCI_CAP_MSIX);
    out->pcie_cap = tinycplat_pci_find_cap(out, TINYCPLAT_PCI_CAP_PCIE);
    return 0;
}

uint16_t tinycplat_pci_command_read(const struct tinycplat_pci_dev *d)
{
    return tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn, PCI_CFG_COMMAND);
}

void tinycplat_pci_command_write(const struct tinycplat_pci_dev *d,
                                 uint16_t cmd)
{
    tinycplat_pci_cfg_write16(d->bus, d->dev, d->fn, PCI_CFG_COMMAND, cmd);
}

uint32_t tinycplat_pci_status_read(const struct tinycplat_pci_dev *d)
{
    return tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn, PCI_CFG_STATUS);
}

void tinycplat_pci_command_bits(const struct tinycplat_pci_dev *d,
                                uint16_t bits, int on)
{
    uint16_t cmd = tinycplat_pci_command_read(d);
    if (on)
        cmd = (uint16_t)(cmd | bits);
    else
        cmd = (uint16_t)(cmd & ~bits);
    tinycplat_pci_command_write(d, cmd);
}

void tinycplat_pci_bar_readback(struct tinycplat_pci_dev *d, int bar)
{
    uint32_t lo = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn,
                                           PCI_CFG_BAR0 + 4 * bar);
    d->bar_raw[bar] = lo;
    if (lo & 1u) {
        d->bar_io_mask |= (uint8_t)(1u << bar);
        d->bar_base[bar] = lo & 0xFFFFFFFCu;
        return;
    }
    if (((lo >> 1) & 3u) == 2u && bar < 5) {
        uint32_t hi = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn,
                                               PCI_CFG_BAR0 + 4 * (bar + 1));
        d->bar_64_mask |= (uint8_t)(1u << bar);
        d->bar_base[bar] = (uint64_t)(lo & 0xFFFFFFF0u) |
                           ((uint64_t)hi << 32);
    } else {
        d->bar_base[bar] = lo & 0xFFFFFFF0u;
    }
}

uint64_t tinycplat_pci_bar_probe(struct tinycplat_pci_dev *d, int bar)
{
    unsigned off = PCI_CFG_BAR0 + 4 * bar;
    uint32_t orig = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn, off);
    uint32_t mask;
    uint64_t size;
    int is64;
    if (orig & 1u) {
        /* IO BAR: probed by the same write (its size lands in
         * the struct) but not assigned by this surface.  An IO
         * BAR that reads back a zero mask is absent. */
        tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off, 0xFFFFFFFFu);
        mask = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn, off);
        tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off, orig);
        d->bar_io_mask |= (uint8_t)(1u << bar);
        size = (uint32_t)(~(mask & 0xFFFFFFFCu) + 1u);
        d->bar_size[bar] = (mask & 0xFFFFFFFCu) ? size : 0;
        d->bar_base[bar] = orig & 0xFFFFFFFCu;
        /* record the raw value too, as the memory path does:
         * consumers read the BAR's fixed attribute bits (the
         * I/O indicator above all) from bar_raw */
        d->bar_raw[bar] = orig;
        return d->bar_size[bar];
    }
    /* A memory BAR that currently reads zero is unassigned,
     * not absent: presence is what the all-ones mask says. */
    is64 = (((orig >> 1) & 3u) == 2u) && bar < 5;
    tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off, 0xFFFFFFFFu);
    mask = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn, off);
    if (is64) {
        uint32_t orig_hi = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn,
                                                    off + 4);
        uint32_t mask_hi;
        tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off + 4,
                                  0xFFFFFFFFu);
        mask_hi = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn, off + 4);
        tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off + 4, orig_hi);
        size = ~(((uint64_t)mask_hi << 32) | (mask & 0xFFFFFFF0u)) + 1u;
        d->bar_64_mask |= (uint8_t)(1u << bar);
        if (mask_hi == 0 && (mask & 0xFFFFFFF0u) == 0)
            size = 0;
    } else {
        size = (uint32_t)(~(mask & 0xFFFFFFF0u) + 1u);
        if ((mask & 0xFFFFFFF0u) == 0)
            size = 0;
    }
    tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off, orig);
    d->bar_size[bar] = size;
    tinycplat_pci_bar_readback(d, bar);
    return size;
}

void tinycplat_pci_bar_assign(struct tinycplat_pci_dev *d, int bar,
                              uint64_t addr)
{
    unsigned off = PCI_CFG_BAR0 + 4 * bar;
    uint32_t lo = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn, off);
    uint32_t flags = lo & 0xFu;
    tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off,
                              (uint32_t)(addr & 0xFFFFFFFFu) | flags);
    if (d->bar_64_mask & (1u << bar))
        tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off + 4,
                                  (uint32_t)(addr >> 32));
    d->bar_base[bar] = addr;
    tinycplat_pci_bar_readback(d, bar);
}

/* bridge (type 1) registers */
#define PCI_BRIDGE_BUS  0x18
#define PCI_BRIDGE_MEM  0x20

void tinycplat_pci_bridge_open(const struct tinycplat_pci_dev *d,
                               int secondary)
{
    uint32_t v = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn,
                                          PCI_BRIDGE_BUS);
    v = (v & 0xFF000000u) | ((uint32_t)d->bus) |
        ((uint32_t)secondary << 8) | (0xFFu << 16);
    tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, PCI_BRIDGE_BUS, v);
}

void tinycplat_pci_bridge_close(const struct tinycplat_pci_dev *d,
                                int subordinate)
{
    uint32_t v = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn,
                                          PCI_BRIDGE_BUS);
    v = (v & 0xFF00FFFFu) | ((uint32_t)subordinate << 16);
    tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, PCI_BRIDGE_BUS, v);
}

void tinycplat_pci_bridge_mem_window(const struct tinycplat_pci_dev *d,
                                     uint32_t base, uint32_t limit)
{
    uint32_t v;
    if (base > limit) {
        /* base above limit encodes "window disabled" */
        v = 0x0000FFF0u;
    } else {
        v = ((base >> 16) & 0xFFF0u) | (((limit >> 16) & 0xFFF0u) << 16);
    }
    tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, PCI_BRIDGE_MEM, v);
}

/* ---------------------------------------------------------------- */
/* Layer 1: MSI / MSI-X                                              */
/* ---------------------------------------------------------------- */

int tinycplat_pci_msi_info(const struct tinycplat_pci_dev *d,
                           int *is64, int *max_vectors, int *pvm)
{
    uint16_t ctrl;
    if (!d->msi_cap)
        return TINYCPLAT_PCI_ENOCAP;
    ctrl = tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn, d->msi_cap + 2);
    if (is64)
        *is64 = (ctrl >> 7) & 1;
    if (max_vectors)
        *max_vectors = 1 << ((ctrl >> 4) & 7);
    if (pvm)
        *pvm = (ctrl >> 8) & 1;
    return 0;
}

int tinycplat_pci_msi_program(struct tinycplat_pci_dev *d,
                              uint64_t addr, uint32_t data, int vectors)
{
    int is64 = 0, maxv = 1, pvm = 0, granted = 1, mmes = 0, off_data;
    uint16_t ctrl;
    int rc = tinycplat_pci_msi_info(d, &is64, &maxv, &pvm);
    if (rc)
        return rc;
    while (granted * 2 <= vectors && granted < maxv) {
        granted *= 2;
        mmes++;
    }
    ctrl = tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn, d->msi_cap + 2);
    ctrl = (uint16_t)(ctrl & ~1u); /* disable while programming */
    tinycplat_pci_cfg_write16(d->bus, d->dev, d->fn, d->msi_cap + 2, ctrl);
    tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, d->msi_cap + 4,
                              (uint32_t)(addr & 0xFFFFFFFFu));
    if (is64) {
        tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, d->msi_cap + 8,
                                  (uint32_t)(addr >> 32));
        off_data = d->msi_cap + 12;
    } else {
        off_data = d->msi_cap + 8;
    }
    tinycplat_pci_cfg_write16(d->bus, d->dev, d->fn, off_data,
                              (uint16_t)data);
    if (pvm) {
        /* unmask exactly the granted vectors */
        int off_mask = off_data + 4;
        uint32_t m = (granted >= 32) ? 0u : (0xFFFFFFFFu << granted);
        tinycplat_pci_cfg_write32(d->bus, d->dev, d->fn, off_mask, m);
    }
    ctrl = tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn, d->msi_cap + 2);
    ctrl = (uint16_t)((ctrl & ~(7u << 7)) | ((uint16_t)mmes << 7) | 1u);
    tinycplat_pci_cfg_write16(d->bus, d->dev, d->fn, d->msi_cap + 2, ctrl);
    return granted;
}

void tinycplat_pci_msi_off(struct tinycplat_pci_dev *d)
{
    uint16_t ctrl;
    if (!d->msi_cap)
        return;
    ctrl = tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn, d->msi_cap + 2);
    tinycplat_pci_cfg_write16(d->bus, d->dev, d->fn, d->msi_cap + 2,
                              (uint16_t)(ctrl & ~1u));
}

int tinycplat_pci_msix_info(const struct tinycplat_pci_dev *d,
                            int *entries, int *table_bar,
                            uint32_t *table_off, int *pba_bar,
                            uint32_t *pba_off)
{
    uint16_t ctrl;
    uint32_t t, p;
    if (!d->msix_cap)
        return TINYCPLAT_PCI_ENOCAP;
    ctrl = tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn, d->msix_cap + 2);
    t = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn, d->msix_cap + 4);
    p = tinycplat_pci_cfg_read32(d->bus, d->dev, d->fn, d->msix_cap + 8);
    if (entries)
        *entries = (ctrl & 0x7FF) + 1;
    if (table_bar)
        *table_bar = t & 7;
    if (table_off)
        *table_off = t & 0xFFFFFFF8u;
    if (pba_bar)
        *pba_bar = p & 7;
    if (pba_off)
        *pba_off = p & 0xFFFFFFF8u;
    return 0;
}

void tinycplat_pci_msix_entry_write(uint64_t table_base, int idx,
                                    uint64_t addr, uint32_t data,
                                    int masked)
{
    unsigned long e = (unsigned long)table_base + (unsigned)idx * 16;
    tinycplat_mmio_write32(e + 0, (uint32_t)(addr & 0xFFFFFFFFu));
    tinycplat_mmio_write32(e + 4, (uint32_t)(addr >> 32));
    tinycplat_mmio_write32(e + 8, data);
    tinycplat_mmio_write32(e + 12, masked ? 1u : 0u);
}

void tinycplat_pci_msix_entry_read(uint64_t table_base, int idx,
                                   uint64_t *addr, uint32_t *data,
                                   uint32_t *ctrl)
{
    unsigned long e = (unsigned long)table_base + (unsigned)idx * 16;
    if (addr)
        *addr = tinycplat_mmio_read32(e + 0) |
                ((uint64_t)tinycplat_mmio_read32(e + 4) << 32);
    if (data)
        *data = tinycplat_mmio_read32(e + 8);
    if (ctrl)
        *ctrl = tinycplat_mmio_read32(e + 12);
}

void tinycplat_pci_msix_enable(struct tinycplat_pci_dev *d, int enable,
                               int function_mask)
{
    uint16_t ctrl;
    if (!d->msix_cap)
        return;
    ctrl = tinycplat_pci_cfg_read16(d->bus, d->dev, d->fn, d->msix_cap + 2);
    if (enable)
        ctrl = (uint16_t)(ctrl | (1u << 15));
    else
        ctrl = (uint16_t)(ctrl & ~(1u << 15));
    if (function_mask)
        ctrl = (uint16_t)(ctrl | (1u << 14));
    else
        ctrl = (uint16_t)(ctrl & ~(1u << 14));
    tinycplat_pci_cfg_write16(d->bus, d->dev, d->fn, d->msix_cap + 2, ctrl);
}

/* ---------------------------------------------------------------- */
/* Layer 1: coherent DMA memory                                      */
/* ---------------------------------------------------------------- */

#define TINYCPLAT_PCI_DMA_POOL_BYTES (256u * 1024u)

static uint8_t __tinycplat_pci_dma_pool[TINYCPLAT_PCI_DMA_POOL_BYTES]
    __attribute__((aligned(4096)));
static unsigned long __tinycplat_pci_dma_used;

void *tinycplat_pci_dma_alloc(unsigned long n, uint64_t *phys_out)
{
    unsigned long need = (n + 4095ul) & ~4095ul;
    void *p;
    if (need == 0)
        need = 4096;
    if (__tinycplat_pci_dma_used + need > TINYCPLAT_PCI_DMA_POOL_BYTES)
        return 0;
    p = __tinycplat_pci_dma_pool + __tinycplat_pci_dma_used;
    __tinycplat_pci_dma_used += need;
    if (phys_out)
        *phys_out = tinycplat_pci_dma_phys(p);
    return p;
}

uint64_t tinycplat_pci_dma_phys(const void *p)
{
    /* the flat contract: the payload image is identity
     * addressed, so the pointer value is the physical address */
    return (uint64_t)(unsigned long)p;
}

#if defined(TINYCPLAT_ARCH_RISCV64)
/* one full ordering fence; defined in tinycplat-pci-riscv64.s */
void __tinycplat_pci_rv_fence(void);
#endif

static volatile unsigned __tinycplat_pci_barrier_sink;

void tinycplat_pci_dma_sync_dev(const void *p, unsigned long n)
{
#if defined(TINYCPLAT_ARCH_X86_64)
    /* x86 DMA is hardware cache coherent; the volatile access
     * is the compiler ordering point (the compiler in use does
     * not move accesses across it). */
    (void)p; (void)n;
    __tinycplat_pci_barrier_sink = 1;
#elif defined(TINYCPLAT_ARCH_AARCH64)
    /* clean the range to the point of coherency, then order */
    tinycplat_dcache_clean_range((unsigned long)p, n);
    tinycplat_dmb();
#elif defined(TINYCPLAT_ARCH_RISCV64)
    (void)p; (void)n;
    __tinycplat_pci_rv_fence();
#endif
}

void tinycplat_pci_dma_sync_cpu(const void *p, unsigned long n)
{
#if defined(TINYCPLAT_ARCH_X86_64)
    (void)p; (void)n;
    __tinycplat_pci_barrier_sink = 0;
#elif defined(TINYCPLAT_ARCH_AARCH64)
    /* invalidate so the CPU re-reads what the device wrote */
    tinycplat_dcache_inval_range((unsigned long)p, n);
    tinycplat_dmb();
#elif defined(TINYCPLAT_ARCH_RISCV64)
    (void)p; (void)n;
    __tinycplat_pci_rv_fence();
#endif
}

/* ---------------------------------------------------------------- */
/* Layer 2: bring-up                                                 */
/* ---------------------------------------------------------------- */

/* architecture platform defaults (qemu reference machines) */
#if defined(TINYCPLAT_ARCH_X86_64)
# define PCI_DEF_ECAM     0xB0000000ull /* q35 MMCONFIG base */
# define PCI_DEF_MMIO_LO  0xE0000000u
# define PCI_DEF_MMIO_HI  0xF0000000u
# define PCI_DEF_MSI_DATA 0x40          /* first IDT vector handed out */
#elif defined(TINYCPLAT_ARCH_AARCH64)
# define PCI_DEF_ECAM     0x3F000000ull /* virt PCIe ECAM */
# define PCI_DEF_ECAM_BUS_END 15
# define PCI_DEF_MMIO_LO  0x10000000u
# define PCI_DEF_MMIO_HI  0x3F000000u
# define PCI_DEF_PIO      0x3EFF0000ull /* virt PCIe I/O window */
# define PCI_V2M_FRAME    0x08020000ull /* virt GICv2m frame */
# define PCI_V2M_SETSPI   0x40          /* doorbell offset in frame */
# define PCI_V2M_TYPER    0x008
#elif defined(TINYCPLAT_ARCH_RISCV64)
# define PCI_DEF_ECAM     0x30000000ull /* virt PCIe ECAM */
# define PCI_DEF_ECAM_BUS_END 255
# define PCI_DEF_MMIO_LO  0x40000000u
# define PCI_DEF_MMIO_HI  0x80000000u
# define PCI_DEF_PIO      0x03000000ull /* virt PCIe I/O window */
#endif

int tinycplat_pci_bringup(const struct tinycplat_pci_options *opts)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    int access = ps->access;
    uint64_t ecam = ps->ecam_base;
    int bus_start = ps->bus_start, bus_end = ps->bus_end;

    if (opts && opts->access)
        access = opts->access;
    if (opts && opts->ecam_base)
        ecam = opts->ecam_base;
    if (access == TINYCPLAT_PCI_ACCESS_NONE) {
        /* arch default access: ECAM everywhere (x86 keeps the
         * port mechanism available through an explicit option) */
        access = TINYCPLAT_PCI_ACCESS_ECAM;
        if (!ecam)
            ecam = PCI_DEF_ECAM;
#if defined(TINYCPLAT_ARCH_X86_64)
        bus_start = 0; bus_end = 255;
#elif defined(TINYCPLAT_ARCH_AARCH64)
        bus_start = 0; bus_end = PCI_DEF_ECAM_BUS_END;
#elif defined(TINYCPLAT_ARCH_RISCV64)
        bus_start = 0; bus_end = PCI_DEF_ECAM_BUS_END;
#endif
    }
#if defined(TINYCPLAT_ARCH_X86_64)
    if (opts && opts->parse_acpi &&
        access == TINYCPLAT_PCI_ACCESS_ECAM) {
        uint64_t b;
        int s, e;
        int rc = tinycplat_pci_acpi_ecam(&b, &s, &e);
        if (rc)
            return rc;
        ecam = b; bus_start = s; bus_end = e;
    }
    if (access == TINYCPLAT_PCI_ACCESS_PORTIO) {
        tinycplat_pci_use_portio();
    } else
#endif
    {
        tinycplat_pci_use_ecam(ecam, bus_start, bus_end);
    }

    if (opts && opts->mmio_base) {
        ps->mmio_base = ps->mmio_next = opts->mmio_base;
        ps->mmio_limit = opts->mmio_limit;
    } else if (!ps->mmio_base) {
        ps->mmio_base = ps->mmio_next = PCI_DEF_MMIO_LO;
        ps->mmio_limit = PCI_DEF_MMIO_HI;
    }
    if (opts && opts->mmio64_base) {
        ps->mmio64_base = ps->mmio64_next = opts->mmio64_base;
        ps->mmio64_limit = opts->mmio64_limit;
    }
    if (opts && opts->pio_base)
        ps->pio_base = opts->pio_base;
#if defined(PCI_DEF_PIO)
    else if (!ps->pio_base)
        ps->pio_base = PCI_DEF_PIO;
#endif
    if (opts && opts->msi_addr)
        ps->msi_addr = opts->msi_addr;
    if (opts && opts->msi_data)
        ps->msi_data_next = opts->msi_data;

#if defined(TINYCPLAT_ARCH_AARCH64)
    if (!ps->msi_addr) {
        /* GICv2m: the MSI target is the frame's SETSPI_NS
         * doorbell; data values are offsets from the frame's
         * base SPI (read from TYPER at irq_setup time). */
        ps->msi_addr = PCI_V2M_FRAME + PCI_V2M_SETSPI;
        ps->msi_data_next = 0;
    }
#elif defined(TINYCPLAT_ARCH_X86_64)
    if (!ps->msi_data_next)
        ps->msi_data_next = PCI_DEF_MSI_DATA;
    /* msi_addr is formed at irq_setup from the local APIC id */
#endif
    /* riscv64: msi_addr stays 0 - no MSI target on the PLIC
     * platform; pci_irq_setup then reports ENOSUP for MSI and
     * the caller uses the INTx path. */
    return 0;
}

/* ---------------------------------------------------------------- */
/* Layer 2: ACPI MCFG (x86)                                          */
/* ---------------------------------------------------------------- */

#if defined(TINYCPLAT_ARCH_X86_64)

static int __tinycplat_sdt_checksum(const uint8_t *p, unsigned n)
{
    unsigned s = 0, i;
    for (i = 0; i < n; i++)
        s += p[i];
    return (s & 0xFF) == 0;
}

static const uint8_t *__tinycplat_find_rsdp(void)
{
    static const char sig[8] = { 'R', 'S', 'D', ' ', 'P', 'T', 'R', ' ' };
    unsigned long ebda = (unsigned long)
        (*(const volatile uint16_t *)0x40E) << 4;
    unsigned long ranges[2][2];
    int r, i;
    ranges[0][0] = ebda;         ranges[0][1] = ebda + 1024;
    ranges[1][0] = 0xE0000ul;    ranges[1][1] = 0x100000ul;
    for (r = 0; r < 2; r++) {
        unsigned long a;
        for (a = ranges[r][0]; a + 20 <= ranges[r][1]; a += 16) {
            const uint8_t *p = (const uint8_t *)a;
            int ok = 1;
            for (i = 0; i < 8; i++)
                if (p[i] != (uint8_t)sig[i])
                    ok = 0;
            if (ok && __tinycplat_sdt_checksum(p, 20))
                return p;
        }
    }
    return 0;
}

int tinycplat_pci_acpi_ecam(uint64_t *base, int *bus_start, int *bus_end)
{
    const uint8_t *rsdp = __tinycplat_find_rsdp();
    const uint8_t *sdt = 0;
    uint32_t sdt_len;
    int use_xsdt, i, nent, esz;
    if (!rsdp)
        return TINYCPLAT_PCI_ENOACPI;
    if (rsdp[15] >= 2) { /* revision: XSDT */
        uint64_t a = 0;
        int k;
        for (k = 0; k < 8; k++)
            a |= (uint64_t)rsdp[24 + k] << (8 * k);
        sdt = (const uint8_t *)(unsigned long)a;
        use_xsdt = 1;
    } else {
        uint32_t a = 0;
        int k;
        for (k = 0; k < 4; k++)
            a |= (uint32_t)rsdp[16 + k] << (8 * k);
        sdt = (const uint8_t *)(unsigned long)a;
        use_xsdt = 0;
    }
    if (!sdt)
        return TINYCPLAT_PCI_ENOACPI;
    /* the root table's own signature + full-length checksum
     * (a header-only partial sum is not the ACPI checksum) */
    if (use_xsdt) {
        if (!(sdt[0] == 'X' && sdt[1] == 'S' && sdt[2] == 'D' &&
              sdt[3] == 'T'))
            return TINYCPLAT_PCI_ENOACPI;
    } else {
        if (!(sdt[0] == 'R' && sdt[1] == 'S' && sdt[2] == 'D' &&
              sdt[3] == 'T'))
            return TINYCPLAT_PCI_ENOACPI;
    }
    sdt_len = 0;
    for (i = 0; i < 4; i++)
        sdt_len |= (uint32_t)sdt[4 + i] << (8 * i);
    if (sdt_len < 36 || sdt_len > (1u << 20) ||
        !__tinycplat_sdt_checksum(sdt, sdt_len))
        return TINYCPLAT_PCI_ENOACPI;
    esz = use_xsdt ? 8 : 4;
    nent = (int)((sdt_len - 36) / esz);
    for (i = 0; i < nent; i++) {
        const uint8_t *e = sdt + 36 + i * esz;
        uint64_t a = 0;
        int k;
        const uint8_t *t;
        uint32_t tlen;
        if (use_xsdt) {
            for (k = 0; k < 8; k++)
                a |= (uint64_t)e[k] << (8 * k);
        } else {
            for (k = 0; k < 4; k++)
                a |= (uint32_t)e[k] << (8 * k);
        }
        t = (const uint8_t *)(unsigned long)a;
        if (!(t[0] == 'M' && t[1] == 'C' && t[2] == 'F' && t[3] == 'G'))
            continue;
        tlen = 0;
        for (k = 0; k < 4; k++)
            tlen |= (uint32_t)t[4 + k] << (8 * k);
        if (!__tinycplat_sdt_checksum(t, tlen) || tlen < 60)
            return TINYCPLAT_PCI_ENOACPI;
        /* first allocation structure, segment 0 only */
        {
            const uint8_t *al = t + 44;
            uint64_t b = 0;
            uint16_t seg = 0;
            for (k = 0; k < 8; k++)
                b |= (uint64_t)al[k] << (8 * k);
            seg = (uint16_t)(al[8] | (al[9] << 8));
            if (seg != 0)
                return TINYCPLAT_PCI_ENOACPI;
            if (base)
                *base = b;
            if (bus_start)
                *bus_start = al[10];
            if (bus_end)
                *bus_end = al[11];
        }
        return 0;
    }
    return TINYCPLAT_PCI_ENOACPI;
}
#endif /* x86 ACPI */

/* ---------------------------------------------------------------- */
/* Layer 2: scan                                                     */
/* ---------------------------------------------------------------- */

static uint64_t __tinycplat_align_up(uint64_t v, uint64_t a)
{
    return (v + a - 1) & ~(a - 1);
}

/* assign one BAR of dev from the state windows, keeping an
 * address that is already inside the applicable window */
static int __tinycplat_pci_assign_bar(struct tinycplat_pci_dev *d, int bar)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    uint64_t size = d->bar_size[bar];
    uint64_t cur = d->bar_base[bar];
    int is64;
    if (size == 0 || (d->bar_io_mask & (1u << bar)))
        return 0; /* absent, or IO (probed, not assigned) */
    is64 = (d->bar_64_mask & (1u << bar)) != 0;
    if (is64 && ps->mmio64_limit > ps->mmio64_base) {
        if (cur >= ps->mmio64_base && cur + size <= ps->mmio64_limit &&
            (cur & (size - 1)) == 0)
            return 0; /* already placed in the 64-bit window */
        {
            uint64_t a = __tinycplat_align_up(ps->mmio64_next, size);
            if (a + size > ps->mmio64_limit)
                return TINYCPLAT_PCI_ENOSPACE;
            tinycplat_pci_bar_assign(d, bar, a);
            ps->mmio64_next = a + size;
            return 0;
        }
    }
    if (cur >= ps->mmio_base && cur + size <= ps->mmio_limit &&
        (cur & (size - 1)) == 0)
        return 0; /* already placed in the window */
    {
        uint64_t a = __tinycplat_align_up(ps->mmio_next, size);
        if (a + size > ps->mmio_limit || a > 0xFFFFFFFFull)
            return TINYCPLAT_PCI_ENOSPACE;
        tinycplat_pci_bar_assign(d, bar, a);
        ps->mmio_next = (uint32_t)(a + size);
        return 0;
    }
}

static void __tinycplat_pci_scan_bus(int bus);

static void __tinycplat_pci_visit(int bus, int dev, int fn)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    struct tinycplat_pci_dev scratch;
    struct tinycplat_pci_dev *d = &scratch;
    int slot = -1, nbar, i, is_bridge;
    if (tinycplat_pci_read_header(bus, dev, fn, &scratch) != 0)
        return;
    if (ps->ndevs < TINYCPLAT_PCI_MAX_DEVS) {
        int i;
        slot = ps->ndevs++;
        /* manual copy: the flat environment's libtcc1 has no
         * memmove on every target, and a struct assignment is
         * exactly what the compiler lowers to one */
        for (i = 0; i < (int)sizeof(scratch); i++)
            ((uint8_t *)&ps->devs[slot])[i] = ((uint8_t *)&scratch)[i];
        d = &ps->devs[slot];
    }
    is_bridge = (d->base_class == 0x06 && d->subclass == 0x04);
    nbar = is_bridge ? 2 : 6;
    /* A device that is already placed and enabled is in service
     * under an owner: firmware that handed it over running, or,
     * in a peer seat, the service system beside this program -
     * the disks, the network and the console there are its own.
     * Sizing such a device quiesces it under its owner (the
     * command write below drops its decode and bus mastering,
     * and the BARs are rewritten while it works), and a device
     * in service does not survive that, so it is inventoried
     * from the readback the header read already took and is not
     * written at all.  Its BAR sizes stay zero; a consumer that
     * claims the device for itself probes the BAR it takes
     * through tinycplat_pci_bar_addr, as it always has.  A
     * bridge in service keeps its programming the same way:
     * only the scan of the bus behind it still runs, under the
     * bus number it already forwards. */
    {
        uint16_t cmd = tinycplat_pci_command_read(d);
        int placed = 0;
        for (i = 0; i < nbar; i++) {
            if (d->bar_base[i] != 0)
                placed = 1;
            if (d->bar_64_mask & (1u << i))
                i++; /* the upper half is not a BAR of its own */
        }
        if (is_bridge) {
            uint32_t buses = tinycplat_pci_cfg_read32(
                d->bus, d->dev, d->fn, PCI_BRIDGE_BUS);
            if ((buses >> 8) & 0xFFu)
                placed = 1;
        }
        if (placed && (cmd & TINYCPLAT_PCI_CMD_BME) &&
            (cmd & (TINYCPLAT_PCI_CMD_MEM | TINYCPLAT_PCI_CMD_IO))) {
            if (is_bridge) {
                uint32_t buses = tinycplat_pci_cfg_read32(
                    d->bus, d->dev, d->fn, PCI_BRIDGE_BUS);
                int secondary = (int)((buses >> 8) & 0xFFu);
                if (secondary && secondary != d->bus)
                    __tinycplat_pci_scan_bus(secondary);
            }
            return;
        }
    }
    /* quiesce while probing and assigning */
    tinycplat_pci_command_bits(d, TINYCPLAT_PCI_CMD_MEM |
                               TINYCPLAT_PCI_CMD_BME, 0);
    for (i = 0; i < nbar; i++) {
        tinycplat_pci_bar_probe(d, i);
        if (d->bar_64_mask & (1u << i))
            i++; /* the upper half is not a BAR of its own */
    }
    if (is_bridge) {
        int secondary;
        uint32_t before32;
        uint64_t before64;
        for (i = 0; i < nbar; i++)
            __tinycplat_pci_assign_bar(d, i);
        tinycplat_pci_command_bits(d, TINYCPLAT_PCI_CMD_IO |
                                   TINYCPLAT_PCI_CMD_MEM |
                                   TINYCPLAT_PCI_CMD_BME, 1);
        secondary = ++ps->bus_next;
        tinycplat_pci_bridge_open(d, secondary);
        before32 = ps->mmio_next;
        before64 = ps->mmio64_next;
        __tinycplat_pci_scan_bus(secondary);
        tinycplat_pci_bridge_close(d, ps->bus_next);
        if (ps->mmio_next != before32) {
            uint32_t lo = before32 & ~0xFFFFFu;
            uint32_t hi = (uint32_t)__tinycplat_align_up(ps->mmio_next,
                                                         0x100000u) - 1u;
            tinycplat_pci_bridge_mem_window(d, lo, hi);
        }
        (void)before64; /* 64-bit window forwarding (prefetchable
                         * window) is not programmed by this scan;
                         * 64-bit BARs behind a bridge are placed
                         * in the 32-bit window, see CHECK */
        return;
    }
    for (i = 0; i < nbar; i++) {
        __tinycplat_pci_assign_bar(d, i);
        if (d->bar_64_mask & (1u << i))
            i++;
    }
    if (!(d->base_class == 0x06 && d->subclass == 0x00))
        tinycplat_pci_command_bits(d, TINYCPLAT_PCI_CMD_MEM |
                                   TINYCPLAT_PCI_CMD_BME, 1);
}

static void __tinycplat_pci_scan_bus(int bus)
{
    int dev, fn;
    for (dev = 0; dev < 32; dev++) {
        uint16_t vendor = tinycplat_pci_cfg_read16(bus, dev, 0, 0);
        int fns, fnmax;
        if (vendor == 0xFFFF)
            continue;
        fns = (tinycplat_pci_cfg_read8(bus, dev, 0, PCI_CFG_HDRTYPE) &
               0x80) ? 8 : 1;
        fnmax = fns;
        for (fn = 0; fn < fnmax; fn++) {
            if (fn > 0 &&
                tinycplat_pci_cfg_read16(bus, dev, fn, 0) == 0xFFFF)
                continue;
            __tinycplat_pci_visit(bus, dev, fn);
        }
    }
}

int tinycplat_pci_scan(void)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    if (ps->access == TINYCPLAT_PCI_ACCESS_NONE)
        return TINYCPLAT_PCI_ENOACCESS;
    ps->ndevs = 0;
    ps->bus_next = ps->bus_start;
    __tinycplat_pci_scan_bus(ps->bus_start);
    ps->flags |= TINYCPLAT_PCI_F_SCANNED;
    return ps->ndevs;
}

struct tinycplat_pci_dev *tinycplat_pci_find(uint16_t vendor,
                                             uint16_t device, int nth)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    int i;
    for (i = 0; i < ps->ndevs; i++) {
        if (ps->devs[i].vendor == vendor && ps->devs[i].device == device) {
            if (nth-- == 0)
                return &ps->devs[i];
        }
    }
    return 0;
}

struct tinycplat_pci_dev *tinycplat_pci_find_class(uint8_t base_class,
                                                   int nth)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
    int i;
    for (i = 0; i < ps->ndevs; i++) {
        if (ps->devs[i].base_class == base_class) {
            if (nth-- == 0)
                return &ps->devs[i];
        }
    }
    return 0;
}

uint64_t tinycplat_pci_bar_addr(struct tinycplat_pci_dev *d, int bar)
{
    if (d->bar_size[bar] == 0)
        tinycplat_pci_bar_probe(d, bar);
    if (d->bar_size[bar] == 0 || (d->bar_io_mask & (1u << bar)))
        return 0;
    if (!d->bar_base[bar])
        if (__tinycplat_pci_assign_bar(d, bar) != 0)
            return 0;
    return d->bar_base[bar];
}

/* ---------------------------------------------------------------- */
/* Layer 2: interrupt set-up                                         */
/* ---------------------------------------------------------------- */

int tinycplat_pci_irq_setup(struct tinycplat_pci_dev *d,
                            tinycplat_irq_handler fn, void *ctx,
                            int intx_irq)
{
    struct tinycplat_pci_state *ps = &tinycplat_pci_state;
#if defined(TINYCPLAT_ARCH_X86_64)
    /* the MSI target is derived from the local APIC id, so a
     * target always exists on x86 */
    int have_target = 1;
#else
    int have_target = ps->msi_addr != 0;
#endif
    if (d->msi_cap && have_target) {
        uint64_t addr = ps->msi_addr;
        uint32_t data = ps->msi_data_next;
        uint32_t index = data; /* allocation offset; the aarch64
                                * branch rewrites data itself */
        int irq, granted;
#if defined(TINYCPLAT_ARCH_X86_64)
        /* MSI address: the local APIC of the boot CPU, unless
         * the user configured a target address of their own */
        if (!addr)
            addr = 0xFEE00000ull |
                   ((uint64_t)(tinycplat_lapic_id() & 0xFF) << 12);
        irq = (int)data; /* the data value is the IDT vector */
#elif defined(TINYCPLAT_ARCH_AARCH64)
        /* The value written to SETSPI_NS is the absolute SPI
         * id (the frame subtracts its own base); TYPER's base
         * field is that first absolute id.  Callers allocate
         * vectors by offset (msi_data_next), so the programmed
         * data value is base + offset - and is the intid. */
        {
            uint32_t typer = tinycplat_mmio_read32(
                (unsigned long)(addr - PCI_V2M_SETSPI + PCI_V2M_TYPER));
            int base_spi = (int)((typer >> 16) & 0x3FF);
            uint32_t cfg;
            irq = base_spi + (int)data;
            data = (uint32_t)irq;
            /* A SETSPI_NS write is an edge event at the
             * distributor: configure the SPI edge-triggered
             * (the reset default, level-sensitive, drops the
             * doorbell pulse before the CPU interface can take
             * it) and target the boot CPU (a no-op write on a
             * uniprocessor GIC, where the register is RAZ/WI,
             * but required on a multiprocessor one). */
            cfg = tinycplat_gicd_read(0xC00 + (unsigned)(irq / 16) * 4);
            cfg |= 2u << ((unsigned)(irq & 15) * 2);
            tinycplat_gicd_write(0xC00 + (unsigned)(irq / 16) * 4, cfg);
            tinycplat_gic_set_target(irq, 1);
        }
#else
        irq = (int)data;
#endif
        if (!addr)
            return TINYCPLAT_PCI_ENOSUP; /* MSI exists but the
                                          * platform has no MSI
                                          * target configured */
        granted = tinycplat_pci_msi_program(d, addr, data, 1);
        if (granted < 0)
            return granted;
        ps->msi_data_next = index + 1;
        if (tinycplat_irq_register(irq, fn, ctx) != 0)
            return TINYCPLAT_PCI_ENOSPACE;
        tinycplat_irq_line_enable(irq, 1);
        return irq;
    }
    if (intx_irq >= 0 && d->int_pin) {
        if (tinycplat_irq_register(intx_irq, fn, ctx) != 0)
            return TINYCPLAT_PCI_ENOSPACE;
        tinycplat_irq_line_enable(intx_irq, 1);
        return intx_irq;
    }
    if (d->msi_cap)
        return TINYCPLAT_PCI_ENOSUP; /* MSI exists but the platform
                                      * has no MSI target configured */
    return TINYCPLAT_PCI_ENOSUP;
}
