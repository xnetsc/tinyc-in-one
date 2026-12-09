/* tinycvirt-pt-aarch64.c - aarch64 device passthrough: SMMUv3
 * stage-2 stream binding, stage-2 BAR mapping, config-space
 * mediation and INTx forwarding via software list registers.
 * See tinycvirt-pt.h for the contract.
 *
 * Register facts below are the SMMUv3 programming interface
 * (IHI 0070) as the qemu virt machine implements it: SMMU at
 * the platform base the caller names (0x09050000 on virt),
 * linear stream table, 64-byte stream table entries.
 */
#include "tinycvirt-pt.h"

#if defined(TINYCPLAT_ARCH_AARCH64)

/* ---------------------------------------------------------------- */
/* small helpers                                                     */

static void pt_zero(void *p, unsigned long n)
{
    unsigned char *c = (unsigned char *)p;
    while (n--)
        *c++ = 0;
}

static uint64_t pt_align_up(uint64_t v, uint64_t a)
{
    return (v + a - 1) & ~(a - 1);
}

/* ---------------------------------------------------------------- */
/* SMMUv3                                                            */

#define SMMU_IDR0        0x0000
#define SMMU_IDR5        0x0014
#define SMMU_CR0         0x0020
#define SMMU_CR0ACK      0x0024
#define SMMU_GBPA        0x0044
#define SMMU_STRTAB_BASE 0x0080
#define SMMU_STRTAB_CFG  0x0088
#define SMMU_CMDQ_BASE   0x0090
#define SMMU_CMDQ_PROD   0x0098
#define SMMU_CMDQ_CONS   0x009C
#define SMMU_EVTQ_BASE   0x00A0
#define SMMU_EVTQ_PROD   0x00A8
#define SMMU_EVTQ_CONS   0x00AC

#define SMMU_CR0_SMMUEN  (1u << 0)
#define SMMU_CR0_EVTQEN  (1u << 2)
#define SMMU_CR0_CMDQEN  (1u << 3)

#define CMD_PREFETCH_CONFIG 0x01
#define CMD_CFGI_STE        0x03
#define CMD_TLBI_S12_VMALL  0x28
#define CMD_SYNC            0x46

static uint32_t smmu_rd(struct tinycvirt_a64_smmu *s, unsigned off)
{
    return tinycplat_mmio_read32((unsigned long)(s->base + off));
}

static void smmu_wr(struct tinycvirt_a64_smmu *s, unsigned off, uint32_t v)
{
    tinycplat_mmio_write32((unsigned long)(s->base + off), v);
}

static void smmu_wr64(struct tinycvirt_a64_smmu *s, unsigned off, uint64_t v)
{
    tinycplat_mmio_write32((unsigned long)(s->base + off), (uint32_t)v);
    tinycplat_mmio_write32((unsigned long)(s->base + off + 4),
                           (uint32_t)(v >> 32));
}

int tinycvirt_a64_smmu_probe(struct tinycvirt_a64_smmu *s, uint64_t base)
{
    if (!s || !base)
        return TINYCVIRT_E_INVAL;
    s->base = base;
    s->idr0 = smmu_rd(s, SMMU_IDR0);
    s->idr5 = smmu_rd(s, SMMU_IDR5);
    if (!(s->idr0 & 1u))                /* S2P (IDR0 bit 0) */
        return TINYCVIRT_PT_E_UNSUPPORTED;
    return TINYCVIRT_OK;
}

static int smmu_cr0_wait(struct tinycvirt_a64_smmu *s, uint32_t want)
{
    int i;
    for (i = 0; i < 100000; i++) {
        if (smmu_rd(s, SMMU_CR0ACK) == want)
            return TINYCVIRT_OK;
    }
    return TINYCVIRT_PT_E_IO;
}

static int smmu_cmd(struct tinycvirt_a64_smmu *s,
                    uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3)
{
    uint32_t mask = (1u << s->cmdq_log2size) - 1;
    volatile uint32_t *e = (volatile uint32_t *)
        (unsigned long)(s->cmdq_pa + (uint64_t)(s->cmdq_prod & mask) * 16);
    e[0] = w0; e[1] = w1; e[2] = w2; e[3] = w3;
    tinycplat_dsb();
    s->cmdq_prod++;
    smmu_wr(s, SMMU_CMDQ_PROD, s->cmdq_prod);
    return TINYCVIRT_OK;
}

static int smmu_sync(struct tinycvirt_a64_smmu *s)
{
    uint32_t cons;
    int i, rc;
    rc = smmu_cmd(s, CMD_SYNC, 0, 0, 0);
    if (rc != TINYCVIRT_OK)
        return rc;
    for (i = 0; i < 1000000; i++) {
        cons = smmu_rd(s, SMMU_CMDQ_CONS);
        if ((cons & 0xFFFFFFu) == (s->cmdq_prod & 0xFFFFFFu)) {
            if ((cons >> 24) & 0x7Fu)
                return TINYCVIRT_PT_E_IO;  /* CONS.ERR */
            return TINYCVIRT_OK;
        }
    }
    return TINYCVIRT_PT_E_IO;
}

