/* tinycvirt-pt.h - device passthrough surface of the platform
 * library's virtualization layer: hand a whole real PCIe device
 * to a guest.
 *
 * The service VM this surface exists for is not a served guest:
 * it is a working component of the virtual machine monitor
 * itself, and the devices it drives directly are trusted-
 * component devices.  The IOMMU's job on this surface follows
 * from that: it contains the OTHER (user) guests and device
 * fault spillover, not the service VM itself.  Where no IOMMU
 * is present, assignment to the service VM can still stand -
 * but only when the caller names that choice (see the DMA
 * modes below): without an IOMMU no other guest is DMA-isolated
 * from the assigned device, and the surface records that fact
 * in the assignment object instead of passing silently.
 *
 * This layer is mechanism only: BAR windows mapped through
 * stage 2, a config-space mediation policy, DMA isolation via
 * the IOMMU, physical interrupt forwarding.  It contains no
 * device model and no device driver: what the guest does with
 * the device once it can reach it is the guest's own code, and
 * emulating a device that is not there is the VMM program's
 * business, not this layer's.
 *
 * The layering and interleave rules of tinycvirt.h apply
 * unchanged: layer 1 is one function per mechanism step, layer
 * 2 composes layer 1 only, takes its defaults from an options
 * struct, and both layers share the one public assignment
 * object - a flow may start at layer 2, drop to layer 1 for
 * one step and hand back, and no convenience call overwrites a
 * value the user set through layer 1.
 *
 * Config space of an assigned device has three named policies:
 *
 *   MEDIATED (the default): the ECAM window is NOT mapped into
 *   the guest.  Guest config accesses arrive as MMIO exits and
 *   the mediation helper answers them against the real config
 *   space with three filters: BAR writes update only the
 *   guest-visible shadow value (and the stage-2 window follows
 *   the shadow, so the device stays reachable at the address
 *   the guest chose), the MSI / MSI-X capability ranges are
 *   read-only to the guest (interrupt programming stays with
 *   the hypervisor), and everything else passes through.
 *
 *   DIRECT: the device's config page is mapped into the guest
 *   1:1 and the guest programs the real registers.  Named
 *   sharp edge: a guest BAR write then moves the real BAR
 *   while stage 2 still maps the old address - the layer
 *   cannot follow, which is why MEDIATED is the default.
 *
 *   HIDDEN applies to functions that are NOT assigned: the
 *   absent helper answers their config reads as "no device"
 *   (all ones) and drops writes, so an unassigned function is
 *   invisible to the guest.
 *
 * Evidence per architecture, stated once here and again at
 * each section: aarch64 carries the full mechanism (SMMUv3
 * stage-2 stream binding, mediated config, INTx forwarding
 * via software list registers) and is exercised
 * end to end by the test payload on qemu virt.  x86_64 and
 * riscv64 carry the same interface shape: their stage-2 BAR
 * mapping is real (EPT / G-stage), but VT-d / the RISC-V
 * IOMMU are not implemented in this build, so their DMA bind
 * reports TINYCVIRT_PT_E_NOIOMMU unless the caller explicitly
 * accepts an unisolated assignment, and their interrupt
 * forwarding reports TINYCVIRT_PT_E_UNSUPPORTED with the reason
 * named at the declaration.
 */
#ifndef TINYCVIRT_PT_H
#define TINYCVIRT_PT_H

#include "tinycvirt.h"
#include "tinycplat-pci.h"

/* config-space policies (see the introduction) */
#define TINYCVIRT_PT_CFG_MEDIATED 0
#define TINYCVIRT_PT_CFG_DIRECT   1
/* HIDDEN is not an assignment policy; it is what the absent
 * helper applies to unassigned functions. */

/* DMA isolation modes for the options structs */
#define TINYCVIRT_PT_DMA_REQUIRE          0  /* fail without IOMMU */
#define TINYCVIRT_PT_DMA_ALLOW_UNISOLATED 1  /* named downgrade:
    * assign without DMA isolation; the assignment object
    * records dma_isolated == 0.  Per the positioning above
    * this is a legitimate choice for the service VM; it is
    * never taken silently. */

