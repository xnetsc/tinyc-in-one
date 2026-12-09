/* tinycvirt-sevsvc.c - the flat side of the SEV assistant
 * face (tinycsev.h): the framework's built-in execution face
 * for measured SEV-SNP launches.
 *
 * A flat program drives the launch one library call at a
 * time.  Each call that needs the boot image's pages makes
 * exactly one round trip over the service channel to the
 * service side's framework component (sevcd, which holds the
 * image and answers page requests; it decides nothing), and
 * each step against the firmware is issued here, through the
 * SEV face's PSP transport, in the same order and with the
 * same command buffers tinycvirt_amd_snp_launch_measured
 * uses - this unit is that sequence cut at the call
 * boundaries the program asked for, not a second launch
 * implementation.
 *
 * Session state lives here, keyed by the session id the
 * program holds: the guest bookkeeping (the SEV face's VM
 * object), the launch-digest state the pages fold into, and
 * the counts the status call reports.  The service side holds
 * only the image and a fetch cursor.  No policy lives in
 * either: the launch policy arrives in the create call, the
 * boot configuration arrives inside the image, and when to
 * stop is the program's sequence of calls.
 *
 * Linking this unit pulls in the channel client
 * (tinycvirt-svc.c), which carries the __tinycsvc_required
 * marker: a program that references this face is a program
 * that references the service surface, and the compiler's
 * image placement follows from that, as it does for the file
 * and socket surfaces.
 */
#include "tinycsev.h"
#include "tinycvirt.h"
#include "tinycvirt-plat.h"
#include "tinycvirt-sev.h"
#include "tinycsnp-ld.h"
#include "tinycsvc-proto.h"
#include "tinycvirt-svc-int.h"

#include <errno.h>

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* ---------------------------------------------------------- */
/* Sessions                                                    */
/* ---------------------------------------------------------- */

#define SEVSVC_MAX_SESSIONS 4
/* One session's page pool: the NPT root, the firmware guest
 * context page and the launch scratch page are the launch's
 * own three; the rest is headroom for the page tables of
 * whatever mappings the program later makes through the VM
 * object.  A launch consumes the three; mappings that outgrow
 * the pool fail with TINYCVIRT_E_NOMEM, by name. */
#define SEVSVC_POOL_SIZE    (64u * 1024u)
#define SEVSVC_ASID_MAX     1024u

struct sevsvc_session {
    int      used;
    int      voided;        /* a firmware step failed: only
                               destroy remains valid */
    int      vm_created;    /* the SEV face holds bookkeeping */
    int      gctx_live;     /* the firmware holds a context   */
    int      svc_open;      /* the component holds the image  */
    uint32_t stage;         /* enum tinycsev_stage (0 = none) */
    uint64_t svc_handle;
    uint32_t total_pages;
    uint32_t pages_fed;
    uint32_t last_fw_error;
    int      has_measurement;
    uint8_t  measurement[TINYCSHA384_DIGEST_SIZE];
    struct tinycsnp_ld ld;
    struct tinycvirt_amd_vm vm;
    uint8_t  host_save[TINYCSNP_PAGE_SIZE]
        __attribute__((aligned(4096)));
    uint8_t  pool[SEVSVC_POOL_SIZE]
        __attribute__((aligned(4096)));
};

static struct sevsvc_session sevsvc_sessions[SEVSVC_MAX_SESSIONS];

/* one staging page for LAUNCH_UPDATE contents, shared by
 * all sessions: the channel client serializes calls, and a
 * load step consumes each page before fetching the next, so
 * it is never held across calls.  Fetch batches are read out
 * of the channel's data area page by page into this staging
 * page - the batch itself never needs a second home. */
static uint8_t sevsvc_staging[TINYCSNP_PAGE_SIZE]
    __attribute__((aligned(4096)));
static struct {
    uint32_t count;
    uint32_t reserved;
    struct tinycsev_page_desc pages[TINYCSEV_BATCH_MAX];
} sevsvc_batch_hdr;

/* the ASID space is shared by every session's guest */
static struct tinycvirt_amd_asids sevsvc_asids;
static uint64_t sevsvc_asid_bits[SEVSVC_ASID_MAX / 64];
static int sevsvc_asids_ready;

