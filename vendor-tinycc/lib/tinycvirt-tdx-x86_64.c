/* tinycvirt-tdx-x86_64.c - the Intel TDX face declared in
 * tinycvirt-tdx.h.  See that header for where the control
 * plane lives and why.  Layer 1 assembles each SEAMCALL's
 * operands and issues it through the TD's transport (or the
 * global one); layer 2 is a fixed sequence of layer-1 calls.
 * Nothing here touches the instruction except through the
 * transport, and the gates (module probe, TD creation) are
 * what stand in front of the hardware transport. */
#include "tinycvirt-tdx.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


static void memzero(void *p, size_t n)
{
    uint8_t *b = (uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++)
        b[i] = 0;
}

static uint64_t pa_of(const void *p)
{
    return (uint64_t)(unsigned long)p;
}

/* ---------------------------------------------------------- */
/* Transport plumbing                                          */
/* ---------------------------------------------------------- */

static tinycvirt_tdx_seamcall_fn tdx_transport;
static void *tdx_transport_ctx;

void tinycvirt_tdx_seamcall_register(tinycvirt_tdx_seamcall_fn fn,
                                     void *ctx)
{
    tdx_transport = fn;
    tdx_transport_ctx = ctx;
}

int tinycvirt_tdx_seamcall(uint32_t leaf, struct tinycvirt_tdx_args *args,
                           uint64_t *status)
{
    if (tdx_transport)
        return tdx_transport(tdx_transport_ctx, leaf, args, status);
    return tinycvirt_tdx_seamcall_hw(leaf, args, status);
}

void tinycvirt_tdx_td_set_transport(struct tinycvirt_tdx_td *td,
                                    tinycvirt_tdx_seamcall_fn fn,
                                    void *ctx)
{
    td->transport = fn;
    td->transport_ctx = ctx;
}

void tinycvirt_tdx_set_handler(struct tinycvirt_tdx_td *td,
                               tinycvirt_tdx_exit_fn cb, void *ctx)
{
    td->handler.cb = cb;
    td->handler.ctx = ctx;
}

void tinycvirt_tdx_backend_register(struct tinycvirt_tdx_td *td,
                                    tinycvirt_tdx_exit_fn cb, void *ctx)
{
    td->backend.cb = cb;
    td->backend.ctx = ctx;
}

/* ---------------------------------------------------------- */
/* The gate and the status mapping                             */
/* ---------------------------------------------------------- */

/* The standing gate in front of every hardware-reaching
 * entry point: right vendor, then presence.  Presence is
 * the CPUID enumeration, or a registered transport: a
 * transport registration is the platform layer's own
 * declaration that a SEAMCALL path exists (it is how the
 * command stream is exercised where no module is loaded),
 * and the gate accepts the declaration in place of the
 * enumeration, exactly as the SEV face accepts a registered
 * PSP transport in place of the SNP capability bit.  The
 * vendor check is not replaced - it stands in front of
 * both.  A refusal here means nothing was issued. */
static int tdx_gate(void)
{
    struct tinycvirt_plat_info info;

    tinycvirt_plat_query(&info);
    if (info.vendor != TINYCVIRT_VENDOR_INTEL)
        return TINYCVIRT_E_VENDOR;
    if (!(info.caps & TINYCVIRT_CAP_TDX) && !tdx_transport)
        return TINYCVIRT_E_NODEV;
    return 0;
}

static int tdx_map_status(uint64_t st)
{
    if (st == 0)
        return 0;
    if (st == TINYCVIRT_TDX_STATUS_VMFAILINVALID)
        return TINYCVIRT_E_NODEV;
    return TINYCVIRT_E_IO;
}

/* Issue one leaf through a TD's transport (or the global
 * one when the TD has none), record the raw status, map it. */
static int tdx_td_call(struct tinycvirt_tdx_td *td, uint32_t leaf,
                       struct tinycvirt_tdx_args *args)
{
    uint64_t st = 0;
    int rc;

    if (td->transport)
        rc = td->transport(td->transport_ctx, leaf, args, &st);
    else
        rc = tinycvirt_tdx_seamcall(leaf, args, &st);
    td->last_status = st;
    if (rc)
        return rc;
    return tdx_map_status(st);
}

/* Issue one leaf with no TD behind it (the SYS family):
 * gated first, then the global transport. */