int tinycvirt_a64_smmu_init(struct tinycvirt_a64_smmu *s,
                            void *strtab, unsigned strtab_log2size,
                            void *cmdq, unsigned cmdq_log2size,
                            void *evtq, unsigned evtq_log2size)
{
    int rc;
    uint32_t gbpa;
    if (!s || !strtab || !cmdq || !evtq)
        return TINYCVIRT_E_INVAL;
    if (strtab_log2size > 20 || cmdq_log2size > 20 || evtq_log2size > 20)
        return TINYCVIRT_E_INVAL;
    if (!s->base)
        return TINYCVIRT_E_STATE;
    if (!s->idr0) {
        rc = tinycvirt_a64_smmu_probe(s, s->base);
        if (rc != TINYCVIRT_OK)
            return rc;
    }
    pt_zero(strtab, (unsigned long)64 << strtab_log2size);
    pt_zero(cmdq, (unsigned long)16 << cmdq_log2size);
    pt_zero(evtq, (unsigned long)32 << evtq_log2size);
    s->strtab_pa = (uint64_t)(unsigned long)strtab;
    s->strtab_log2size = strtab_log2size;
    s->cmdq_pa = (uint64_t)(unsigned long)cmdq;
    s->cmdq_log2size = cmdq_log2size;
    s->cmdq_prod = 0;
    s->evtq_pa = (uint64_t)(unsigned long)evtq;
    s->evtq_log2size = evtq_log2size;
    s->evtq_cons = 0;
    s->nstreams = 0;

    /* make sure we start from off, then program the tables */
    smmu_wr(s, SMMU_CR0, 0);
    rc = smmu_cr0_wait(s, 0);
    if (rc != TINYCVIRT_OK)
        return rc;
    smmu_wr64(s, SMMU_STRTAB_BASE, s->strtab_pa);
    smmu_wr(s, SMMU_STRTAB_CFG, strtab_log2size);  /* linear */
    smmu_wr64(s, SMMU_CMDQ_BASE,
              s->cmdq_pa | (uint64_t)cmdq_log2size);
    smmu_wr(s, SMMU_CMDQ_PROD, 0);
    smmu_wr(s, SMMU_CMDQ_CONS, 0);
    smmu_wr64(s, SMMU_EVTQ_BASE,
              s->evtq_pa | (uint64_t)evtq_log2size);
    smmu_wr(s, SMMU_EVTQ_PROD, 0);
    smmu_wr(s, SMMU_EVTQ_CONS, 0);
    /* global bypass off for unmatched streams: clear GBPA.ABORT
     * so an unbound stream faults instead of passing through */
    gbpa = smmu_rd(s, SMMU_GBPA);
    gbpa &= ~(1u << 20);
    gbpa |= 1u << 31;                   /* UPDATE */
    smmu_wr(s, SMMU_GBPA, gbpa);
    smmu_wr(s, SMMU_CR0, SMMU_CR0_EVTQEN | SMMU_CR0_CMDQEN);
    rc = smmu_cr0_wait(s, SMMU_CR0_EVTQEN | SMMU_CR0_CMDQEN);
    if (rc != TINYCVIRT_OK)
        return rc;
    smmu_wr(s, SMMU_CR0,
            SMMU_CR0_SMMUEN | SMMU_CR0_EVTQEN | SMMU_CR0_CMDQEN);
    rc = smmu_cr0_wait(s,
                       SMMU_CR0_SMMUEN | SMMU_CR0_EVTQEN | SMMU_CR0_CMDQEN);
    if (rc != TINYCVIRT_OK)
        return rc;
    s->enabled = 1;
    return TINYCVIRT_OK;
}

/* layer 2: library-owned buffers */
/* queue/table bases must be aligned to their total size: the
 * SMMU masks the programmed base with the table size when it
 * fetches entries (a lesser alignment silently redirects the
 * fetch to a different, zero-filled address) */
static uint8_t pt_smmu_strtab[64 * 256] __attribute__((aligned(16384)));
static uint8_t pt_smmu_cmdq[16 * 256] __attribute__((aligned(4096)));
static uint8_t pt_smmu_evtq[32 * 256] __attribute__((aligned(8192)));

int tinycvirt_a64_smmu_open(struct tinycvirt_a64_smmu *s, uint64_t base)
{
    int rc;
    if (!s)
        return TINYCVIRT_E_INVAL;
    rc = tinycvirt_a64_smmu_probe(s, base);
    if (rc != TINYCVIRT_OK)
        return rc;
    return tinycvirt_a64_smmu_init(s, pt_smmu_strtab, 8,
                                   pt_smmu_cmdq, 8, pt_smmu_evtq, 8);
}

/* stage-2 STE fields, mirroring VTCR_RUN in tinycvirt-aarch64.c:
 * T0SZ 24, start level 1, WB walks, inner shareable, 4 KiB
 * granule, 40-bit output size. */
static void smmu_ste_write_s2(struct tinycvirt_a64_smmu *s, uint32_t sid,
                              struct tinycvirt_vm *vm)

{
    volatile uint32_t *ste = (volatile uint32_t *)(unsigned long)
        (s->strtab_pa + (uint64_t)sid * 64);
    uint64_t ttb = (uint64_t)(unsigned long)vm->s2.root;
    uint32_t w5 = 24u                /* S2T0SZ */
        | (1u << 6)                  /* S2SL0 = 1 */
        | (1u << 8)                  /* S2IRGN = WB */
        | (1u << 10)                 /* S2ORGN = WB */
        | (3u << 12)                 /* S2SH = inner */
        | (0u << 14)                 /* S2TG = 4 KiB */
        | (2u << 16)                 /* S2PS = 40-bit */
        | (1u << 19)                 /* S2AA64 */
        | (1u << 21)                 /* S2AFFD */
        | (1u << 22)                 /* S2HD */
        | (1u << 23)                 /* S2HA */
        | (1u << 26);                /* S2R: record stage-2 faults */
    int i;
    for (i = 0; i < 16; i++)
        ste[i] = 0;
    ste[5] = w5;
    ste[6] = (uint32_t)(ttb & 0xFFFFFFF0ull);
    ste[7] = (uint32_t)((ttb >> 32) & 0xFFFFFull);
    ste[4] = vm->vmid & 0xFFFFu;     /* S2VMID */
    tinycplat_dsb();
    ste[0] = 1u | (6u << 1);         /* V | Config: S2 enabled,
                                      * stage-1 disabled, no abort
                                      * (bit pattern 0b110) */
    tinycplat_dsb();
}

int tinycvirt_a64_smmu_stream_add(struct tinycvirt_a64_smmu *s,
                                  struct tinycvirt_vm *vm,

                                  uint32_t sid)
{
    int i, rc;
    if (!s || !vm || !s->enabled)
        return TINYCVIRT_E_STATE;
    if (sid >= (1u << s->strtab_log2size))
        return TINYCVIRT_E_INVAL;
    for (i = 0; i < TINYCVIRT_A64_SMMU_MAX_STREAMS; i++)
        if (s->streams[i].used && s->streams[i].sid == sid)
            return TINYCVIRT_E_STATE;
    for (i = 0; i < TINYCVIRT_A64_SMMU_MAX_STREAMS; i++)
        if (!s->streams[i].used)
            break;
    if (i == TINYCVIRT_A64_SMMU_MAX_STREAMS)
        return TINYCVIRT_E_NOMEM;
    smmu_ste_write_s2(s, sid, vm);
    rc = smmu_cmd(s, CMD_CFGI_STE, sid, 0, 1u);   /* w1=SID, w2=Leaf */
    if (rc == TINYCVIRT_OK)
        rc = smmu_sync(s);
    if (rc != TINYCVIRT_OK)
        return rc;
    s->streams[i].used = 1;
    s->streams[i].sid = sid;
    s->streams[i].vmid = (uint16_t)vm->vmid;
    s->nstreams++;
    return TINYCVIRT_OK;
}