static struct sevsvc_session *sevsvc_find(uint32_t id)
{
    if (id == 0 || id > SEVSVC_MAX_SESSIONS)
        return 0;
    if (!sevsvc_sessions[id - 1].used)
        return 0;
    return &sevsvc_sessions[id - 1];
}

static void sevsvc_memzero(void *p, unsigned long n)
{
    volatile uint8_t *b = (volatile uint8_t *)p;
    unsigned long i;
    for (i = 0; i < n; i++)
        b[i] = 0;
}

/* Issue one PSP command through the SEV face's transport and
 * keep the firmware status where the session reports it: the
 * status records the last command the firmware refused, so a
 * later success (the decommission that follows a failure, say)
 * does not erase it. */
static int sevsvc_issue(struct sevsvc_session *s, uint32_t cmd)
{
    uint32_t fw = 0;
    int rc = tinycvirt_amd_psp_issue(cmd, s->vm.launch_scratch_pa,
                                     &fw);
    if (fw) {
        s->last_fw_error = fw;
        s->vm.last_fw_error = fw;
    }
    return rc;
}

/* Decommission the firmware context when one exists.  A
 * launched guest goes through the SEV face's terminate (its
 * state machine owns that transition, and vm_destroy would
 * repeat it); a context that never reached launch - created,
 * perhaps partly fed - is in a state terminate does not
 * cover, so it is decommissioned directly here. */
static int sevsvc_decommission(struct sevsvc_session *s)
{
    struct tinycvirt_psp_snp_decommission *buf =
        (struct tinycvirt_psp_snp_decommission *)s->vm.launch_scratch;
    int rc;
    if (!s->gctx_live)
        return 0;
    if (s->vm.state == TINYCVIRT_AMD_VM_LAUNCHED
        || s->vm.state == TINYCVIRT_AMD_VM_RUNNING) {
        rc = tinycvirt_amd_vm_terminate(&s->vm);
        if (s->vm.last_fw_error)
            s->last_fw_error = s->vm.last_fw_error;
    } else {
        sevsvc_memzero(buf, sizeof *buf);
        buf->gctx_paddr = s->vm.gctx_pa;
        rc = sevsvc_issue(s, TINYCVIRT_PSP_CMD_SNP_DECOMMISSION);
        s->vm.gctx_pa = 0;
    }
    s->gctx_live = 0;
    return rc;
}

/* Release everything a session holds, in an order that works
 * at any stage.  Every step is attempted; the first failure
 * is returned.  The slot is freed either way. */
static int sevsvc_teardown(struct sevsvc_session *s)
{
    int first = 0, rc;

    rc = sevsvc_decommission(s);
    if (rc && !first)
        first = rc;
    if (s->vm_created) {
        tinycvirt_amd_vm_destroy(&s->vm, &sevsvc_asids);
        s->vm_created = 0;
    }
    if (s->svc_open) {
        struct tinycsvc_desc req, cmp;
        sevsvc_memzero(&req, sizeof req);
        req.op = TINYCSVC_OP_SEV_CLOSE;
        req.handle = s->svc_handle;
        rc = tinycvirt_svc_call_raw(&req, &cmp);
        if (rc && !first)
            first = rc;
        s->svc_open = 0;
    }
    s->used = 0;
    s->stage = 0;
    return first;
}

/* ---------------------------------------------------------- */
/* The face                                                    */
/* ---------------------------------------------------------- */