static int tdx_sys_call(uint32_t leaf, struct tinycvirt_tdx_args *args,
                        uint64_t *status_out)
{
    uint64_t st = 0;
    int rc = tdx_gate();

    if (rc)
        return rc;
    rc = tinycvirt_tdx_seamcall(leaf, args, &st);
    if (status_out)
        *status_out = st;
    if (rc)
        return rc;
    return tdx_map_status(st);
}

static void args_zero(struct tinycvirt_tdx_args *a)
{
    memzero(a, sizeof *a);
}

/* ---------------------------------------------------------- */
/* Layer 1: system leaves                                      */
/* ---------------------------------------------------------- */

int tinycvirt_tdx_module_probe(struct tinycvirt_tdx_sys_info *info_buf,
                               struct tinycvirt_tdx_cmr *cmr_buf,
                               uint64_t *raw_status)
{
    struct tinycvirt_tdx_args a;
    uint64_t st = 0;
    int rc;

    if (raw_status)
        *raw_status = 0;
    rc = tdx_gate();
    if (rc)
        return rc;
    args_zero(&a);
    a.rcx = pa_of(info_buf);
    a.rdx = TINYCVIRT_TDX_SYS_INFO_SIZE;
    a.r8 = pa_of(cmr_buf);
    a.r9 = TINYCVIRT_TDX_MAX_CMRS;
    rc = tinycvirt_tdx_seamcall(TINYCVIRT_TDH_SYS_INFO, &a, &st);
    if (raw_status)
        *raw_status = st;
    if (rc)
        return rc;
    return tdx_map_status(st);
}

int tinycvirt_tdx_sys_init(uint64_t version)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = version;
    return tdx_sys_call(TINYCVIRT_TDH_SYS_INIT, &a, 0);
}

int tinycvirt_tdx_sys_lp_init(void)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    return tdx_sys_call(TINYCVIRT_TDH_SYS_LP_INIT, &a, 0);
}

int tinycvirt_tdx_sys_lp_shutdown(void)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    return tdx_sys_call(TINYCVIRT_TDH_SYS_LP_SHUTDOWN, &a, 0);
}

int tinycvirt_tdx_sys_key_config(uint64_t rcx_operand)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = rcx_operand;
    return tdx_sys_call(TINYCVIRT_TDH_SYS_KEY_CONFIG, &a, 0);
}

int tinycvirt_tdx_sys_config(uint64_t tdmr_info_pa, uint32_t num_tdmrs,
                             uint64_t options)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = tdmr_info_pa;
    a.rdx = num_tdmrs;
    a.r8 = options;
    return tdx_sys_call(TINYCVIRT_TDH_SYS_CONFIG, &a, 0);
}

int tinycvirt_tdx_sys_tdmr_init(uint64_t tdmr_entry_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = tdmr_entry_pa;
    return tdx_sys_call(TINYCVIRT_TDH_SYS_TDMR_INIT, &a, 0);
}

int tinycvirt_tdx_sys_rd(uint64_t field, uint64_t *value)
{
    struct tinycvirt_tdx_args a;
    int rc;
    args_zero(&a);
    a.rcx = field;
    rc = tdx_sys_call(TINYCVIRT_TDH_SYS_RD, &a, 0);
    if (rc)
        return rc;
    if (value)
        *value = a.rdx;
    return 0;
}

int tinycvirt_tdx_sys_rdall(uint64_t buffer_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = buffer_pa;
    return tdx_sys_call(TINYCVIRT_TDH_SYS_RDALL, &a, 0);
}

int tinycvirt_tdx_sys_shutdown(uint64_t rcx_operand)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = rcx_operand;
    return tdx_sys_call(TINYCVIRT_TDH_SYS_SHUTDOWN, &a, 0);
}

int tinycvirt_tdx_sys_update(uint64_t rcx_operand)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = rcx_operand;
    return tdx_sys_call(TINYCVIRT_TDH_SYS_UPDATE, &a, 0);
}

/* ---------------------------------------------------------- */
/* Layer 1: TD lifecycle                                       */
/* ---------------------------------------------------------- */

static int tdx_track(struct tinycvirt_tdx_td *td, uint64_t pa)
{
    if (td->npages >= TINYCVIRT_TDX_MAX_PAGES)
        return TINYCVIRT_E_NOMEM;
    td->pages[td->npages++] = pa;
    return 0;
}

static void *tdx_pool_page(struct tinycvirt_tdx_td *td)
{
    void *p = tinycvirt_pool_alloc(&td->pool, 4096, 4096);
    if (!p)
        return 0;
    memzero(p, 4096);
    return p;
}

