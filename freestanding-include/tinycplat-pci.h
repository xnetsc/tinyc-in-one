/* tinycplat-pci.h - PCIe / PCI host bridge surface of the
 * platform library for cpu-only (flat) targets.
 *
 * This is the entry layer for driving real devices from a flat
 * program: configuration space access, bus enumeration, BAR
 * sizing and assignment, bus-master enable, coherent DMA memory
 * and MSI / MSI-X configuration wired into the interrupt
 * machinery of tinycplat.h.  It stops at "the device is
 * reachable, mapped and can DMA" - the device driver proper is
 * the user's own C code on top of this surface.
 *
 * The layering rule of the platform library applies unchanged:
 *
 *   Layer 1 is the complete C translation of the host bridge
 *   operations: one function per configuration-space access,
 *   BAR probe, capability walk step, MSI programming step.
 *   Flexibility lives here.
 *
 *   Layer 2 integrates the multi-step flows on top of layer 1
 *   only: host bring-up (access method + windows), a full bus
 *   scan that sizes, assigns and enables, find-a-device,
 *   map-a-BAR and set-up-my-interrupt one-call helpers.  A
 *   convenience function is implemented exclusively with
 *   layer 1 calls, takes its defaults from an options struct
 *   and never overwrites a value the user set through layer 1
 *   (a BAR the user already assigned inside the window is
 *   kept, a capability the user already programmed is not
 *   redone).
 *
 * Both layers share the one state object below
 * (struct tinycplat_pci_state, fully public); the convenience
 * layer keeps no private shadow state, and a flow may start
 * with layer 2, drop to layer 1 for one step and hand back.
 *
 * DMA addressing is physical and direct: there is no IOMMU on
 * this surface.  Under the flat contract the payload image is
 * identity addressed, so a DMA buffer's physical address is
 * its pointer value; tinycplat_pci_dma_phys() names that fact
 * instead of hiding it.
 */
#ifndef TINYCPLAT_PCI_H
#define TINYCPLAT_PCI_H

#include "tinycplat.h"

#define TINYCPLAT_PCI_MAX_DEVS 32

/* configuration access methods */
#define TINYCPLAT_PCI_ACCESS_NONE  0
#define TINYCPLAT_PCI_ACCESS_ECAM  1   /* memory-mapped config space */
#define TINYCPLAT_PCI_ACCESS_PORTIO 2  /* x86 CF8/CFC ports only */

/* pci state flags */
#define TINYCPLAT_PCI_F_HOST    0x01  /* access method configured */
#define TINYCPLAT_PCI_F_SCANNED 0x02  /* a scan has populated devs[] */

/* command register bits */
#define TINYCPLAT_PCI_CMD_IO    0x0001
#define TINYCPLAT_PCI_CMD_MEM   0x0002
#define TINYCPLAT_PCI_CMD_BME   0x0004

/* capability ids this surface walks by name */
#define TINYCPLAT_PCI_CAP_PM    0x01
#define TINYCPLAT_PCI_CAP_MSI   0x05
#define TINYCPLAT_PCI_CAP_PCIE  0x10
#define TINYCPLAT_PCI_CAP_MSIX  0x11

/* named negative results */
#define TINYCPLAT_PCI_ENOACCESS (-1)  /* no access method configured */
#define TINYCPLAT_PCI_ENOCAP    (-2)  /* capability not present */
#define TINYCPLAT_PCI_ENOSUP    (-3)  /* not supported on this platform */
#define TINYCPLAT_PCI_ENOSPACE  (-4)  /* window / table / pool exhausted */
#define TINYCPLAT_PCI_ENOACPI   (-5)  /* ACPI MCFG not found (x86) */

/* One enumerated function.  Filled by the layer 1 header read;
 * the BAR fields are completed by the probe / assignment steps
 * (during a scan, or by the user's own layer 1 calls). */
struct tinycplat_pci_dev {
    uint8_t bus, dev, fn;
    uint16_t vendor, device;
    uint8_t revision, prog_if, subclass, base_class;
    uint8_t header_type;        /* bit 7: multi-function */
    uint8_t int_pin, int_line;
    uint16_t subsystem_vendor, subsystem;  /* type 0 headers */
    uint32_t bar_raw[6];        /* as last read from config space */
    uint64_t bar_base[6];       /* assigned address; 0 = none */
    uint64_t bar_size[6];       /* probed size in bytes; 0 = absent */
    uint8_t bar_io_mask;        /* bit i: BAR i is an IO BAR */
    uint8_t bar_64_mask;        /* bit i: BAR i is 64-bit (pair) */
    int msi_cap;                /* config offsets; 0 = absent */
    int msix_cap;
    int pcie_cap;
};