int tinycvirt_a64_smmu_stream_remove(struct tinycvirt_a64_smmu *s,
                                     uint32_t sid)
{
    int i, rc = TINYCVIRT_OK;
    uint16_t vmid = 0;
    volatile uint32_t *ste;
    if (!s || !s->enabled)
        return TINYCVIRT_E_STATE;
    for (i = 0; i < TINYCVIRT_A64_SMMU_MAX_STREAMS; i++)
        if (s->streams[i].used && s->streams[i].sid == sid) {
            vmid = s->streams[i].vmid;
            s->streams[i].used = 0;
            s->nstreams--;
            break;
        }
    if (i == TINYCVIRT_A64_SMMU_MAX_STREAMS)
        return TINYCVIRT_E_INVAL;
    ste = (volatile uint32_t *)(unsigned long)
        (s->strtab_pa + (uint64_t)sid * 64);
    ste[0] = 0;                                 /* V = 0 */
    tinycplat_dsb();
    rc = smmu_cmd(s, CMD_CFGI_STE, sid, 0, 1u);
    if (rc == TINYCVIRT_OK)
        rc = smmu_cmd(s, CMD_TLBI_S12_VMALL, vmid, 0, 0);
    if (rc == TINYCVIRT_OK)
        rc = smmu_sync(s);
    return rc;
}

int tinycvirt_a64_smmu_fault_pending(struct tinycvirt_a64_smmu *s)
{
    uint32_t prod;
    if (!s || !s->enabled)
        return 0;
    prod = smmu_rd(s, SMMU_EVTQ_PROD);
    return (int)((prod - s->evtq_cons) & ((2u << s->evtq_log2size) - 1));
}

int tinycvirt_a64_smmu_fault_read(struct tinycvirt_a64_smmu *s,
                                  struct tinycvirt_a64_smmu_fault *out)
{
    uint32_t mask = (1u << s->evtq_log2size) - 1;
    volatile uint32_t *e;
    int i;
    if (!s || !out || !s->enabled)
        return 0;
    if (!tinycvirt_a64_smmu_fault_pending(s))
        return 0;
    e = (volatile uint32_t *)(unsigned long)
        (s->evtq_pa + (uint64_t)(s->evtq_cons & mask) * 32);
    for (i = 0; i < 8; i++)
        out->raw[i] = e[i];
    out->type = out->raw[0] & 0xFFu;
    out->sid = out->raw[1];
    out->iova = (uint64_t)out->raw[4] | ((uint64_t)out->raw[5] << 32);
    out->flags = 0;
    if (out->raw[3] & (1u << 7))
        out->flags |= TINYCVIRT_A64_SMMU_F_STAGE2;
    if (out->raw[3] & (1u << 3))
        out->flags |= TINYCVIRT_A64_SMMU_F_READ;
    else
        out->flags |= TINYCVIRT_A64_SMMU_F_WRITE;
    s->evtq_cons++;
    smmu_wr(s, SMMU_EVTQ_CONS, s->evtq_cons);
    return 1;
}

/* ---------------------------------------------------------------- */
/* assignment: layer 1                                               */

static void pt_bdf(struct tinycvirt_a64_pt_assign *a,
                   const struct tinycplat_pci_dev *d)
{
    a->bus = d->bus; a->dev = d->dev; a->fn = d->fn;
    a->vendor = d->vendor; a->device = d->device;
}

int tinycvirt_a64_pt_bind(struct tinycvirt_a64_pt_assign *a,
                          struct tinycvirt_vm *vm,

                          const struct tinycplat_pci_dev *d,
                          const struct tinycvirt_a64_pt_options *opts)
{
    int i;
    if (!a || !vm || !d)
        return TINYCVIRT_E_INVAL;
    if (a->in_use)
        return TINYCVIRT_E_STATE;
    pt_zero(a, sizeof *a);
    a->vm = vm;
    pt_bdf(a, d);
    a->sid = opts && opts->sid
        ? opts->sid
        : ((uint32_t)d->bus << 8) | ((uint32_t)d->dev << 3) | d->fn;
    a->cfg_policy = opts && opts->cfg_policy
        ? opts->cfg_policy : TINYCVIRT_PT_CFG_MEDIATED;
    a->cfg_ipa_base = opts && opts->cfg_ipa_base
        ? opts->cfg_ipa_base : tinycplat_pci_state.ecam_base;
    a->bar_ipa = opts ? opts->bar_ipa : 0;
    a->pintid = -1;
    a->cmd_shadow = tinycplat_pci_command_read(d);
    for (i = 0; i < 6; i++) {
        a->bars[i].index = i;
        a->bars[i].pa = d->bar_base[i];
        a->bars[i].size = d->bar_size[i];
        a->bars[i].guest_raw = d->bar_raw[i];
        if (i + 1 < 6 && (d->bar_64_mask & (1u << i))) {
            a->bars[i].guest_raw |= (uint64_t)d->bar_raw[i + 1] << 32;
            a->bars[i + 1].size = 0;    /* upper half of the pair */
        }
        a->bars[i].scan_raw = a->bars[i].guest_raw;
    }
    /* record the MSI / MSI-X capability ranges as read-only to
     * the guest (interrupt programming stays hypervisor-side) */
    a->ncap_ro = 0;
    if (d->msi_cap && a->ncap_ro < TINYCVIRT_A64_PT_MAX_CAPS) {
        int is64 = 0, vec = 0, pvm = 0;
        if (tinycplat_pci_msi_info(d, &is64, &vec, &pvm) == 0) {
            a->cap_ro[a->ncap_ro].off = (uint8_t)d->msi_cap;
            a->cap_ro[a->ncap_ro].len =
                (uint8_t)(is64 ? (pvm ? 24 : 16) : (pvm ? 20 : 12));
            a->ncap_ro++;
        }
    }
    if (d->msix_cap && a->ncap_ro < TINYCVIRT_A64_PT_MAX_CAPS) {
        a->cap_ro[a->ncap_ro].off = (uint8_t)d->msix_cap;
        a->cap_ro[a->ncap_ro].len = 12;
        a->ncap_ro++;
    }
    a->in_use = 1;
    return TINYCVIRT_OK;
}