int tinycvirt_tdx_td_create(struct tinycvirt_tdx_td *td,
                            void *pool_mem, unsigned long pool_size,
                            uint16_t hkid, unsigned nr_tdcs_pages)
{
    struct tinycvirt_tdx_args a;
    unsigned i;
    int rc;

    memzero(td, sizeof *td);
    rc = tdx_gate();
    if (rc)
        return rc;
    tinycvirt_pool_init(&td->pool, pool_mem, pool_size);
    {
        void *tdr = tdx_pool_page(td);
        if (!tdr)
            return TINYCVIRT_E_NOMEM;
        td->tdr_pa = pa_of(tdr);
    }
    td->hkid = hkid;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    a.rdx = hkid;
    rc = tdx_td_call(td, TINYCVIRT_TDH_MNG_CREATE, &a);
    if (rc)
        goto fail;
    for (i = 0; i < nr_tdcs_pages; i++) {
        void *page = tdx_pool_page(td);
        if (!page) {
            rc = TINYCVIRT_E_NOMEM;
            goto fail;
        }
        rc = tdx_track(td, pa_of(page));
        if (rc)
            goto fail;
        rc = tinycvirt_tdx_mng_addcx(td, pa_of(page));
        if (rc)
            goto fail;
    }
    rc = tinycvirt_tdx_mng_key_config(td);
    if (rc)
        goto fail;
    td->state = TINYCVIRT_TDX_TD_CREATED;
    return 0;

fail:
    /* Best effort: reclaim what exists.  Steps whose
     * prerequisites were never reached fail inside the
     * module and are ignored here; the caller gets the
     * original failure. */
    (void)tinycvirt_tdx_td_destroy(td);
    td->state = TINYCVIRT_TDX_TD_EMPTY;
    return rc;
}

int tinycvirt_tdx_td_destroy(struct tinycvirt_tdx_td *td)
{
    int first = 0, rc;
    unsigned i;

    if (td->state == TINYCVIRT_TDX_TD_EMPTY ||
        td->state == TINYCVIRT_TDX_TD_TORN_DOWN)
        return 0;
    for (i = 0; i < td->nvps; i++) {
        rc = tinycvirt_tdx_vp_flush(td->vps[i]);
        if (rc && !first)
            first = rc;
    }
    rc = tinycvirt_tdx_mng_vpflushdone(td);
    if (rc && !first)
        first = rc;
    rc = tinycvirt_tdx_mem_track(td);
    if (rc && !first)
        first = rc;
    while (td->npages) {
        uint64_t pa = td->pages[--td->npages];
        rc = tinycvirt_tdx_phymem_page_reclaim(td, pa);
        if (rc && !first)
            first = rc;
    }
    rc = tinycvirt_tdx_mng_key_reclaimid(td);
    if (rc && !first)
        first = rc;
    if (td->tdr_pa) {
        rc = tinycvirt_tdx_phymem_page_reclaim(td, td->tdr_pa);
        if (rc && !first)
            first = rc;
        td->tdr_pa = 0;
    }
    td->state = TINYCVIRT_TDX_TD_TORN_DOWN;
    return first;
}

int tinycvirt_tdx_mng_addcx(struct tinycvirt_tdx_td *td, uint64_t tdcs_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = tdcs_pa;
    a.rdx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MNG_ADDCX, &a);
}

int tinycvirt_tdx_mng_key_config(struct tinycvirt_tdx_td *td)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MNG_KEY_CONFIG, &a);
}

int tinycvirt_tdx_mng_key_freeid(struct tinycvirt_tdx_td *td)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MNG_KEY_FREEID, &a);
}

int tinycvirt_tdx_mng_key_reclaimid(struct tinycvirt_tdx_td *td)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MNG_KEY_RECLAIMID, &a);
}

int tinycvirt_tdx_mng_vpflushdone(struct tinycvirt_tdx_td *td)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MNG_VPFLUSHDONE, &a);
}

int tinycvirt_tdx_mng_init(struct tinycvirt_tdx_td *td, uint64_t params_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    a.rdx = params_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MNG_INIT, &a);
}

int tinycvirt_tdx_mng_rd(struct tinycvirt_tdx_td *td, uint64_t field,
                         uint64_t *value, uint64_t *next_field)
{
    struct tinycvirt_tdx_args a;
    int rc;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    a.rdx = field;
    rc = tdx_td_call(td, TINYCVIRT_TDH_MNG_RD, &a);
    if (rc)
        return rc;
    if (value)
        *value = a.rdx;
    if (next_field)
        *next_field = a.rcx;
    return 0;
}