/* named negative results beyond the tinycvirt.h codes */
#define TINYCVIRT_PT_E_NOIOMMU     (-100)  /* DMA isolation was
    * required (or a bind was attempted) but no IOMMU is
    * available / bound on this platform or configuration */
#define TINYCVIRT_PT_E_UNSUPPORTED (-101)  /* the mechanism is
    * named but not implemented on this platform / in this
    * build (the declaration that returns it says why) */
#define TINYCVIRT_PT_E_IO          (-102)  /* a hardware
    * handshake timed out or reported an error (SMMU command
    * queue, in this build) */

#if defined(TINYCPLAT_ARCH_AARCH64)

/* ------------------------------------------------------------ */
/* aarch64: SMMUv3 (layer 1)                                     */
/* ------------------------------------------------------------ */

#define TINYCVIRT_A64_SMMU_MAX_STREAMS 64

/* decoded fault (event queue record) */
#define TINYCVIRT_A64_SMMU_F_STAGE2 0x01  /* fault at stage 2 */
#define TINYCVIRT_A64_SMMU_F_WRITE  0x02  /* the access wrote */
#define TINYCVIRT_A64_SMMU_F_READ   0x04  /* the access read */

struct tinycvirt_a64_smmu_fault {
    uint32_t type;      /* event type (0x10 = F_TRANSLATION) */
    uint32_t sid;       /* stream id that faulted */
    uint64_t iova;      /* input address that faulted */
    uint32_t flags;     /* TINYCVIRT_A64_SMMU_F_* */
    uint32_t raw[8];    /* the record, verbatim */
};

struct tinycvirt_a64_smmu {
    uint64_t base;          /* register block physical base */
    uint32_t idr0, idr5;    /* probed identification registers */
    uint64_t strtab_pa;     /* stream table (linear format) */
    unsigned strtab_log2size;
    uint64_t cmdq_pa;
    unsigned cmdq_log2size;
    uint32_t cmdq_prod;     /* producer counter (with wrap bit) */
    uint64_t evtq_pa;
    unsigned evtq_log2size;
    uint32_t evtq_cons;     /* consumer counter (with wrap bit) */
    int enabled;
    /* bound streams: sid -> vmid, for teardown + TLB upkeep */
    struct { uint32_t sid; uint16_t vmid; uint8_t used; }
        streams[TINYCVIRT_A64_SMMU_MAX_STREAMS];
    int nstreams;
};

/* Probe the register block at `base`: fills idr0/idr5 and
 * reports whether stage-2 translation is supported
 * (TINYCVIRT_PT_E_UNSUPPORTED when IDR0.S2P reads 0).  Does not
 * touch any other register. */
int tinycvirt_a64_smmu_probe(struct tinycvirt_a64_smmu *s,
                             uint64_t base);

/* Program the SMMU from caller-supplied queue/table memory
 * (physical == pointer under the flat contract; the buffers
 * are zeroed by this call): linear stream table of
 * 2^strtab_log2size entries, command and event queues of
 * 2^log2size entries.  Ends with the queues and the SMMU
 * enabled.  Call probe first (or accept the probe this call
 * performs when idr0 is still 0). */
int tinycvirt_a64_smmu_init(struct tinycvirt_a64_smmu *s,
                            void *strtab, unsigned strtab_log2size,
                            void *cmdq, unsigned cmdq_log2size,
                            void *evtq, unsigned evtq_log2size);

/* Bind one stream to a VM: the stream table entry translates
 * through the VM's stage-2 root with the VM's vmid, with
 * stage-2 fault recording on, followed by a config invalidate
 * + sync.  The STE's stage-2 fields mirror the VTCR the virt
 * layer runs the VM with; if the VM's stage 2 does not cover
 * an address the device DMAs to, the SMMU faults (that is the
 * isolation property, and the fault is readable below). */
int tinycvirt_a64_smmu_stream_add(struct tinycvirt_a64_smmu *s,
                                  struct tinycvirt_vm *vm,
                                  uint32_t sid);
/* Remove a stream binding: entry invalidated, config
 * invalidate + VM-wide stage-2 TLB invalidate + sync. */
int tinycvirt_a64_smmu_stream_remove(struct tinycvirt_a64_smmu *s,
                                     uint32_t sid);