int tinycvirt_a64_pt_map_bars(struct tinycvirt_a64_pt_assign *a)
{
    int i, rc;
    uint64_t cursor;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    cursor = a->bar_ipa;
    for (i = 0; i < 6; i++) {
        struct tinycvirt_a64_pt_bar *b = &a->bars[i];
        uint64_t ipa;
        if (!b->size || !b->pa || b->mapped)
            continue;
        if (b->scan_raw & 1)
            continue;   /* I/O BAR: port space is not memory
                         * and gets no stage-2 window; access
                         * arrives through the caller's I/O
                         * window */
        
        ipa = cursor
            ? pt_align_up(cursor, b->size)
            : b->pa;
        /* map page by page: stage 2 is 4 KiB granular */
        {
            uint64_t off;
            uint64_t span = pt_align_up(b->size, 4096);
            for (off = 0; off < span; off += 4096) {
                rc = tinycvirt_vm_map(a->vm,
                                          (unsigned long)(ipa + off),
                                          (unsigned long)(b->pa + off),
                                          TINYCVIRT_S2_RW
                                          | TINYCVIRT_S2_DEVICE);

                if (rc != TINYCVIRT_OK)
                    return rc;
            }
        }
        b->ipa = ipa;
        b->mapped = 1;
        /* guest-visible BAR value: the guest address with the
         * BAR's own flag bits (memory type / prefetchable) */
        b->guest_raw = (b->guest_raw & 0xFull)
            | (ipa & ~0xFull)
            | ((uint64_t)(uint32_t)(ipa >> 32) << 32);
        if (cursor)
            cursor = ipa + pt_align_up(b->size, 4096);
    }
    return TINYCVIRT_OK;
}

int tinycvirt_a64_pt_unmap_bars(struct tinycvirt_a64_pt_assign *a)
{
    int i;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    for (i = 0; i < 6; i++) {
        struct tinycvirt_a64_pt_bar *b = &a->bars[i];
        uint64_t off, span;
        if (!b->mapped)
            continue;
        span = pt_align_up(b->size, 4096);
        for (off = 0; off < span; off += 4096)
            tinycvirt_vm_unmap(a->vm, (unsigned long)(b->ipa + off));

        b->mapped = 0;
    }
    return TINYCVIRT_OK;
}

int tinycvirt_a64_pt_dma_bind(struct tinycvirt_a64_pt_assign *a,
                              struct tinycvirt_a64_smmu *s)
{
    int rc;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    if (!s)
        return TINYCVIRT_PT_E_NOIOMMU;
    rc = tinycvirt_a64_smmu_stream_add(s, a->vm, a->sid);
    if (rc != TINYCVIRT_OK)
        return rc;
    a->smmu = s;
    a->dma_isolated = 1;
    return TINYCVIRT_OK;
}

int tinycvirt_a64_pt_dma_unbind(struct tinycvirt_a64_pt_assign *a)
{
    int rc = TINYCVIRT_OK;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    if (a->smmu) {
        rc = tinycvirt_a64_smmu_stream_remove(a->smmu, a->sid);
        a->smmu = 0;
        a->dma_isolated = 0;
    }
    return rc;
}

static void pt_dev_of(struct tinycvirt_a64_pt_assign *a,
                      struct tinycplat_pci_dev *d)
{
    pt_zero(d, sizeof *d);
    d->bus = a->bus; d->dev = a->dev; d->fn = a->fn;
}

int tinycvirt_a64_pt_enable(struct tinycvirt_a64_pt_assign *a)
{
    struct tinycplat_pci_dev d;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    pt_dev_of(a, &d);
    a->cmd_shadow |= TINYCPLAT_PCI_CMD_MEM | TINYCPLAT_PCI_CMD_BME;
    tinycplat_pci_command_write(&d, a->cmd_shadow);
    return TINYCVIRT_OK;
}

int tinycvirt_a64_pt_disable(struct tinycvirt_a64_pt_assign *a)
{
    struct tinycplat_pci_dev d;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    pt_dev_of(a, &d);
    a->cmd_shadow &= ~(uint16_t)(TINYCPLAT_PCI_CMD_MEM
                                 | TINYCPLAT_PCI_CMD_BME);
    tinycplat_pci_command_write(&d, a->cmd_shadow);
    return TINYCVIRT_OK;
}

/* ---------------------------------------------------------------- */
/* interrupt forwarding                                              */

/* GIC bases, snapshotted lazily from the platform state (the
 * virt layer applies the same lazy defaults in vm_create). */
static unsigned long pt_gicd, pt_gicc;

static void pt_gic_bases(void)
{
    if (pt_gicd)
        return;
    if (!tinycplat_state.ctrl_base)
        tinycplat_state.ctrl_base = 0x08000000ul;
    if (!tinycplat_state.ctrl_base2)
        tinycplat_state.ctrl_base2 = tinycplat_state.ctrl_base + 0x10000ul;
    pt_gicd = tinycplat_state.ctrl_base;
    pt_gicc = tinycplat_state.ctrl_base2;
}

#define GICD_CTLR       0x000
#define GICD_ISENABLER  0x100
#define GICD_ICENABLER  0x180
#define GICD_IPRIORITYR 0x400
#define GICD_ITARGETSR  0x800
#define GICC_CTLR       0x000
#define GICC_PMR        0x004
#define GICC_IAR        0x00C
#define GICC_EOIR       0x010
#define GICC_DIR        0x1000

static int pt_ack_stash = -1;

int tinycvirt_a64_pt_irq_route(struct tinycvirt_a64_pt_assign *a,
                               int pintid, int vintid)
{
    if (!a || !a->in_use || pintid < 32)
        return TINYCVIRT_E_INVAL;
    pt_gic_bases();
    a->pintid = pintid;
    a->vintid = vintid ? vintid : pintid;
    /* distributor: enable the line, target CPU 0, controller on */
    tinycplat_mmio_write32((unsigned long)
        (pt_gicd + GICD_ISENABLER + 4 * (pintid / 32)),
        1u << (pintid % 32));
    {
        volatile uint8_t *t = (volatile uint8_t *)(unsigned long)
            (pt_gicd + GICD_ITARGETSR + pintid);
        *t = 0x1;
    }
    tinycplat_mmio_write32((unsigned long)(pt_gicd + GICD_CTLR),
                           tinycplat_mmio_read32((unsigned long)
                                                 (pt_gicd + GICD_CTLR))
                           | 3u);
    /* physical CPU interface: group 1 on, priority mask open.
     * Deactivation of the physical interrupt is the
     * forwarder's own work (irq_forward writes EOIR + DIR
     * before injecting the software list register); nothing
     * here defers it to the guest. */
    tinycplat_mmio_write32((unsigned long)(pt_gicc + GICC_PMR), 0xFFu);
    tinycplat_mmio_write32((unsigned long)(pt_gicc + GICC_CTLR),
                           tinycplat_mmio_read32((unsigned long)
                                                 (pt_gicc + GICC_CTLR))
                           | 1u);
    return TINYCVIRT_OK;
}