int tinycvirt_tdx_mng_wr(struct tinycvirt_tdx_td *td, uint64_t field,
                         uint64_t value, uint64_t mask)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    a.rdx = field;
    a.r8 = value;
    a.r9 = mask;
    return tdx_td_call(td, TINYCVIRT_TDH_MNG_WR, &a);
}

int tinycvirt_tdx_mr_extend(struct tinycvirt_tdx_td *td, uint64_t gpa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = gpa;
    a.rdx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MR_EXTEND, &a);
}

int tinycvirt_tdx_mr_finalize(struct tinycvirt_tdx_td *td)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MR_FINALIZE, &a);
}

/* ---------------------------------------------------------- */
/* Layer 1: vCPUs                                              */
/* ---------------------------------------------------------- */

int tinycvirt_tdx_vp_create(struct tinycvirt_tdx_td *td,
                            struct tinycvirt_tdx_vp *vp,
                            unsigned nr_tdcx_pages)
{
    struct tinycvirt_tdx_args a;
    unsigned i;
    int rc;

    if (td->nvps >= TINYCVIRT_TDX_MAX_VCPUS)
        return TINYCVIRT_E_NOMEM;
    memzero(vp, sizeof *vp);
    vp->td = td;
    {
        void *tdvpr = tdx_pool_page(td);
        if (!tdvpr)
            return TINYCVIRT_E_NOMEM;
        vp->tdvpr_pa = pa_of(tdvpr);
        rc = tdx_track(td, vp->tdvpr_pa);
        if (rc)
            return rc;
    }
    args_zero(&a);
    a.rcx = vp->tdvpr_pa;
    a.rdx = td->tdr_pa;
    rc = tdx_td_call(td, TINYCVIRT_TDH_VP_CREATE, &a);
    if (rc)
        return rc;
    for (i = 0; i < nr_tdcx_pages; i++) {
        void *page = tdx_pool_page(td);
        if (!page)
            return TINYCVIRT_E_NOMEM;
        rc = tdx_track(td, pa_of(page));
        if (rc)
            return rc;
        rc = tinycvirt_tdx_vp_addcx(vp, pa_of(page));
        if (rc)
            return rc;
    }
    vp->id = (int)td->nvps;
    td->vps[td->nvps++] = vp;
    vp->created = 1;
    return 0;
}

void tinycvirt_tdx_vp_destroy(struct tinycvirt_tdx_vp *vp)
{
    struct tinycvirt_tdx_td *td = vp->td;
    unsigned i;
    if (!td)
        return;
    for (i = 0; i < td->nvps; i++) {
        if (td->vps[i] == vp) {
            td->vps[i] = td->vps[--td->nvps];
            break;
        }
    }
    vp->created = 0;
}

int tinycvirt_tdx_vp_addcx(struct tinycvirt_tdx_vp *vp, uint64_t tdcx_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = tdcx_pa;
    a.rdx = vp->tdvpr_pa;
    return tdx_td_call(vp->td, TINYCVIRT_TDH_VP_ADDCX, &a);
}

int tinycvirt_tdx_vp_init(struct tinycvirt_tdx_vp *vp, uint64_t initial_rcx,
                          uint32_t x2apic_id)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = vp->tdvpr_pa;
    a.rdx = initial_rcx;
    a.r8 = x2apic_id;
    return tdx_td_call(vp->td, TINYCVIRT_TDH_VP_INIT, &a);
}

int tinycvirt_tdx_vp_flush(struct tinycvirt_tdx_vp *vp)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = vp->tdvpr_pa;
    return tdx_td_call(vp->td, TINYCVIRT_TDH_VP_FLUSH, &a);
}

int tinycvirt_tdx_vp_rd(struct tinycvirt_tdx_vp *vp, uint64_t field,
                        uint64_t *value, uint64_t *next_field)
{
    struct tinycvirt_tdx_args a;
    int rc;
    args_zero(&a);
    a.rcx = vp->tdvpr_pa;
    a.rdx = field;
    rc = tdx_td_call(vp->td, TINYCVIRT_TDH_VP_RD, &a);
    if (rc)
        return rc;
    if (value)
        *value = a.rdx;
    if (next_field)
        *next_field = a.rcx;
    return 0;
}

int tinycvirt_tdx_vp_wr(struct tinycvirt_tdx_vp *vp, uint64_t field,
                        uint64_t value, uint64_t mask)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = vp->tdvpr_pa;
    a.rdx = field;
    a.r8 = value;
    a.r9 = mask;
    return tdx_td_call(vp->td, TINYCVIRT_TDH_VP_WR, &a);
}