/* Fault records: pending count, and pop one record (returns 1
 * and fills `out`, or 0 when the queue is empty). */
int tinycvirt_a64_smmu_fault_pending(struct tinycvirt_a64_smmu *s);
int tinycvirt_a64_smmu_fault_read(struct tinycvirt_a64_smmu *s,
                                  struct tinycvirt_a64_smmu_fault *out);

/* Layer 2: probe + init at a platform base with library-owned
 * buffers (256-entry stream table, 256-entry queues). */
int tinycvirt_a64_smmu_open(struct tinycvirt_a64_smmu *s,
                            uint64_t base);

/* ------------------------------------------------------------ */
/* aarch64: assignment (layers 1 + 2)                            */
/* ------------------------------------------------------------ */

struct tinycvirt_a64_pt_bar {
    int      index;      /* BAR number in the device */
    uint64_t pa;         /* device-side (host) physical base */
    uint64_t ipa;        /* guest address it is mapped at */
    uint64_t size;       /* bytes; 0 = BAR absent */
    int      mapped;
    uint64_t guest_raw;  /* MEDIATED: the value the guest
                          * believes this BAR holds (both
                          * dwords for a 64-bit BAR) */
    uint64_t scan_raw;   /* the value the host scan read from
                          * the device: its low bits are the
                          * BAR's fixed attribute bits (type /
                          * prefetchable, or the I/O
                          * indicator), which no guest write
                          * may change */
};

#define TINYCVIRT_A64_PT_MAX_CAPS 4

struct tinycvirt_a64_pt_assign {
    struct tinycvirt_vm *vm;
    struct tinycvirt_a64_smmu *smmu;  /* NULL when unisolated */
    uint8_t bus, dev, fn;
    uint16_t vendor, device;
    uint32_t sid;
    int      cfg_policy;    /* TINYCVIRT_PT_CFG_* */
    uint64_t cfg_ipa_base;  /* guest ECAM base for mediation */
    uint64_t bar_ipa;       /* first guest BAR address from the
                             * bind options; 0 = host addresses */
    int      dma_isolated;  /* 1 = stream bound in the SMMU */
    uint16_t cmd_shadow;    /* guest-visible command register */
    struct tinycvirt_a64_pt_bar bars[6];
    /* config ranges the guest may read but not write
     * (MSI / MSI-X capabilities), recorded at bind time */
    struct { uint8_t off, len; } cap_ro[TINYCVIRT_A64_PT_MAX_CAPS];
    int      ncap_ro;
    int      pintid;        /* physical INTx id; -1 = unrouted */
    int      vintid;        /* virtual INTx id presented */
    unsigned irq_forwards;  /* forwards performed */
    int      irq_masked;    /* physical line masked at the
                             * distributor while a forwarded
                             * copy is in flight in a list
                             * register; cleared (and the line
                             * unmasked) by the exit handler
                             * once the copy is consumed */
    int      irq_held;      /* physical line masked and the
                             * event held because the guest has
                             * not enabled the virtual id in
                             * its own distributor view; released
                             * (and the line unmasked) by the
                             * exit handler once it has */
    /* The guest's own distributor view, for consumers that
     * emulate the distributor in software: whether the guest
     * has enabled a virtual id, and the priority it
     * programmed for it.  Forwarding consults the view when
     * it is installed: an id the guest has not enabled is
     * never presented (on hardware the distributor gate is
     * what keeps it from the CPU interface), and a presented
     * copy carries the guest's own priority.  NULL = no
     * software distributor; forwarding is ungated and the
     * priority comes from the physical distributor. */
    int    (*virt_enabled)(void *ctx, int vintid);
    unsigned (*virt_prio)(void *ctx, int vintid);
    void    *virt_ctx;
    int      in_use;
};

struct tinycvirt_a64_pt_options {
    uint32_t sid;          /* 0 = derive (bus<<8)|(dev<<3)|fn,
                            * the identity RID->SID mapping of
                            * the qemu virt PCIe root complex */
    uint64_t bar_ipa;      /* first guest BAR address;
                            * 0 = place at the host addresses */
    uint64_t cfg_ipa_base; /* 0 = the host ECAM base */
    int      cfg_policy;   /* 0 = MEDIATED */
    int      dma_mode;     /* TINYCVIRT_PT_DMA_* */
    int      pintid;       /* physical INTx id; -1 = no route */
    int      vintid;       /* 0 = same number as pintid */
};