int tinycsev_create(const struct tinycsev_params *params,
                    uint32_t *id_out)
{
    struct tinycvirt_plat_info info;
    struct sevsvc_session *s = 0;
    struct tinycsvc_desc req, cmp;
    unsigned i;
    int rc;

    if (!params || !params->image || !id_out)
        return TINYCVIRT_E_INVAL;
    for (i = 0; params->image[i]; i++)
        if (i >= 79)
            return -ENAMETOOLONG;

    /* the vendor refusal is never masked by anything below:
     * another vendor's machine is another vendor's, whether
     * or not a transport happens to be registered */
    tinycvirt_plat_query(&info);
    if (info.vendor != TINYCVIRT_VENDOR_AMD)
        return TINYCVIRT_E_VENDOR;

    for (i = 0; i < SEVSVC_MAX_SESSIONS; i++)
        if (!sevsvc_sessions[i].used) {
            s = &sevsvc_sessions[i];
            break;
        }
    if (!s)
        return TINYCVIRT_E_NOMEM;
    sevsvc_memzero(s, sizeof *s);
    s->used = 1;

    /* the image first: an image the service side cannot open
     * fails the create before any firmware state exists */
    sevsvc_memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_SEV_CREATE;
    for (i = 0; params->image[i]; i++)
        req.path[i] = params->image[i];
    req.path[i] = 0;
    rc = tinycvirt_svc_call_raw(&req, &cmp);
    if (rc)
        goto fail;
    s->svc_open = 1;
    s->svc_handle = cmp.handle;
    s->total_pages = (uint32_t)cmp.aux;

    if (!sevsvc_asids_ready) {
        struct tinycvirt_amd_svm_caps caps;
        uint32_t nr = SEVSVC_ASID_MAX;
        if (tinycvirt_amd_svm_probe(&caps) == 0
            && caps.nr_asids != 0 && caps.nr_asids < nr)
            nr = caps.nr_asids;
        tinycvirt_amd_asids_init(&sevsvc_asids, sevsvc_asid_bits,
                                 nr);
        sevsvc_asids_ready = 1;
    }

    rc = tinycvirt_amd_vm_create(&s->vm, s->host_save, s->pool,
                                 SEVSVC_POOL_SIZE, &sevsvc_asids,
                                 params->policy);
    if (rc)
        goto fail;
    s->vm_created = 1;

    /* the firmware guest context page comes from the VM's own
     * pool, as in the one-shot measured launch */
    {
        void *gctx = tinycvirt_pool_alloc(&s->vm.npt.pool, 4096,
                                          4096);
        struct tinycvirt_psp_snp_gctx_create *buf;
        if (!gctx) {
            rc = TINYCVIRT_E_NOMEM;
            goto fail;
        }
        sevsvc_memzero(gctx, 4096);
        s->vm.gctx_pa = (uint64_t)(unsigned long)gctx;
        buf = (struct tinycvirt_psp_snp_gctx_create *)
            s->vm.launch_scratch;
        sevsvc_memzero(buf, sizeof *buf);
        buf->gctx_paddr = s->vm.gctx_pa;
        rc = sevsvc_issue(s, TINYCVIRT_PSP_CMD_SNP_GCTX_CREATE);
        if (rc)
            goto fail;
        s->gctx_live = 1;
    }
    {
        struct tinycvirt_psp_snp_launch_start *buf =
            (struct tinycvirt_psp_snp_launch_start *)
            s->vm.launch_scratch;
        sevsvc_memzero(buf, sizeof *buf);
        buf->gctx_paddr = s->vm.gctx_pa;
        buf->ma_gctx_paddr = 0;
        buf->policy = s->vm.policy;
        rc = sevsvc_issue(s, TINYCVIRT_PSP_CMD_SNP_LAUNCH_START);
        if (rc)
            goto fail;
    }

    tinycsnp_ld_init(&s->ld);
    s->stage = TINYCSEV_STAGE_FEEDING;
    *id_out = (uint32_t)(s - sevsvc_sessions) + 1;
    return 0;

fail:
    /* a failed create leaves nothing behind: no firmware
     * context, no guest bookkeeping, no open image */
    sevsvc_teardown(s);
    return rc;
}

static unsigned sevsvc_upd_type_of(unsigned ld_type)
{
    switch (ld_type) {
    case TINYCSNP_LD_PAGE_NORMAL:  return TINYCVIRT_SNP_UPD_PAGE_NORMAL;
    case TINYCSNP_LD_PAGE_VMSA:    return TINYCVIRT_SNP_UPD_PAGE_VMSA;
    case TINYCSNP_LD_PAGE_ZERO:    return TINYCVIRT_SNP_UPD_PAGE_ZERO;
    case TINYCSNP_LD_PAGE_SECRETS: return TINYCVIRT_SNP_UPD_PAGE_SECRETS;
    case TINYCSNP_LD_PAGE_CPUID:   return TINYCVIRT_SNP_UPD_PAGE_CPUID;
    default:                       return 0xFF;
    }
}