int tinycvirt_a64_pt_irq_read_ack(void)
{
    uint32_t iar;
    if (pt_ack_stash >= 0)
        return pt_ack_stash;
    pt_gic_bases();
    iar = tinycplat_mmio_read32((unsigned long)(pt_gicc + GICC_IAR));
    pt_ack_stash = (int)(iar & 0x3FFu);
    if (pt_ack_stash == 1023)
        pt_ack_stash = -1;              /* spurious: nothing held */
    return pt_ack_stash;
}

int tinycvirt_a64_pt_irq_forward(struct tinycvirt_a64_pt_assign *a,
                                 struct tinycvirt_vcpu *vcpu,

                                 int pintid)
{
    unsigned long gich;
    uint32_t elrsr, nlrs, n, prio, lr;
    if (!a || !a->in_use || a->pintid < 0 || pintid != a->pintid)
        return 0;
    if (!vcpu || !vcpu->vm || !vcpu->vm->gich_base)
        return 0;
    if (a->irq_masked)
        return 2;   /* a forwarded copy is still in flight;
                     * the physical side was completed and the
                     * line masked when it was injected */
    pt_gic_bases();
    if (a->virt_enabled && !a->virt_enabled(a->virt_ctx,
                                            a->vintid)) {
        /* The guest has not enabled this virtual id in its
         * own distributor view: on hardware the distributor
         * gate would keep the event from the CPU interface
         * entirely, and presenting it anyway hands the guest
         * an interrupt it has no descriptor for yet - one it
         * acknowledges and never completes, leaving the list
         * register active and every lower-or-equal priority
         * virtual interrupt (its timer above all) permanently
         * unsignalled behind it.  Complete the physical
         * interrupt, mask the line and hold the event; the
         * per-exit upkeep releases the line once the guest
         * enables the id, and a level line that is still
         * asserted re-pends at once. */
        tinycplat_mmio_write32((unsigned long)(pt_gicc + GICC_EOIR),
                               (uint32_t)pintid);
        tinycplat_mmio_write32((unsigned long)(pt_gicc + GICC_DIR),
                               (uint32_t)pintid);
        if (pt_ack_stash == pintid)
            pt_ack_stash = -1;
        tinycplat_mmio_write32((unsigned long)
            (pt_gicd + GICD_ICENABLER + 4 * (pintid / 32)),
            1u << (pintid % 32));
        a->irq_held = 1;
        return 1;
    }

    /* complete the physical interrupt here (priority drop +
     * deactivate): delivery to the guest is a software list
     * register (see below), so no hardware link deactivates
     * it later.  A level line that is still asserted re-pends
     * at once; the in-flight scan below keeps that from
     * queueing a second virtual copy, and the device-level
     * deassert (the guest's handler acknowledging the device)
     * ends the cycle. */
    tinycplat_mmio_write32((unsigned long)(pt_gicc + GICC_EOIR),
                           (uint32_t)pintid);
    tinycplat_mmio_write32((unsigned long)(pt_gicc + GICC_DIR),
                           (uint32_t)pintid);
    if (pt_ack_stash == pintid)
        pt_ack_stash = -1;
    gich = vcpu->vm->gich_base;
    tinycplat_mmio_write32(gich + TINYCVIRT_A64_GICH_VMCR,
                           0xFFu << 24 | (1u << 2) | (1u << 1));
    tinycplat_mmio_write32(gich + TINYCVIRT_A64_GICH_HCR,
                           tinycplat_mmio_read32(gich
                                                 + TINYCVIRT_A64_GICH_HCR)
                           | 1u);
    if (a->virt_prio) {
        /* the presented copy carries the priority the guest
         * programmed for the virtual id in its own
         * distributor view - the only priority plan the
         * guest's software can reason about */
        prio = a->virt_prio(a->virt_ctx, a->vintid) & 0xFFu;
    } else {
        prio = tinycplat_mmio_read32((unsigned long)
                                     (pt_gicd + GICD_IPRIORITYR
                                      + 4 * (pintid / 4)))
            >> (8 * (pintid % 4)) & 0xFFu;
        if (!prio)
            prio = 0x80;
    }

    nlrs = (tinycplat_mmio_read32(gich + TINYCVIRT_A64_GICH_VTR)
            & 0x3F) + 1;
    /* a copy of this virtual id already in flight (pending
     * or active in some list register) is not duplicated */
    for (n = 0; n < nlrs && n < 32; n++) {
        uint32_t v = tinycplat_mmio_read32(gich
                                           + TINYCVIRT_A64_GICH_LR0
                                           + 4 * n);
        if (((v >> 28) & 3) != 0 && (v & 0x3FF) == (uint32_t)a->vintid)
            return 2;
    }
    elrsr = tinycplat_mmio_read32(gich + TINYCVIRT_A64_GICH_ELRSR0);
    for (n = 0; n < nlrs && n < 32; n++) {
        if ((elrsr >> n) & 1) {
            lr = (uint32_t)(a->vintid & 0x3FF)
                | (((prio >> 3) & 0x1F) << 23)
                | (1u << 28)            /* state: pending */
                | (1u << 30);           /* group 1; software LR:
                 * the hardware-linked form (HW bit + physical
                 * id) is not delivered by this GIC model - the
                 * pending state lands under the physical id in
                 * the virtual distributor and never signals the
                 * guest, so the link is not used. */
            tinycplat_mmio_write32(gich + TINYCVIRT_A64_GICH_LR0 + 4 * n,
                                   lr);
            a->irq_forwards++;
            /* mask the physical line while the copy is in
             * flight: a level line that is still asserted
             * otherwise re-pends on every resume and the exit
             * storm starves the guest of the cycles it needs
             * to take the virtual interrupt at all.  The exit
             * handler unmasks once the copy is consumed. */
            tinycplat_mmio_write32((unsigned long)
                (pt_gicd + GICD_ICENABLER + 4 * (pintid / 32)),
                1u << (pintid % 32));
            a->irq_masked = 1;
            return 1;
        }
    }
    return 0;   /* no list register free: the physical side is
                 * complete; a still-asserted line re-pends and
                 * a later exit retries the injection */
}