/* ---------------------------------------------------------- */
/* Layer 1: memory leaves                                      */
/* ---------------------------------------------------------- */

int tinycvirt_tdx_mem_sept_add(struct tinycvirt_tdx_td *td, uint64_t gpa,
                               unsigned level, uint64_t sept_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    a.r8 = sept_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_SEPT_ADD, &a);
}

int tinycvirt_tdx_mem_page_add(struct tinycvirt_tdx_td *td, uint64_t gpa,
                               uint64_t hpa, uint64_t source_pa,
                               uint64_t *ext_err1, uint64_t *ext_err2)
{
    struct tinycvirt_tdx_args a;
    int rc;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, TINYCVIRT_TDX_LEVEL_4K);
    a.rdx = td->tdr_pa;
    a.r8 = hpa;
    a.r9 = source_pa;
    rc = tdx_td_call(td, TINYCVIRT_TDH_MEM_PAGE_ADD, &a);
    if (ext_err1)
        *ext_err1 = a.r10;
    if (ext_err2)
        *ext_err2 = a.r11;
    return rc;
}

int tinycvirt_tdx_mem_page_aug(struct tinycvirt_tdx_td *td, uint64_t gpa,
                               uint64_t hpa, uint64_t source_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, TINYCVIRT_TDX_LEVEL_4K);
    a.rdx = td->tdr_pa;
    a.r8 = hpa;
    a.r9 = source_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_PAGE_AUG, &a);
}

int tinycvirt_tdx_mem_page_remove(struct tinycvirt_tdx_td *td, uint64_t gpa,
                                  unsigned level)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_PAGE_REMOVE, &a);
}

int tinycvirt_tdx_mem_sept_remove(struct tinycvirt_tdx_td *td, uint64_t gpa,
                                  unsigned level, uint64_t *sept_pa_out)
{
    struct tinycvirt_tdx_args a;
    int rc;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    rc = tdx_td_call(td, TINYCVIRT_TDH_MEM_SEPT_REMOVE, &a);
    if (!rc && sept_pa_out)
        *sept_pa_out = a.rcx;
    return rc;
}

int tinycvirt_tdx_mem_page_relocate(struct tinycvirt_tdx_td *td,
                                    uint64_t gpa, uint64_t new_hpa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = gpa;
    a.rdx = td->tdr_pa;
    a.r8 = new_hpa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_PAGE_RELOCATE, &a);
}

int tinycvirt_tdx_mem_page_promote(struct tinycvirt_tdx_td *td,
                                   uint64_t gpa, unsigned level)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_PAGE_PROMOTE, &a);
}

int tinycvirt_tdx_mem_page_demote(struct tinycvirt_tdx_td *td, uint64_t gpa,
                                  unsigned level, uint64_t sept_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    a.r8 = sept_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_PAGE_DEMOTE, &a);
}

int tinycvirt_tdx_mem_range_block(struct tinycvirt_tdx_td *td, uint64_t gpa,
                                  unsigned level)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_RANGE_BLOCK, &a);
}

int tinycvirt_tdx_mem_range_unblock(struct tinycvirt_tdx_td *td,
                                    uint64_t gpa, unsigned level)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_RANGE_UNBLOCK, &a);
}

int tinycvirt_tdx_mem_track(struct tinycvirt_tdx_td *td)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = td->tdr_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_TRACK, &a);
}

int tinycvirt_tdx_mem_rd(struct tinycvirt_tdx_td *td, uint64_t gpa,
                         uint64_t *value)
{
    struct tinycvirt_tdx_args a;
    int rc;
    args_zero(&a);
    a.rcx = gpa;
    a.rdx = td->tdr_pa;
    rc = tdx_td_call(td, TINYCVIRT_TDH_MEM_RD, &a);
    if (!rc && value)
        *value = a.rdx;
    return rc;
}

int tinycvirt_tdx_mem_wr(struct tinycvirt_tdx_td *td, uint64_t gpa,
                         uint64_t value)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = gpa;
    a.rdx = td->tdr_pa;
    a.r8 = value;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_WR, &a);
}

int tinycvirt_tdx_mem_sept_rd(struct tinycvirt_tdx_td *td, uint64_t gpa,
                              unsigned level, uint64_t *entry,
                              uint64_t *ext_info)
{
    struct tinycvirt_tdx_args a;
    int rc;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    rc = tdx_td_call(td, TINYCVIRT_TDH_MEM_SEPT_RD, &a);
    if (!rc) {
        if (entry)
            *entry = a.rdx;
        if (ext_info)
            *ext_info = a.r8;
    }
    return rc;
}