/* Layer 1 steps.  bind fills the assignment object from an
 * enumerated device (the pci face must have scanned it: host
 * BAR addresses come from the scan).  map_bars places every
 * present MMIO BAR into the VM's stage 2 starting at the
 * options' bar_ipa (or the host addresses), page-rounded, and
 * records the guest-visible BAR values.  dma_bind binds the
 * device's stream in the SMMU to this VM.  enable sets
 * MEM + bus-master in the real command register.  Each step
 * has its inverse; release (layer 2) runs them all backwards. */
int tinycvirt_a64_pt_bind(struct tinycvirt_a64_pt_assign *a,
                          struct tinycvirt_vm *vm,
                          const struct tinycplat_pci_dev *d,
                          const struct tinycvirt_a64_pt_options *opts);
int tinycvirt_a64_pt_map_bars(struct tinycvirt_a64_pt_assign *a);
int tinycvirt_a64_pt_unmap_bars(struct tinycvirt_a64_pt_assign *a);
int tinycvirt_a64_pt_dma_bind(struct tinycvirt_a64_pt_assign *a,
                              struct tinycvirt_a64_smmu *s);
int tinycvirt_a64_pt_dma_unbind(struct tinycvirt_a64_pt_assign *a);
int tinycvirt_a64_pt_enable(struct tinycvirt_a64_pt_assign *a);
int tinycvirt_a64_pt_disable(struct tinycvirt_a64_pt_assign *a);

/* Interrupt forwarding, layer 1.  irq_route records the
 * physical->virtual INTx pairing and enables the physical
 * line at the distributor.  On a TINYCVIRT_A64_EXIT_INTERRUPT
 * exit the VMM reads the physical acknowledge with
 * irq_read_ack and offers the id to each assignment's
 * irq_forward; the one whose pintid matches completes the
 * physical interrupt itself (EOIR + deactivate) and injects
 * the virtual interrupt as a software list register.
 * (The hardware-linked list-register form - HW bit set, the
 * guest's virtual EOI deactivating the physical interrupt -
 * is not used: on this GIC model a hardware-linked entry's
 * pending state lands under the physical id in the virtual
 * distributor and never signals the guest, so the link is
 * not available to build on.  The declaration of
 * irq_forward in the implementation names this again.)
 * While the forwarded copy is in flight the physical line
 * is masked at the distributor and the assignment records
 * that (irq_masked): a still-asserted level line would
 * otherwise re-pend on every resume and the exit storm
 * starves the guest of the cycles it needs to take the
 * virtual interrupt at all.  The exit handler clears the
 * mask once no list register holds the virtual id any more
 * (pt_handle_exit does this on every exit for the
 * assignment); the device deasserts by its own register
 * protocol (e.g. the guest handler reading its
 * interrupt-cause register), exactly as on bare metal, and
 * the next assertion forwards again.  irq_forward returns 1
 * when it injected, 2 when a copy of the same virtual id is
 * already in flight, 0 when the id is not this assignment's.
 *
 * Reading the acknowledge consumes it at the CPU interface,
 * so irq_read_ack stashes the id it read: repeated calls
 * return the stashed id until a matching irq_forward (or
 * irq_drop) consumes it.  An id nobody claims is finished
 * with irq_drop (priority drop + deactivate, no injection). */
int tinycvirt_a64_pt_irq_route(struct tinycvirt_a64_pt_assign *a,
                               int pintid, int vintid);
int tinycvirt_a64_pt_irq_read_ack(void);
int tinycvirt_a64_pt_irq_forward(struct tinycvirt_a64_pt_assign *a,
                                 struct tinycvirt_vcpu *vcpu,
                                 int pintid);
void tinycvirt_a64_pt_irq_drop(int pintid);