void tinycvirt_a64_pt_irq_drop(int pintid)
{
    pt_gic_bases();
    tinycplat_mmio_write32((unsigned long)(pt_gicc + GICC_EOIR),
                           (uint32_t)pintid);
    tinycplat_mmio_write32((unsigned long)(pt_gicc + GICC_DIR),
                           (uint32_t)pintid);
    if (pt_ack_stash == pintid)
        pt_ack_stash = -1;
}

/* ---------------------------------------------------------------- */
/* config mediation                                                  */

struct pt_mmio {
    uint64_t ipa;
    unsigned size;      /* access size in bytes */
    unsigned srt;       /* guest register index */
    int is_write;
    int sign_extend;
    uint64_t wdata;     /* store data (low size bytes) */
};

static int pt_mmio_decode(struct tinycvirt_vcpu *vcpu,
                          struct tinycvirt_exit *ex,

                          struct pt_mmio *m)
{
    uint64_t esr = ex->esr;
    if (!((esr >> 24) & 1))             /* ISV: decodable access */
        return TINYCVIRT_E_INVAL;
    m->ipa = ((ex->hpfar & 0xFFFFFFFFF0ull) << 8) | (ex->far & 0xFFFull);
    m->size = 1u << ((esr >> 22) & 3);
    m->srt = (unsigned)((esr >> 16) & 0x1F);
    m->is_write = (int)((esr >> 6) & 1);
    m->sign_extend = (int)((esr >> 21) & 1);
    m->wdata = m->srt < 31 ? vcpu->regs.x[m->srt] : 0;
    return TINYCVIRT_OK;
}

static void pt_mmio_read_done(struct tinycvirt_vcpu *vcpu,

                              struct pt_mmio *m, uint64_t v)
{
    if (m->sign_extend && m->size < 8) {
        unsigned sh = 64 - 8 * m->size;
        v = (uint64_t)((int64_t)(v << sh) >> sh);
    }
    if (m->srt < 31)
        vcpu->regs.x[m->srt] = v;
    vcpu->regs.pc += 4;
}

/* A BAR is not plain storage: only the address bits at or
 * above the BAR's size boundary are writable, and the low
 * attribute bits (memory type / prefetchable, or the I/O
 * indicator) are fixed by the device.  Guest writes - the
 * all-ones sizing probe above all - are shaped by those
 * rules, so a read-back reports the sizing mask exactly as
 * the hardware would.  The attribute bits are taken from the
 * device's own BAR value, never from a guest write. */
static uint64_t pt_bar_normalize(struct tinycvirt_a64_pt_assign *a,
                                 int i, uint64_t raw)
{
    struct tinycvirt_a64_pt_bar *b = &a->bars[i];
    uint64_t lowmask, attrs;
    if (!b->size)
        return raw;
    if (b->scan_raw & 1) {              /* I/O BAR */
        lowmask = 0x3ull;
        attrs = b->scan_raw & 0x3ull;
    } else {                            /* memory BAR */
        lowmask = 0xFull;
        attrs = b->scan_raw & 0xFull;
    }
    return (raw & ~(b->size - 1) & ~lowmask) | attrs;
}

/* one aligned config dword as the guest may see it */
static uint32_t pt_cfg_guest_word(struct tinycvirt_a64_pt_assign *a,
                                  unsigned off)
{
    struct tinycplat_pci_dev d;
    pt_dev_of(a, &d);
    int i;
    if (off >= 0x10 && off < 0x28) {
        int bar = (int)((off - 0x10) / 4);
        /* value of this dword within its BAR (pair-aware) */
        for (i = 0; i < 6; i++) {
            if (a->bars[i].size && bar == i)
                return (uint32_t)pt_bar_normalize(a, i,
                                                  a->bars[i].guest_raw);
            if (a->bars[i].size && bar == i + 1
                && (a->bars[i].guest_raw >> 32))
                return (uint32_t)(pt_bar_normalize(a, i,
                                      a->bars[i].guest_raw) >> 32);
        }
        return tinycplat_pci_cfg_read32(d.bus, d.dev, d.fn, off);
    }
    if (off == 0x04) {
        uint32_t st = tinycplat_pci_cfg_read32(d.bus, d.dev, d.fn, 0x04);
        return (st & 0xFFFF0000u) | a->cmd_shadow;
    }
    return tinycplat_pci_cfg_read32(d.bus, d.dev, d.fn, off);
}

static int pt_cfg_bar_remap(struct tinycvirt_a64_pt_assign *a,
                            struct tinycvirt_a64_pt_bar *b)
{
    uint64_t mask, new_ipa, off, span;
    int rc;
    if (!b->mapped)
        return TINYCVIRT_OK;
    mask = ~(b->size - 1);
    new_ipa = b->guest_raw & mask & 0xFFFFFFFFFFFFFFull;
    if (new_ipa == b->ipa)
        return TINYCVIRT_OK;
    span = pt_align_up(b->size, 4096);
    for (off = 0; off < span; off += 4096)
        tinycvirt_vm_unmap(a->vm, (unsigned long)(b->ipa + off));
    for (off = 0; off < span; off += 4096) {
        rc = tinycvirt_vm_map(a->vm, (unsigned long)(new_ipa + off),
                                  (unsigned long)(b->pa + off),
                                  TINYCVIRT_S2_RW
                                  | TINYCVIRT_S2_DEVICE);

        if (rc != TINYCVIRT_OK)
            return rc;
    }
    b->ipa = new_ipa;
    return TINYCVIRT_OK;
}

/* apply a guest config write of `size` bytes at `off`;
 * returns 1 when the write was fully absorbed by the filters */