int tinycvirt_tdx_mem_sept_wr(struct tinycvirt_tdx_td *td, uint64_t gpa,
                              unsigned level, uint64_t value)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(gpa, level);
    a.rdx = td->tdr_pa;
    a.r8 = value;
    return tdx_td_call(td, TINYCVIRT_TDH_MEM_SEPT_WR, &a);
}

int tinycvirt_tdx_phymem_page_reclaim(struct tinycvirt_tdx_td *td,
                                      uint64_t page_pa)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = page_pa;
    return tdx_td_call(td, TINYCVIRT_TDH_PHYMEM_PAGE_RECLAIM, &a);
}

int tinycvirt_tdx_phymem_page_rdmd(struct tinycvirt_tdx_td *td,
                                   uint64_t page_pa, unsigned level,
                                   uint64_t entry_out[2])
{
    struct tinycvirt_tdx_args a;
    int rc;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(page_pa, level);
    rc = tdx_td_call(td, TINYCVIRT_TDH_PHYMEM_PAGE_RDMD, &a);
    if (!rc && entry_out) {
        entry_out[0] = a.rcx;
        entry_out[1] = a.rdx;
    }
    return rc;
}

int tinycvirt_tdx_phymem_cache_wb(struct tinycvirt_tdx_td *td,
                                  uint64_t page_pa, unsigned level)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(page_pa, level);
    return tdx_td_call(td, TINYCVIRT_TDH_PHYMEM_CACHE_WB, &a);
}

int tinycvirt_tdx_phymem_page_wbinvd(struct tinycvirt_tdx_td *td,
                                     uint64_t page_pa, unsigned level)
{
    struct tinycvirt_tdx_args a;
    args_zero(&a);
    a.rcx = TINYCVIRT_TDX_GPA_LEVEL(page_pa, level);
    return tdx_td_call(td, TINYCVIRT_TDH_PHYMEM_PAGE_WBINVD, &a);
}

/* ---------------------------------------------------------- */
/* Exits                                                       */
/* ---------------------------------------------------------- */

int tinycvirt_tdx_vp_enter(struct tinycvirt_tdx_vp *vp,
                           struct tinycvirt_tdx_enter_out *out)
{
    struct tinycvirt_tdx_args a;
    int rc;

    args_zero(&a);
    a.rcx = vp->tdvpr_pa; /* vcpu_and_flags: the TDVPR address,
                           * no flags */
    rc = tdx_td_call(vp->td, TINYCVIRT_TDH_VP_ENTER, &a);
    if (rc)
        return rc;
    out->status = vp->td->last_status;
    out->rcx = a.rcx;
    out->rdx = a.rdx;
    out->r8 = a.r8;
    out->r9 = a.r9;
    return 0;
}

void tinycvirt_tdx_decode_exit(const struct tinycvirt_tdx_enter_out *raw,
                               struct tinycvirt_exit *e)

{
    uint32_t basic = (uint32_t)(raw->rcx & 0xffffu);

    memzero(e, sizeof *e);
    e->basic = basic;
    e->qualification = raw->rdx;
    e->intr_info = (uint32_t)raw->r9;
    switch (basic) {
    case 0:  /* exception or NMI: intr_info carries the type */
        e->reason = TINYCVIRT_EXIT_EXCEPTION;
        break;
    case 1:
        e->reason = TINYCVIRT_EXIT_INTERRUPT;
        break;
    case 2:
        e->reason = TINYCVIRT_EXIT_SHUTDOWN;
        break;
    case 10:
        e->reason = TINYCVIRT_EXIT_CPUID;
        break;
    case 12:
        e->reason = TINYCVIRT_EXIT_HLT;
        break;
    case 18: /* VMCALL */
    case 52: /* TDCALL */
        e->reason = TINYCVIRT_EXIT_HYPERCALL;
        break;
    case 30: {
        /* I/O: the qualification word follows the VMX I/O
         * qualification layout - size in [2:0] (minus one),
         * direction in bit 3, string in bit 4, port in
         * [31:16]. */
        uint64_t q = raw->rdx;
        e->reason = TINYCVIRT_EXIT_IO;
        e->io_size = (unsigned)(q & 7u) + 1;
        e->io_is_in = (int)((q >> 3) & 1u);
        e->io_is_string = (int)((q >> 4) & 1u);
        e->io_port = (unsigned)((q >> 16) & 0xffffu);
        break;
    }
    case 31: /* RDMSR */
    case 32: /* WRMSR */
        e->reason = TINYCVIRT_EXIT_MSR;
        break;
    case 48: /* EPT violation */
    case 49: /* EPT misconfiguration */
        e->reason = TINYCVIRT_EXIT_MMIO;
        e->guest_phys = raw->r8;
        break;
    default:
        e->reason = TINYCVIRT_EXIT_UNKNOWN;
        break;
    }
}