/* Config mediation, layer 1.  cfg_exit_handle answers one
 * MMIO exit against the assignment: returns 1 when the exit
 * was this device's config space and has been fully handled
 * (guest register filled / write applied, pc advanced), 0
 * when the address names a different function (the caller
 * then offers it to the next assignment or to the absent
 * helper).  cfg_absent_handle answers an exit for a function
 * with no assignment: reads come back all-ones, writes are
 * dropped, pc advanced; it always returns 1.  cfg_direct_map
 * implements the DIRECT policy: maps this device's 4 KiB
 * config page into the VM at the guest ECAM address. */
int tinycvirt_a64_pt_cfg_exit_handle(struct tinycvirt_a64_pt_assign *a,
                                     struct tinycvirt_vcpu *vcpu,
                                     struct tinycvirt_exit *ex);
int tinycvirt_a64_pt_cfg_absent_handle(struct tinycvirt_vcpu *vcpu,
                                       struct tinycvirt_exit *ex,
                                       uint64_t cfg_ipa_base);
int tinycvirt_a64_pt_cfg_direct_map(struct tinycvirt_a64_pt_assign *a);

/* Layer 2: one-call assignment and release, plus the wrapped
 * exit handler.  assign_device runs bind -> DMA -> map ->
 * route -> enable; with dma_mode REQUIRE and no SMMU it fails
 * with TINYCVIRT_PT_E_NOIOMMU before anything is mapped.
 * handle_exit offers one exit to the passthrough mechanisms
 * (interrupt forwarding, then config mediation) and returns 1
 * when one of them consumed it. */
int tinycvirt_a64_pt_assign_device(struct tinycvirt_a64_pt_assign *a,
                                   struct tinycvirt_vm *vm,
                                   struct tinycvirt_a64_smmu *smmu,
                                   const struct tinycplat_pci_dev *d,
                                   const struct tinycvirt_a64_pt_options *opts);
int tinycvirt_a64_pt_assign_by_id(struct tinycvirt_a64_pt_assign *a,
                                  struct tinycvirt_vm *vm,
                                  struct tinycvirt_a64_smmu *smmu,
                                  uint16_t vendor, uint16_t device,
                                  const struct tinycvirt_a64_pt_options *opts);
int tinycvirt_a64_pt_release_device(struct tinycvirt_a64_pt_assign *a);
int tinycvirt_a64_pt_handle_exit(struct tinycvirt_a64_pt_assign *a,
                                 struct tinycvirt_vcpu *vcpu,
                                 struct tinycvirt_exit *ex);

#endif /* TINYCPLAT_ARCH_AARCH64 */

#if defined(TINYCPLAT_ARCH_X86_64)

/* ------------------------------------------------------------ */
/* x86_64: assignment shape.  BAR mapping through EPT is real; */
/* VT-d is not implemented in this build, so dma_bind reports  */
/* TINYCVIRT_PT_E_NOIOMMU unless the assignment explicitly     */
/* accepts the unisolated mode, and irq forwarding reports     */
/* TINYCVIRT_PT_E_UNSUPPORTED: forwarding a physical IOAPIC line  */
/* needs external-interrupt exiting plus a virtual IOAPIC /    */
/* posted-interrupt model, neither of which this build has.    */
/* ------------------------------------------------------------ */

struct tinycvirt_x86_pt_bar {
    int      index;
    uint64_t pa, ipa, size;
    int      mapped;
    uint32_t guest_raw;
};

struct tinycvirt_x86_pt_assign {
    struct tinycvirt_vm *vm;
    uint8_t bus, dev, fn;
    uint16_t vendor, device;
    int      cfg_policy;
    uint64_t bar_ipa;       /* from the bind options */
    int      dma_isolated;  /* always 0 in this build */
    struct tinycvirt_x86_pt_bar bars[6];
    int      pintid;        /* IOAPIC line; -1 = unrouted */
    int      vintid;        /* IDT vector presented */
    int      in_use;
};

struct tinycvirt_x86_pt_options {
    uint64_t bar_ipa;      /* 0 = host addresses */
    int      cfg_policy;
    int      dma_mode;     /* TINYCVIRT_PT_DMA_* */
    int      pintid;       /* -1 = no route */
    int      vintid;
};

int tinycvirt_x86_pt_bind(struct tinycvirt_x86_pt_assign *a,
                          struct tinycvirt_vm *vm,
                          const struct tinycplat_pci_dev *d,
                          const struct tinycvirt_x86_pt_options *opts);