/* The one shared PCI state object. */
struct tinycplat_pci_state {
    unsigned flags;             /* TINYCPLAT_PCI_F_* */
    int access;                 /* TINYCPLAT_PCI_ACCESS_* */
    uint64_t ecam_base;         /* ECAM physical base */
    int bus_start, bus_end;     /* ECAM bus range covered */
    /* BAR assignment windows */
    uint32_t mmio_base, mmio_next, mmio_limit;      /* 32-bit */
    uint64_t mmio64_base, mmio64_next, mmio64_limit; /* 64-bit */
    /* CPU base of the host bridge's I/O window: a device port
     * is reached at pio_base + port.  0 when the platform has
     * no memory-mapped I/O window - on x86 the PIO accessors
     * use the native port instructions instead. */
    uint64_t pio_base;
    /* platform MSI target: the address / data pair a device is
     * programmed with.  msi_addr == 0 means this platform has
     * no MSI target configured (MSI programming then reports
     * TINYCPLAT_PCI_ENOSUP).  msi_data_next is the data value
     * the next MSI setup hands out; on x86 it is an IDT vector,
     * on aarch64 an offset into the GICv2m SPI range, and the
     * dispatched IRQ number is derived from it per arch (see
     * tinycplat_pci_irq_setup). */
    uint64_t msi_addr;
    uint32_t msi_data_next;
    int bus_next;               /* scan: next unassigned bus no. */
    struct tinycplat_pci_dev devs[TINYCPLAT_PCI_MAX_DEVS];
    int ndevs;
};

extern struct tinycplat_pci_state tinycplat_pci_state;
struct tinycplat_pci_state *tinycplat_pci_get_state(void);

/* ------------------------------------------------------------------ */
/* Layer 1: host bridge operations, one function per operation         */
/* ------------------------------------------------------------------ */

/* Access method selection.  After either call, the cfg access
 * functions below work; before, they return 0 / drop writes and
 * the flows report TINYCPLAT_PCI_ENOACCESS. */
void tinycplat_pci_use_ecam(uint64_t base, int bus_start, int bus_end);
#if defined(TINYCPLAT_ARCH_X86_64)
void tinycplat_pci_use_portio(void);   /* CF8 / CFC mechanism #1 */
#endif

/* Configuration space access, by bus/device/function + offset. */
uint8_t  tinycplat_pci_cfg_read8(int bus, int dev, int fn, unsigned off);
uint16_t tinycplat_pci_cfg_read16(int bus, int dev, int fn, unsigned off);
uint32_t tinycplat_pci_cfg_read32(int bus, int dev, int fn, unsigned off);
void tinycplat_pci_cfg_write8(int bus, int dev, int fn, unsigned off,
                              uint8_t v);
void tinycplat_pci_cfg_write16(int bus, int dev, int fn, unsigned off,
                               uint16_t v);
void tinycplat_pci_cfg_write32(int bus, int dev, int fn, unsigned off,
                               uint32_t v);

/* Device I/O space: record the CPU base of the host bridge's
 * I/O window (bring-up does this from the options or the arch
 * default).  The accessors move one byte at a device port:
 * on x86 they are the native port instructions and the window
 * base plays no role; elsewhere they are MMIO at
 * pio_base + port, dropped / 0 while no window is recorded.
 * A function decodes I/O transactions only while its command
 * register's I/O bit is set (see command_bits). */
void    tinycplat_pci_use_pio(uint64_t base);
uint8_t tinycplat_pci_pio_read8(uint16_t port);
void    tinycplat_pci_pio_write8(uint16_t port, uint8_t v);

/* Fill a dev struct from a function's header (ids, class,
 * header type, interrupt pin/line, subsystem, BAR raw values,
 * capability offsets).  Returns 0, or -1 when no device answers
 * at the address (vendor reads 0xFFFF). */
int tinycplat_pci_read_header(int bus, int dev, int fn,
                              struct tinycplat_pci_dev *out);

/* Command / status register. */
uint16_t tinycplat_pci_command_read(const struct tinycplat_pci_dev *d);
void     tinycplat_pci_command_write(const struct tinycplat_pci_dev *d,
                                     uint16_t cmd);