/* The default backend refuses everything by name: the exits
 * a TD produces (CPUID above all) are answered from TD
 * metadata a deployment supplies through a registered
 * backend, not from answers invented here. */
static int tdx_default_backend(void *ctx, struct tinycvirt_tdx_vp *vp,
                               struct tinycvirt_exit *e)

{
    (void)ctx;
    (void)vp;
    (void)e;
    return TINYCVIRT_E_INVAL;
}

int tinycvirt_tdx_exit_forward(struct tinycvirt_tdx_vp *vp,
                               struct tinycvirt_exit *exit)

{
    struct tinycvirt_tdx_td *td = vp->td;
    int rc;

    if (td->backend.cb)
        rc = td->backend.cb(td->backend.ctx, vp, exit);
    else
        rc = tdx_default_backend(0, vp, exit);
    exit->forwarded = 1;
    return rc;
}

int tinycvirt_tdx_vp_run(struct tinycvirt_tdx_vp *vp)
{
    struct tinycvirt_tdx_td *td = vp->td;

    if (!vp->created)
        return TINYCVIRT_E_STATE;
    if (td->state != TINYCVIRT_TDX_TD_LAUNCHED &&
        td->state != TINYCVIRT_TDX_TD_RUNNING)
        return TINYCVIRT_E_STATE;
    td->state = TINYCVIRT_TDX_TD_RUNNING;

    for (;;) {
        struct tinycvirt_tdx_enter_out raw;
        struct tinycvirt_exit e;

        int decision, rc;

        rc = tinycvirt_tdx_vp_enter(vp, &raw);
        if (rc)
            return rc;
        tinycvirt_tdx_decode_exit(&raw, &e);

        if (e.reason == TINYCVIRT_EXIT_INTERRUPT)
            continue; /* window only: re-enter */
        if (e.reason == TINYCVIRT_EXIT_SHUTDOWN) {
            (void)tinycvirt_tdx_td_destroy(td);
            return 0;
        }

        if (td->handler.cb)
            decision = td->handler.cb(td->handler.ctx, vp, &e);
        else
            decision = TINYCVIRT_TDX_FORWARD;
        while (decision == TINYCVIRT_TDX_FORWARD) {
            rc = tinycvirt_tdx_exit_forward(vp, &e);
            if (rc == TINYCVIRT_TDX_YIELD) {
                decision = td->handler.cb
                    ? td->handler.cb(td->handler.ctx, vp, &e)
                    : TINYCVIRT_TDX_RESUME;
                continue;
            }
            if (rc < 0)
                return rc;
            decision = rc; /* RESUME or TERMINATE from backend */
        }
        if (decision == TINYCVIRT_TDX_TERMINATE) {
            (void)tinycvirt_tdx_td_destroy(td);
            return 0;
        }
        if (decision != TINYCVIRT_TDX_RESUME)
            return TINYCVIRT_E_INVAL;
    }
}

/* ---------------------------------------------------------- */
/* Composed steps of the measured launch                       */
/*                                                             */
/* The two steps layer 2 is built from, public so a caller     */
/* driving the launch one operation at a time (the assistant   */
/* face, tinycvirt-tdxsvc.c) issues exactly the steps the      */
/* one-key sequence issues - the same pool draw, the same      */
/* teardown tracking, the same leaf order per step.  There     */
/* is no second launch implementation: layer 2 below is       */
/* spelled out of these and the layer-1 leaves only.           */
/* ---------------------------------------------------------- */

int tinycvirt_tdx_mem_sept_add_new(struct tinycvirt_tdx_td *td,
                                   uint64_t gpa, unsigned level)
{
    void *sept = tdx_pool_page(td);
    int rc;

    if (!sept)
        return TINYCVIRT_E_NOMEM;
    rc = tdx_track(td, pa_of(sept));
    if (rc)
        return rc;
    return tinycvirt_tdx_mem_sept_add(td, gpa, level, pa_of(sept));
}