int tinycvirt_x86_pt_map_bars(struct tinycvirt_x86_pt_assign *a);
int tinycvirt_x86_pt_unmap_bars(struct tinycvirt_x86_pt_assign *a);
int tinycvirt_x86_pt_dma_bind(struct tinycvirt_x86_pt_assign *a);
int tinycvirt_x86_pt_enable(struct tinycvirt_x86_pt_assign *a);
int tinycvirt_x86_pt_disable(struct tinycvirt_x86_pt_assign *a);
int tinycvirt_x86_pt_irq_route(struct tinycvirt_x86_pt_assign *a,
                               int pintid, int vintid);
int tinycvirt_x86_pt_assign_device(struct tinycvirt_x86_pt_assign *a,
                                   struct tinycvirt_vm *vm,
                                   const struct tinycplat_pci_dev *d,
                                   const struct tinycvirt_x86_pt_options *opts);
int tinycvirt_x86_pt_release_device(struct tinycvirt_x86_pt_assign *a);

#endif /* TINYCPLAT_ARCH_X86_64 */

#if defined(TINYCPLAT_ARCH_RISCV64)

/* ------------------------------------------------------------ */
/* riscv64: assignment shape.  BAR mapping through the G-stage */
/* is real; the RISC-V IOMMU is not implemented in this build  */
/* (and the qemu virt machine in use has no IOMMU device), so  */
/* dma_bind reports TINYCVIRT_PT_E_NOIOMMU unless the          */
/* assignment explicitly accepts the unisolated mode, and irq  */
/* forwarding reports TINYCVIRT_PT_E_UNSUPPORTED: the virt       */
/* platform's PLIC has no MSI/IMSIC path to forward into a     */
/* guest in this build.                                        */
/* ------------------------------------------------------------ */

struct tinycvirt_rv_pt_bar {
    int      index;
    uint64_t pa, ipa, size;
    int      mapped;
    uint32_t guest_raw;
};

struct tinycvirt_rv_pt_assign {
    struct tinycvirt_vm *vm;
    uint8_t bus, dev, fn;
    uint16_t vendor, device;
    int      cfg_policy;
    uint64_t bar_ipa;       /* from the bind options */
    int      dma_isolated;  /* always 0 in this build */
    struct tinycvirt_rv_pt_bar bars[6];
    int      pintid;        /* PLIC source; -1 = unrouted */
    int      vintid;        /* guest external interrupt source */
    int      in_use;
};

struct tinycvirt_rv_pt_options {
    uint64_t bar_ipa;      /* 0 = host addresses */
    int      cfg_policy;
    int      dma_mode;     /* TINYCVIRT_PT_DMA_* */
    int      pintid;       /* -1 = no route */
    int      vintid;
};

int tinycvirt_rv_pt_bind(struct tinycvirt_rv_pt_assign *a,
                         struct tinycvirt_vm *vm,
                         const struct tinycplat_pci_dev *d,
                         const struct tinycvirt_rv_pt_options *opts);
int tinycvirt_rv_pt_map_bars(struct tinycvirt_rv_pt_assign *a);
int tinycvirt_rv_pt_unmap_bars(struct tinycvirt_rv_pt_assign *a);
int tinycvirt_rv_pt_dma_bind(struct tinycvirt_rv_pt_assign *a);
int tinycvirt_rv_pt_enable(struct tinycvirt_rv_pt_assign *a);
int tinycvirt_rv_pt_disable(struct tinycvirt_rv_pt_assign *a);
int tinycvirt_rv_pt_irq_route(struct tinycvirt_rv_pt_assign *a,
                              int pintid, int vintid);
int tinycvirt_rv_pt_assign_device(struct tinycvirt_rv_pt_assign *a,
                                  struct tinycvirt_vm *vm,
                                  const struct tinycplat_pci_dev *d,
                                  const struct tinycvirt_rv_pt_options *opts);
int tinycvirt_rv_pt_release_device(struct tinycvirt_rv_pt_assign *a);

#endif /* TINYCPLAT_ARCH_RISCV64 */

#endif /* TINYCVIRT_PT_H */