int tinycsev_load(uint32_t id, uint32_t max_pages,
                  uint32_t *loaded_out)
{
    struct sevsvc_session *s = sevsvc_find(id);
    struct tinycsvc_desc req, cmp;
    uint32_t want, i;
    int rc;

    if (!s || !loaded_out)
        return TINYCVIRT_E_INVAL;
    if (s->voided || s->stage != TINYCSEV_STAGE_FEEDING)
        return TINYCVIRT_E_STATE;
    if (max_pages == 0)
        return TINYCVIRT_E_INVAL;
    *loaded_out = 0;
    if (s->pages_fed >= s->total_pages)
        return 0;   /* the sequence is complete; nothing owed */

    want = s->total_pages - s->pages_fed;
    if (want > max_pages)
        want = max_pages;
    if (want > TINYCSEV_BATCH_MAX)
        want = TINYCSEV_BATCH_MAX;

    sevsvc_memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_SEV_FETCH;
    req.handle = s->svc_handle;
    req.aux = want;
    rc = tinycvirt_svc_call_raw(&req, &cmp);
    if (rc)
        return rc;
    if (cmp.length < TINYCSEV_BATCH_DATA_OFF)
        return TINYCVIRT_E_IO;  /* the component answered nothing
                                   usable while pages are owed */
    tinycvirt_svc_data_read((uint8_t *)&sevsvc_batch_hdr, 0,
                            sizeof sevsvc_batch_hdr);
    if (sevsvc_batch_hdr.count == 0
        || sevsvc_batch_hdr.count > want
        || cmp.length < TINYCSEV_BATCH_DATA_OFF
            + (uint64_t)sevsvc_batch_hdr.count * TINYCSNP_PAGE_SIZE)
        return TINYCVIRT_E_IO;

    for (i = 0; i < sevsvc_batch_hdr.count; i++) {
        const struct tinycsev_page_desc *pd =
            &sevsvc_batch_hdr.pages[i];
        struct tinycvirt_psp_snp_launch_update *upd =
            (struct tinycvirt_psp_snp_launch_update *)
            s->vm.launch_scratch;

        tinycvirt_svc_data_read(sevsvc_staging,
                                TINYCSEV_BATCH_DATA_OFF
                                + i * TINYCSNP_PAGE_SIZE,
                                TINYCSNP_PAGE_SIZE);
        tinycsnp_ld_add(&s->ld, pd->ld_type, pd->gpa,
                        sevsvc_staging);
        sevsvc_memzero(upd, sizeof *upd);
        upd->gctx_paddr = s->vm.gctx_pa;
        upd->gpa = pd->gpa;
        upd->imi_page = 0;
        upd->page_type = (uint8_t)sevsvc_upd_type_of(pd->ld_type);
        upd->page_size = 0;
        upd->contents_pa = (uint64_t)(unsigned long)sevsvc_staging;
        rc = sevsvc_issue(s, TINYCVIRT_PSP_CMD_SNP_LAUNCH_UPDATE);
        if (rc) {
            /* the firmware refused a page: the launch cannot
             * continue and the context is not worth keeping -
             * void the session, destroy stays valid */
            s->voided = 1;
            sevsvc_decommission(s);
            return rc;
        }
        s->pages_fed++;
    }
    *loaded_out = sevsvc_batch_hdr.count;
    return 0;
}