int tinycvirt_tdx_mem_page_add_measured(struct tinycvirt_tdx_td *td,
                                        uint64_t gpa,
                                        uint64_t source_pa)
{
    void *target = tdx_pool_page(td);
    unsigned chunk;
    int rc;

    if (!target)
        return TINYCVIRT_E_NOMEM;
    rc = tdx_track(td, pa_of(target));
    if (rc)
        return rc;
    rc = tinycvirt_tdx_mem_page_add(td, gpa, pa_of(target),
                                    source_pa, 0, 0);
    if (rc)
        return rc;
    for (chunk = 0; chunk < 4096 / TINYCVIRT_TDX_EXTEND_CHUNK;
         chunk++) {
        rc = tinycvirt_tdx_mr_extend(
            td, gpa + chunk * TINYCVIRT_TDX_EXTEND_CHUNK);
        if (rc)
            return rc;
    }
    return 0;
}

/* ---------------------------------------------------------- */
/* Layer 2: measured launch                                    */
/* ---------------------------------------------------------- */

int tinycvirt_tdx_launch_measured(struct tinycvirt_tdx_td *td,
                                  const struct tinycvirt_tdx_launch *desc,
                                  struct tinycvirt_tdx_vp *vp0,
                                  uint8_t mrtd_out[48])
{
    unsigned i;
    int rc;

    if (td->state != TINYCVIRT_TDX_TD_CREATED)
        return TINYCVIRT_E_STATE;
    if (!desc || !desc->params || (desc->npages && !desc->pages))
        return TINYCVIRT_E_INVAL;

    rc = tinycvirt_tdx_mng_init(td, pa_of(desc->params));
    if (rc)
        goto fail;

    rc = tinycvirt_tdx_vp_create(td, vp0, desc->nr_vp_pages);
    if (rc)
        goto fail;
    rc = tinycvirt_tdx_vp_init(vp0, desc->vp_init_rcx,
                               desc->vp_x2apic_id);
    if (rc)
        goto fail;

    /* SEPT population for the image span: one level-2 page
     * (1 GiB of GPA space), then one level-1 page per 2 MiB
     * chunk the span touches. */
    rc = tinycvirt_tdx_mem_sept_add_new(td, desc->base_gpa,
                                        TINYCVIRT_TDX_LEVEL_1G);
    if (rc)
        goto fail;
    if (desc->npages) {
        uint64_t first = desc->base_gpa >> 21;
        uint64_t last = (desc->base_gpa +
                         (uint64_t)desc->npages * 4096ull - 1) >> 21;
        uint64_t c;
        for (c = first; c <= last; c++) {
            rc = tinycvirt_tdx_mem_sept_add_new(
                td, c << 21, TINYCVIRT_TDX_LEVEL_2M);
            if (rc)
                goto fail;
        }
    }

    for (i = 0; i < desc->npages; i++) {
        rc = tinycvirt_tdx_mem_page_add_measured(
            td, desc->pages[i].gpa, pa_of(desc->pages[i].data));
        if (rc)
            goto fail;
    }

    rc = tinycvirt_tdx_mr_finalize(td);
    if (rc)
        goto fail;

    /* MRTD readback: six 8-byte elements at consecutive
     * field indices from the caller-supplied base. */
    for (i = 0; i < 6; i++) {
        uint64_t v = 0, b;
        unsigned k;
        rc = tinycvirt_tdx_mng_rd(td, desc->mrtd_field + i, &v, 0);
        if (rc)
            goto fail;
        for (k = 0; k < 8; k++) {
            b = (v >> (8 * k)) & 0xffu;
            mrtd_out[i * 8 + k] = (uint8_t)b;
        }
    }

    td->state = TINYCVIRT_TDX_TD_LAUNCHED;
    return 0;

fail:
    (void)tinycvirt_tdx_td_destroy(td);
    return rc;
}

/* ---------------------------------------------------------- */
/* Attestation handoff                                         */
/* ---------------------------------------------------------- */

int tinycvirt_tdx_quote_handoff(const struct tinycvirt_tdx_report *report,
                                tinycvirt_tdx_quote_fn exchange, void *ctx,
                                uint8_t *quote, uint32_t *quote_len)
{
    if (!report || !quote || !quote_len)
        return TINYCVIRT_E_INVAL;
    if (!exchange)
        return TINYCVIRT_E_NODEV;
    return exchange(ctx, report->tdreport, TINYCVIRT_TDX_TDREPORT_SIZE,
                    quote, quote_len);
}