static int pt_cfg_write(struct tinycvirt_a64_pt_assign *a, unsigned off,
                        uint64_t v, unsigned size)
{
    struct tinycplat_pci_dev d;
    pt_dev_of(a, &d);
    unsigned i;
    int bar_field = off >= 0x10 && off + size <= 0x28 && off < 0x28;
    int cap_ro_hit = 0;
    for (i = 0; i < (unsigned)a->ncap_ro; i++) {
        unsigned co = a->cap_ro[i].off, cl = a->cap_ro[i].len;
        if (off + size > co && off < co + cl)
            cap_ro_hit = 1;
    }
    if (cap_ro_hit)
        return 1;                       /* swallowed */
    if (bar_field) {
        /* update the shadow BAR value(s), then follow with the
         * stage-2 window */
        unsigned byte;
        for (byte = 0; byte < size; byte++) {
            unsigned o = off + byte;
            int bar = (int)((o - 0x10) / 4);
            int dword_hi = 0;
            int bi;
            struct tinycvirt_a64_pt_bar *b = 0;
            for (bi = 0; bi < 6; bi++) {
                if (a->bars[bi].size && bar == bi) {
                    b = &a->bars[bi]; dword_hi = 0; break;
                }
                if (a->bars[bi].size && bar == bi + 1
                    && (a->bars[bi].guest_raw >> 32)) {
                    b = &a->bars[bi]; dword_hi = 1; break;
                }
            }
            if (!b)
                continue;
            {
                unsigned shift = (dword_hi ? 32 : 0)
                    + 8 * ((o - 0x10) % 4);
                uint64_t bv = (v >> (8 * byte)) & 0xFFu;
                b->guest_raw = (b->guest_raw & ~(0xFFull << shift))
                    | (bv << shift);
            }
        }
        for (i = 0; i < 6; i++)
            if (a->bars[i].size)
                a->bars[i].guest_raw = pt_bar_normalize(
                    a, i, a->bars[i].guest_raw);
        for (i = 0; i < 6; i++)
            if (a->bars[i].size && a->bars[i].mapped)
                pt_cfg_bar_remap(a, &a->bars[i]);
        return 1;
    }
    if (off < 0x06 && off + size > 0x04) {
        /* the write touches the command register (0x04..0x05):
         * the shadow takes the IO/MEM/BME + INTx-disable bits
         * and is written through.  Any status-half bytes
         * (0x06..) are RW1C and pass through byte-wise. */
        unsigned byte;
        int did_cmd = 0;
        for (byte = 0; byte < size; byte++) {
            unsigned o = off + byte;
            if (o == 0x04 || o == 0x05) {
                unsigned sh = 8 * (o - 0x04);
                uint16_t bits = (uint16_t)(((v >> (8 * byte)) & 0xFFu)
                                           << sh);
                uint16_t m = (uint16_t)(0x0407u & (0xFFu << sh));
                a->cmd_shadow = (uint16_t)((a->cmd_shadow & ~m)
                                           | (bits & m));
                did_cmd = 1;
            }
        }
        if (did_cmd)
            tinycplat_pci_command_write(&d, a->cmd_shadow);
        for (byte = 0; byte < size; byte++) {
            unsigned o = off + byte;
            if (o >= 0x06)
                tinycplat_pci_cfg_write8(d.bus, d.dev, d.fn, o,
                                         (uint8_t)(v >> (8 * byte)));
        }
        return 1;
    }
    /* passthrough at the access granularity */
    if (size == 4 && !(off & 3))
        tinycplat_pci_cfg_write32(d.bus, d.dev, d.fn, off, (uint32_t)v);
    else if (size == 2 && !(off & 1))
        tinycplat_pci_cfg_write16(d.bus, d.dev, d.fn, off, (uint16_t)v);
    else if (size == 1)
        tinycplat_pci_cfg_write8(d.bus, d.dev, d.fn, off, (uint8_t)v);
    else {
        unsigned byte;
        for (byte = 0; byte < size; byte++)
            tinycplat_pci_cfg_write8(d.bus, d.dev, d.fn, off + byte,
                                     (uint8_t)(v >> (8 * byte)));
    }
    return 1;
}

int tinycvirt_a64_pt_cfg_exit_handle(struct tinycvirt_a64_pt_assign *a,
                                     struct tinycvirt_vcpu *vcpu,
                                     struct tinycvirt_exit *ex)

{
    struct pt_mmio m;
    uint64_t rel;
    unsigned bus, dev, fn, off;
    if (!a || !a->in_use || !vcpu || !ex)
        return 0;
    if (ex->reason != TINYCVIRT_EXIT_MMIO)
        return 0;
    if (pt_mmio_decode(vcpu, ex, &m) != TINYCVIRT_OK)
        return 0;
    if (m.ipa < a->cfg_ipa_base)
        return 0;
    rel = m.ipa - a->cfg_ipa_base;
    if (rel >= (1ull << 28))
        return 0;
    bus = (unsigned)(rel >> 20) & 0xFF;
    dev = (unsigned)(rel >> 15) & 0x1F;
    fn = (unsigned)(rel >> 12) & 0x7;
    off = (unsigned)(rel & 0xFFF);
    if (bus != a->bus || dev != a->dev || fn != a->fn)
        return 0;
    if (a->cfg_policy == TINYCVIRT_PT_CFG_DIRECT)
        return 0;   /* direct: config is mapped, exits mean the
                     * mapping is gone - not mediation's call */
    if (m.is_write) {
        pt_cfg_write(a, off, m.wdata, m.size);
        vcpu->regs.pc += 4;
    } else {
        uint64_t v = 0;
        unsigned byte;
        for (byte = 0; byte < m.size; byte++) {
            unsigned o = off + byte;
            uint32_t w = pt_cfg_guest_word(a, o & ~3u);
            v |= (uint64_t)((w >> (8 * (o & 3))) & 0xFFu) << (8 * byte);
        }
        pt_mmio_read_done(vcpu, &m, v);
    }
    return 1;
}

int tinycvirt_a64_pt_cfg_absent_handle(struct tinycvirt_vcpu *vcpu,
                                       struct tinycvirt_exit *ex,

                                       uint64_t cfg_ipa_base)
{
    struct pt_mmio m;
    if (!vcpu || !ex || ex->reason != TINYCVIRT_EXIT_MMIO)
        return 0;
    if (pt_mmio_decode(vcpu, ex, &m) != TINYCVIRT_OK)
        return 0;
    if (m.ipa < cfg_ipa_base || m.ipa - cfg_ipa_base >= (1ull << 28))
        return 0;
    if (!m.is_write) {
        uint64_t v = m.size == 8 ? ~0ull : ((1ull << (8 * m.size)) - 1);
        pt_mmio_read_done(vcpu, &m, v);
    } else {
        vcpu->regs.pc += 4;
    }
    return 1;
}