int tinycsev_init(uint32_t id,
                  uint8_t measurement[TINYCSHA384_DIGEST_SIZE])
{
    struct sevsvc_session *s = sevsvc_find(id);
    struct tinycvirt_psp_snp_launch_finish *fin;
    struct tinycvirt_psp_snp_activate *act;
    int rc;

    if (!s || !measurement)
        return TINYCVIRT_E_INVAL;
    if (s->voided || s->stage != TINYCSEV_STAGE_FEEDING)
        return TINYCVIRT_E_STATE;
    if (s->pages_fed < s->total_pages)
        return TINYCVIRT_E_STATE;   /* pages still owed */

    fin = (struct tinycvirt_psp_snp_launch_finish *)
        s->vm.launch_scratch;
    sevsvc_memzero(fin, sizeof *fin);
    fin->gctx_paddr = s->vm.gctx_pa;
    rc = sevsvc_issue(s, TINYCVIRT_PSP_CMD_SNP_LAUNCH_FINISH);
    if (rc)
        goto fail;
    act = (struct tinycvirt_psp_snp_activate *)s->vm.launch_scratch;
    sevsvc_memzero(act, sizeof *act);
    act->gctx_paddr = s->vm.gctx_pa;
    act->asid = s->vm.asid;
    rc = sevsvc_issue(s, TINYCVIRT_PSP_CMD_SNP_ACTIVATE);
    if (rc)
        goto fail;

    tinycsnp_ld_final(&s->ld, s->measurement);
    s->has_measurement = 1;
    s->vm.state = TINYCVIRT_AMD_VM_LAUNCHED;
    s->stage = TINYCSEV_STAGE_LAUNCHED;
    memcpy(measurement, s->measurement, TINYCSHA384_DIGEST_SIZE);
    return 0;

fail:
    s->voided = 1;
    sevsvc_decommission(s);
    return rc;
}

/* The SNP guest-status exchange: the command names the guest
 * context in the buffer's first field; the firmware overwrites
 * the page with the status report - policy at offset 0, the
 * measurement at offset 8, host data at offset 56 (the AMD
 * SEV-SNP firmware ABI's guest-status layout).  The values are
 * the firmware's; this unit copies them out unchanged. */
struct sevsvc_guest_status_in {
    uint64_t gctx_paddr;
    uint8_t  reserved[4096 - 8];
};

int tinycsev_quote(uint32_t id, struct tinycsev_report *report)
{
    struct sevsvc_session *s = sevsvc_find(id);
    struct sevsvc_guest_status_in *buf;
    const uint8_t *page;
    int rc;

    if (!s || !report)
        return TINYCVIRT_E_INVAL;
    if (s->voided || s->stage != TINYCSEV_STAGE_LAUNCHED)
        return TINYCVIRT_E_STATE;
    buf = (struct sevsvc_guest_status_in *)s->vm.launch_scratch;
    sevsvc_memzero(buf, sizeof *buf);
    buf->gctx_paddr = s->vm.gctx_pa;
    rc = sevsvc_issue(s, TINYCVIRT_PSP_CMD_SNP_GUEST_STATUS);
    if (rc)
        return rc;
    page = (const uint8_t *)s->vm.launch_scratch;
    memcpy(&report->policy, page + 0, 8);
    memcpy(report->measurement, page + 8,
           TINYCSHA384_DIGEST_SIZE);
    memcpy(report->host_data, page + 56, 32);
    return 0;
}

int tinycsev_status(uint32_t id, struct tinycsev_status *st)
{
    struct sevsvc_session *s = sevsvc_find(id);

    if (!s || !st)
        return TINYCVIRT_E_INVAL;
    sevsvc_memzero(st, sizeof *st);
    st->stage = s->stage;
    st->pages_fed = s->pages_fed;
    st->total_pages = s->total_pages;
    st->last_fw_error = s->last_fw_error;
    st->has_measurement = s->has_measurement;
    if (s->has_measurement)
        memcpy(st->measurement, s->measurement,
               TINYCSHA384_DIGEST_SIZE);
    return 0;
}

int tinycsev_destroy(uint32_t id)
{
    struct sevsvc_session *s = sevsvc_find(id);

    if (!s)
        return TINYCVIRT_E_INVAL;
    return sevsvc_teardown(s);
}

struct tinycvirt_amd_vm *tinycsev_vm(uint32_t id)
{
    struct sevsvc_session *s = sevsvc_find(id);

    if (!s || s->voided || s->stage != TINYCSEV_STAGE_LAUNCHED)
        return 0;
    return &s->vm;
}
