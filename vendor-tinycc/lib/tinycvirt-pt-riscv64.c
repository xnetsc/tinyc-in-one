/* tinycvirt-pt-riscv64.c - riscv64 device passthrough shape.
 *
 * The G-stage BAR mapping below is real and uses the virt
 * layer's public map/unmap.  The rest of the mechanism is
 * named, not faked: the RISC-V IOMMU is not implemented in
 * this build (and the qemu virt machine in use has no IOMMU
 * device at all), so dma_bind reports TINYCVIRT_PT_E_NOIOMMU
 * unless the assignment was opened with the explicit
 * unisolated mode, and interrupt forwarding reports
 * TINYCVIRT_PT_E_UNSUPPORTED (the virt platform's PLIC has no
 * MSI/IMSIC path to forward into a guest here).  See
 * tinycvirt-pt.h for the contract and the positioning.
 */
#include "tinycvirt-pt.h"

#if defined(TINYCPLAT_ARCH_RISCV64)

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

int tinycvirt_rv_pt_bind(struct tinycvirt_rv_pt_assign *a,
                         struct tinycvirt_vm *vm,

                         const struct tinycplat_pci_dev *d,
                         const struct tinycvirt_rv_pt_options *opts)
{
    int i;
    if (!a || !vm || !d)
        return TINYCVIRT_E_INVAL;
    if (a->in_use)
        return TINYCVIRT_E_STATE;
    pt_zero(a, sizeof *a);
    a->vm = vm;
    a->bus = d->bus; a->dev = d->dev; a->fn = d->fn;
    a->vendor = d->vendor; a->device = d->device;
    a->cfg_policy = opts && opts->cfg_policy
        ? opts->cfg_policy : TINYCVIRT_PT_CFG_MEDIATED;
    a->bar_ipa = opts ? opts->bar_ipa : 0;
    a->pintid = -1;
    for (i = 0; i < 6; i++) {
        a->bars[i].index = i;
        a->bars[i].pa = d->bar_base[i];
        a->bars[i].size = d->bar_size[i];
        a->bars[i].guest_raw = d->bar_raw[i];
        if (i + 1 < 6 && (d->bar_64_mask & (1u << i))) {
            a->bars[i].guest_raw |= (uint64_t)d->bar_raw[i + 1] << 32;
            a->bars[i + 1].size = 0;
        }
    }
    a->in_use = 1;
    return TINYCVIRT_OK;
}

int tinycvirt_rv_pt_map_bars(struct tinycvirt_rv_pt_assign *a)
{
    int i, rc;
    uint64_t cursor;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    cursor = a->bar_ipa;
    for (i = 0; i < 6; i++) {
        struct tinycvirt_rv_pt_bar *b = &a->bars[i];
        uint64_t ipa, off, span;
        if (!b->size || !b->pa || b->mapped)
            continue;
        ipa = cursor ? pt_align_up(cursor, b->size) : b->pa;
        span = pt_align_up(b->size, 4096);
        for (off = 0; off < span; off += 4096) {
            rc = tinycvirt_vm_map(a->vm, (unsigned long)(ipa + off),
                                     (unsigned long)(b->pa + off),
                                     TINYCVIRT_S2_RW);

            if (rc != TINYCVIRT_OK)
                return rc;
        }
        b->ipa = ipa;
        b->mapped = 1;
        b->guest_raw = (b->guest_raw & 0xFull)
            | (ipa & ~0xFull)
            | ((uint64_t)(uint32_t)(ipa >> 32) << 32);
        if (cursor)
            cursor = ipa + span;
    }
    return TINYCVIRT_OK;
}

int tinycvirt_rv_pt_unmap_bars(struct tinycvirt_rv_pt_assign *a)
{
    int i;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    for (i = 0; i < 6; i++) {
        struct tinycvirt_rv_pt_bar *b = &a->bars[i];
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

int tinycvirt_rv_pt_dma_bind(struct tinycvirt_rv_pt_assign *a)
{
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    /* no RISC-V IOMMU in this build: isolation cannot be
     * provided */
    return TINYCVIRT_PT_E_NOIOMMU;
}

static void pt_dev_of(struct tinycvirt_rv_pt_assign *a,
                      struct tinycplat_pci_dev *d)
{
    pt_zero(d, sizeof *d);
    d->bus = a->bus; d->dev = a->dev; d->fn = a->fn;
}

int tinycvirt_rv_pt_enable(struct tinycvirt_rv_pt_assign *a)
{
    struct tinycplat_pci_dev d;
    uint16_t cmd;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    pt_dev_of(a, &d);
    cmd = tinycplat_pci_command_read(&d);
    cmd |= TINYCPLAT_PCI_CMD_MEM | TINYCPLAT_PCI_CMD_BME;
    tinycplat_pci_command_write(&d, cmd);
    return TINYCVIRT_OK;
}

int tinycvirt_rv_pt_disable(struct tinycvirt_rv_pt_assign *a)
{
    struct tinycplat_pci_dev d;
    uint16_t cmd;
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    pt_dev_of(a, &d);
    cmd = tinycplat_pci_command_read(&d);
    cmd &= (uint16_t)~(TINYCPLAT_PCI_CMD_MEM | TINYCPLAT_PCI_CMD_BME);
    tinycplat_pci_command_write(&d, cmd);
    return TINYCVIRT_OK;
}

int tinycvirt_rv_pt_irq_route(struct tinycvirt_rv_pt_assign *a,
                              int pintid, int vintid)
{
    (void)a; (void)pintid; (void)vintid;
    /* named in tinycvirt-pt.h: no forwarding path into a
     * guest on the PLIC platform in this build */
    return TINYCVIRT_PT_E_UNSUPPORTED;
}

int tinycvirt_rv_pt_assign_device(struct tinycvirt_rv_pt_assign *a,
                                  struct tinycvirt_vm *vm,

                                  const struct tinycplat_pci_dev *d,
                                  const struct tinycvirt_rv_pt_options *opts)
{
    int rc;
    int dma_mode = opts ? opts->dma_mode : TINYCVIRT_PT_DMA_REQUIRE;
    if (dma_mode == TINYCVIRT_PT_DMA_REQUIRE)
        return TINYCVIRT_PT_E_NOIOMMU;
    rc = tinycvirt_rv_pt_bind(a, vm, d, opts);
    if (rc != TINYCVIRT_OK)
        return rc;
    rc = tinycvirt_rv_pt_map_bars(a);
    if (rc != TINYCVIRT_OK) {
        tinycvirt_rv_pt_release_device(a);
        return rc;
    }
    if (opts && opts->pintid >= 0) {
        rc = tinycvirt_rv_pt_irq_route(a, opts->pintid, opts->vintid);
        if (rc != TINYCVIRT_OK) {
            tinycvirt_rv_pt_release_device(a);
            return rc;
        }
    }
    return tinycvirt_rv_pt_enable(a);
}

int tinycvirt_rv_pt_release_device(struct tinycvirt_rv_pt_assign *a)
{
    if (!a || !a->in_use)
        return TINYCVIRT_E_STATE;
    tinycvirt_rv_pt_disable(a);
    tinycvirt_rv_pt_unmap_bars(a);
    a->in_use = 0;
    return TINYCVIRT_OK;
}

#endif /* TINYCPLAT_ARCH_RISCV64 */