int tinycvirt_a64_pt_cfg_direct_map(struct tinycvirt_a64_pt_assign *a)
{
    uint64_t off;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    off = ((uint64_t)a->bus << 20) | ((uint64_t)a->dev << 15)
        | ((uint64_t)a->fn << 12);
    return tinycvirt_vm_map(a->vm,
                                (unsigned long)(a->cfg_ipa_base + off),
                                (unsigned long)(tinycplat_pci_state.ecam_base
                                                + off),
                                TINYCVIRT_S2_RW
                                | TINYCVIRT_S2_DEVICE);

}

/* ---------------------------------------------------------------- */
/* assignment: layer 2                                               */

int tinycvirt_a64_pt_assign_device(struct tinycvirt_a64_pt_assign *a,
                                   struct tinycvirt_vm *vm,

                                   struct tinycvirt_a64_smmu *smmu,
                                   const struct tinycplat_pci_dev *d,
                                   const struct tinycvirt_a64_pt_options *opts)
{
    int rc;
    int dma_mode = opts ? opts->dma_mode : TINYCVIRT_PT_DMA_REQUIRE;
    if (dma_mode == TINYCVIRT_PT_DMA_REQUIRE && !smmu)
        return TINYCVIRT_PT_E_NOIOMMU;
    rc = tinycvirt_a64_pt_bind(a, vm, d, opts);
    if (rc != TINYCVIRT_OK)
        return rc;
    if (smmu) {
        rc = tinycvirt_a64_pt_dma_bind(a, smmu);
        if (rc != TINYCVIRT_OK)
            goto fail;
    }
    rc = tinycvirt_a64_pt_map_bars(a);
    if (rc != TINYCVIRT_OK)
        goto fail;
    if (a->cfg_policy == TINYCVIRT_PT_CFG_DIRECT) {
        rc = tinycvirt_a64_pt_cfg_direct_map(a);
        if (rc != TINYCVIRT_OK)
            goto fail;
    }
    if (opts && opts->pintid >= 0) {
        rc = tinycvirt_a64_pt_irq_route(a, opts->pintid, opts->vintid);
        if (rc != TINYCVIRT_OK)
            goto fail;
    }
    rc = tinycvirt_a64_pt_enable(a);
    if (rc != TINYCVIRT_OK)
        goto fail;
    return TINYCVIRT_OK;
fail:
    tinycvirt_a64_pt_release_device(a);
    return rc;
}

int tinycvirt_a64_pt_assign_by_id(struct tinycvirt_a64_pt_assign *a,
                                  struct tinycvirt_vm *vm,

                                  struct tinycvirt_a64_smmu *smmu,
                                  uint16_t vendor, uint16_t device,
                                  const struct tinycvirt_a64_pt_options *opts)
{
    struct tinycplat_pci_dev *d = tinycplat_pci_find(vendor, device, 0);
    if (!d)
        return TINYCVIRT_E_NODEV;
    return tinycvirt_a64_pt_assign_device(a, vm, smmu, d, opts);
}

int tinycvirt_a64_pt_release_device(struct tinycvirt_a64_pt_assign *a)
{
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    tinycvirt_a64_pt_disable(a);
    if (a->cfg_policy == TINYCVIRT_PT_CFG_DIRECT) {
        uint64_t off = ((uint64_t)a->bus << 20)
            | ((uint64_t)a->dev << 15) | ((uint64_t)a->fn << 12);
        tinycvirt_vm_unmap(a->vm,

                               (unsigned long)(a->cfg_ipa_base + off));
    }
    tinycvirt_a64_pt_unmap_bars(a);
    tinycvirt_a64_pt_dma_unbind(a);
    a->in_use = 0;
    return TINYCVIRT_OK;
}

/* While a forwarded copy is in flight the physical line is
 * masked (see irq_forward).  Once no list register holds the
 * virtual id any more the guest has consumed it: unmask, so
 * the next assertion of the line exits and forwards again.
 * Checked on every exit for this assignment, whatever its
 * reason - the consumption itself produces no exit. */
static void pt_irq_unmask_if_consumed(struct tinycvirt_a64_pt_assign *a,
                                      struct tinycvirt_vcpu *vcpu)
{
    unsigned long gich;
    uint32_t nlrs, n;
    if (a->irq_held) {
        /* an event held for want of the guest's enable:
         * release the line once the guest has enabled the
         * virtual id in its distributor view.  A level line
         * still asserted re-pends as soon as it is unmasked
         * and forwards through the normal path. */
        if (a->virt_enabled
            && a->virt_enabled(a->virt_ctx, a->vintid)) {
            pt_gic_bases();
            tinycplat_mmio_write32((unsigned long)
                (pt_gicd + GICD_ISENABLER + 4 * (a->pintid / 32)),
                1u << (a->pintid % 32));
            a->irq_held = 0;
        }
        return;
    }

    if (!a->irq_masked || !vcpu || !vcpu->vm || !vcpu->vm->gich_base)
        return;
    gich = vcpu->vm->gich_base;
    nlrs = (tinycplat_mmio_read32(gich + TINYCVIRT_A64_GICH_VTR)
            & 0x3F) + 1;
    for (n = 0; n < nlrs && n < 32; n++) {
        uint32_t v = tinycplat_mmio_read32(gich
                                           + TINYCVIRT_A64_GICH_LR0
                                           + 4 * n);
        if (((v >> 28) & 3) != 0 && (v & 0x3FF) == (uint32_t)a->vintid)
            return;                     /* still in flight */
    }
    pt_gic_bases();
    tinycplat_mmio_write32((unsigned long)
        (pt_gicd + GICD_ISENABLER + 4 * (a->pintid / 32)),
        1u << (a->pintid % 32));
    a->irq_masked = 0;
}

int tinycvirt_a64_pt_handle_exit(struct tinycvirt_a64_pt_assign *a,
                                 struct tinycvirt_vcpu *vcpu,
                                 struct tinycvirt_exit *ex)

{
    if (!a || !vcpu || !ex)
        return 0;
    pt_irq_unmask_if_consumed(a, vcpu);
    if (ex->reason == TINYCVIRT_EXIT_INTERRUPT) {
        int id = tinycvirt_a64_pt_irq_read_ack();
        if (id < 0)
            return 0;
        return tinycvirt_a64_pt_irq_forward(a, vcpu, id);
    }
    if (ex->reason == TINYCVIRT_EXIT_MMIO)
        return tinycvirt_a64_pt_cfg_exit_handle(a, vcpu, ex);
    return 0;
}

#endif /* TINYCPLAT_ARCH_AARCH64 */