uint32_t tinycplat_pci_status_read(const struct tinycplat_pci_dev *d);
/* Set or clear command bits (TINYCPLAT_PCI_CMD_*) one by one. */
void     tinycplat_pci_command_bits(const struct tinycplat_pci_dev *d,
                                    uint16_t bits, int on);

/* BAR steps.  bar_probe performs the all-ones sizing probe of
 * one BAR (and of its upper half when 64-bit), records
 * base/size/kind in the struct and restores the BAR's previous
 * value; it returns the size (0 = BAR absent).  bar_assign
 * writes an address into a BAR (both halves when 64-bit) and
 * records it.  bar_readback refreshes bar_raw/bar_base from
 * config space. */
uint64_t tinycplat_pci_bar_probe(struct tinycplat_pci_dev *d, int bar);
void     tinycplat_pci_bar_assign(struct tinycplat_pci_dev *d, int bar,
                                  uint64_t addr);
void     tinycplat_pci_bar_readback(struct tinycplat_pci_dev *d, int bar);

/* Capability list walk.  find_cap returns the config offset of
 * the first capability with the given id (0 = absent), starting
 * the walk at the header's capability pointer; cap_next
 * continues from a known offset. */
int tinycplat_pci_find_cap(const struct tinycplat_pci_dev *d, int cap_id);
int tinycplat_pci_cap_next(const struct tinycplat_pci_dev *d, int off,
                           int cap_id);

/* Bridge (type 1 header) steps: program the bus number
 * registers (subordinate is set to the provisional 0xFF by
 * bridge_open and closed to the real last bus by
 * bridge_close), and the memory forwarding window. */
void tinycplat_pci_bridge_open(const struct tinycplat_pci_dev *d,
                               int secondary);
void tinycplat_pci_bridge_close(const struct tinycplat_pci_dev *d,
                                int subordinate);
void tinycplat_pci_bridge_mem_window(const struct tinycplat_pci_dev *d,
                                     uint32_t base, uint32_t limit);

/* MSI programming, step by step.  msi_info decodes the
 * capability: 64-bit address capable, number of vectors the
 * device may request (1..32), per-vector masking present.
 * msi_program writes address + data, requests `vectors`
 * (rounded down to a power of two, capped by the device's
 * multiple-message-capable field), enables MSI and returns the
 * number of vectors granted, or a named negative.  The caller
 * owns the address/data choice at this layer. */
int  tinycplat_pci_msi_info(const struct tinycplat_pci_dev *d,
                            int *is64, int *max_vectors, int *pvm);
int  tinycplat_pci_msi_program(struct tinycplat_pci_dev *d,
                               uint64_t addr, uint32_t data, int vectors);
void tinycplat_pci_msi_off(struct tinycplat_pci_dev *d);

/* MSI-X programming, step by step.  msix_info decodes the
 * capability: entry count, table BAR + offset, PBA BAR +
 * offset.  Table entries are programmed through plain MMIO at
 * the table BAR's assigned address (the caller maps/assigns the
 * BAR first); msix_entry_write writes one entry and its vector
 * control (masked bit).  msix_enable sets the MSI-X enable bit
 * and the function mask. */
int  tinycplat_pci_msix_info(const struct tinycplat_pci_dev *d,
                             int *entries, int *table_bar,
                             uint32_t *table_off, int *pba_bar,
                             uint32_t *pba_off);
void tinycplat_pci_msix_entry_write(uint64_t table_base, int idx,
                                    uint64_t addr, uint32_t data,
                                    int masked);
void tinycplat_pci_msix_entry_read(uint64_t table_base, int idx,
                                   uint64_t *addr, uint32_t *data,
                                   uint32_t *ctrl);
void tinycplat_pci_msix_enable(struct tinycplat_pci_dev *d, int enable,
                               int function_mask);

/* Coherent DMA memory.  dma_alloc hands out cache-coherent,
 * 4096-aligned memory from a library pool; the memory is
 * physically contiguous in chunks of the allocation size
 * rounded up to whole pages.  dma_phys is the physical address
 * of a pool pointer (identity under the flat contract).
 * The sync pair brackets device access to a buffer the CPU has
 * written (sync_dev, before the device reads) or the device
 * has written (sync_cpu, before the CPU reads); what they do
 * per architecture is named in the implementation: x86_64 -
 * hardware coherent, ordering fence only; aarch64 - cache
 * clean / clean+invalidate by range over the pool's lines;
 * riscv64 - ordering fence (the qemu virt platform's DMA is
 * cache coherent; the surface names this instead of faking
 * cache operations the ISA does not give M-mode here). */
void    *tinycplat_pci_dma_alloc(unsigned long n, uint64_t *phys_out);
uint64_t tinycplat_pci_dma_phys(const void *p);
void     tinycplat_pci_dma_sync_dev(const void *p, unsigned long n);
void     tinycplat_pci_dma_sync_cpu(const void *p, unsigned long n);

/* ------------------------------------------------------------------ */
/* Layer 2: convenience - multi-step flows built on layer 1 only       */
/* ------------------------------------------------------------------ */

struct tinycplat_pci_options {
    int access;          /* 0 = arch default; ACCESS_* otherwise */
    uint64_t ecam_base;  /* 0 = arch default (or ACPI when asked) */
    int parse_acpi;      /* x86: take the ECAM base from ACPI MCFG */
    uint32_t mmio_base, mmio_limit;    /* 0 = arch default window */
    uint64_t mmio64_base, mmio64_limit;
    uint64_t pio_base;   /* I/O window base; 0 = arch default */
    uint64_t msi_addr;   /* 0 = arch default (0 stays 0 on riscv) */
    uint32_t msi_data;   /* first data value to hand out; 0 = default */
};

/* Host bring-up: configure the access method, the BAR
 * assignment windows, the I/O window base and the platform
 * MSI target into the shared state.  Values the user already
 * set through layer 1 are
 * honoured: bring-up with an access method already configured
 * keeps it unless the options name another one.  Returns 0 or
 * a named negative. */
int tinycplat_pci_bringup(const struct tinycplat_pci_options *opts);

#if defined(TINYCPLAT_ARCH_X86_64)
/* ACPI: resolve the ECAM base + bus range from the MCFG table
 * (RSDP scan of the EBDA / 0xE0000..0xFFFFF window, RSDT/XSDT
 * walk, MCFG checksum verified).  Returns 0 and fills the
 * outputs, or TINYCPLAT_PCI_ENOACPI.
 *
 * PC firmware form of ECAM discovery: the RSDP is located by
 * scanning the EBDA / 0xE0000 window, a shape only PC firmware
 * has, so this function exists only in the x86 section.  Other
 * architectures have no discovery counterpart: their ECAM
 * base arrives from the UEFI configuration table or the
 * device tree and is handed to tinycplat_pci_use_ecam()
 * directly. */
int tinycplat_pci_acpi_ecam(uint64_t *base, int *bus_start, int *bus_end);
#endif

/* Full enumeration: scan from bus_start, recurse through
 * bridges (programming their bus numbers and memory windows),
 * probe every BAR, assign addresses from the state windows
 * (keeping BARs already inside the window), and enable
 * MEM + bus-master on every function found (bridges also IO).
 * Results land in state.devs[]; returns the device count or a
 * named negative. */
int tinycplat_pci_scan(void);

/* Find the nth (0-based) enumerated device with the given
 * vendor/device id, or with the given base class; NULL when
 * there is no such device. */
struct tinycplat_pci_dev *tinycplat_pci_find(uint16_t vendor,
                                             uint16_t device, int nth);
struct tinycplat_pci_dev *tinycplat_pci_find_class(uint8_t base_class,
                                                   int nth);

/* The usable address of a BAR, assigning it from the window
 * first when that has not happened (during scan or by hand).
 * Returns 0 when the BAR is absent or the window is full. */
uint64_t tinycplat_pci_bar_addr(struct tinycplat_pci_dev *d, int bar);

/* Interrupt set-up in one call.  Prefers MSI: programs the
 * device with the platform MSI target from the state, then
 * registers `fn` with the interrupt machinery under the number
 * the platform will dispatch it as (x86: the IDT vector;
 * aarch64: the GIC interrupt id; the number is returned).
 * With MSI unavailable and intx_irq >= 0, registers `fn` under
 * intx_irq instead and enables that line at the controller -
 * the caller names the number because INTx routing (bridge
 * swizzle, board wiring) is platform knowledge; the device's
 * int_pin field says which pin it asserts.  Returns the IRQ
 * number registered under, or a named negative. */
int tinycplat_pci_irq_setup(struct tinycplat_pci_dev *d,
                            tinycplat_irq_handler fn, void *ctx,
                            int intx_irq);

#endif /* TINYCPLAT_PCI_H */
