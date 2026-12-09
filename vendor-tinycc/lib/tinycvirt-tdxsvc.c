/* tinycvirt-tdxsvc.c - the flat side of the TDX assistant
 * face (tinyctdx.h): the framework's built-in execution face
 * for measured TDX launches, the SEV assistant face's twin
 * (tinycvirt-sevsvc.c).
 *
 * A flat program drives the launch one library call at a
 * time.  Each call that needs the TD image's pages makes
 * exactly one round trip over the service channel to the
 * service side's framework component (tdxcd, which holds the
 * image and answers page requests; it decides nothing), and
 * each step against the TDX module is issued here, through
 * the TDX face's SEAMCALL transport, in the same order and
 * with the same operands tinycvirt_tdx_launch_measured
 * uses - this unit is that sequence cut at the call
 * boundaries the program asked for, not a second launch
 * implementation.  The two composed steps the sequence is
 * built from (tinycvirt_tdx_mem_sept_add_new,
 * tinycvirt_tdx_mem_page_add_measured) are the TDX face's
 * own, shared with the one-key sequence.
 *
 * Session state lives here, keyed by the session id the
 * program holds: the TD object, the vCPU object, the launch
 * inputs the image stated, and the counts the status call
 * reports.  The service side holds only the image and a
 * fetch cursor.  No policy lives in either: the host key id
 * arrives in the create call, the measured launch inputs
 * arrive inside the image, and when to stop is the
 * program's sequence of calls.
 *
 * Linking this unit pulls in the channel client
 * (tinycvirt-svc.c), which carries the __tinycsvc_required
 * marker: a program that references this face is a program
 * that references the service surface, and the compiler's
 * image placement follows from that, as it does for the file
 * and socket surfaces.
 */
#include "tinyctdx.h"
#include "tinycvirt.h"
#include "tinycvirt-plat.h"
#include "tinycvirt-tdx.h"
#include "tinycsvc-proto.h"
#include "tinycvirt-svc-int.h"

#include <errno.h>

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* ---------------------------------------------------------- */
/* Sessions                                                    */
/* ---------------------------------------------------------- */

/* The session count and the pool size below are build-time
 * capacity constants of this face's bookkeeping, settable by
 * the build that compiles the unit; the shipped values are
 * the defaults. */
#ifndef TDXSVC_MAX_SESSIONS
#define TDXSVC_MAX_SESSIONS 4
#endif
/* One session's page pool: the TDR, the TDCS and TDVPS
 * pages, the SEPT pages and one target page per layout page
 * all draw from it, and the TD face's teardown reclaims
 * exactly the tracked set - so the pool is sized to that
 * face's own tracking cap (TINYCVIRT_TDX_MAX_PAGES) plus
 * the untracked TDR and slack.  A launch whose bookkeeping
 * outgrows it fails with TINYCVIRT_E_NOMEM, by name, from
 * the pool or the tracking cap, whichever it reaches first.
 * (The acceptance rig compiles this unit with a smaller
 * pool and session count: its boot stub identity-maps
 * 8 MiB and runs the payload on a stack the image's BSS
 * must stay clear of.  The mechanics are the constants',
 * at either size.) */
#ifndef TDXSVC_POOL_PAGES
#define TDXSVC_POOL_PAGES   (TINYCVIRT_TDX_MAX_PAGES + 32u)
#endif
#define TDXSVC_POOL_SIZE    (TDXSVC_POOL_PAGES * 4096u)

struct tdxsvc_session {
    int      used;
    int      voided;        /* a module step failed: only
                               destroy remains valid */
    int      td_live;       /* the module holds a TD */
    int      svc_open;      /* the component holds the image  */
    uint32_t stage;         /* enum tinyctdx_stage (0 = none) */
    uint64_t svc_handle;
    uint32_t total_pages;
    uint32_t pages_fed;
    uint64_t last_status;   /* raw status of the last leaf
                               the module refused */
    int      has_measurement;
    uint8_t  measurement[TINYCTDX_MEASUREMENT_SIZE];
    /* the launch inputs the image stated (its params page) */
    uint64_t vp_init_rcx;
    uint32_t vp_x2apic_id;
    uint32_t nr_vp_pages;
    uint64_t mrtd_field;
    /* SEPT population state: the level-2 (1 GiB) page is in,
     * and every 2 MiB chunk below sept_next_chunk has its
     * level-1 page.  Layout pages arrive in GPA order (the
     * component's walk emits them so), so demand is a
     * monotone frontier, with gaps filled in order. */
    int      sept_l2_done;
    uint64_t sept_next_chunk;
    struct tinycvirt_tdx_td td;
    struct tinycvirt_tdx_vp vp0;
    uint8_t  pool[TDXSVC_POOL_SIZE]
        __attribute__((aligned(4096)));
};

static struct tdxsvc_session tdxsvc_sessions[TDXSVC_MAX_SESSIONS];

/* one staging page for fetched page contents and the create
 * call's params page, shared by all sessions: the channel
 * client serializes calls, and a step consumes the page
 * before anything else is fetched, so it is never held
 * across calls.  Fetch batches are read out of the channel's
 * data area page by page into this staging page - the batch
 * itself never needs a second home. */
static uint8_t tdxsvc_staging[TINYCTDX_PAGE_SIZE]
    __attribute__((aligned(4096)));
static struct {
    uint32_t count;
    uint32_t reserved;
    struct tinyctdx_page_desc pages[TINYCTDX_BATCH_MAX];
} tdxsvc_batch_hdr;

/* the module probe's buffers, shared for the same reason */
static struct tinycvirt_tdx_sys_info tdxsvc_sysinfo
    __attribute__((aligned(1024)));
static struct tinycvirt_tdx_cmr tdxsvc_cmr[TINYCVIRT_TDX_MAX_CMRS]
    __attribute__((aligned(512)));

static struct tdxsvc_session *tdxsvc_find(uint32_t id)
{
    if (id == 0 || id > TDXSVC_MAX_SESSIONS)
        return 0;
    if (!tdxsvc_sessions[id - 1].used)
        return 0;
    return &tdxsvc_sessions[id - 1];
}

static void tdxsvc_memzero(void *p, unsigned long n)
{
    volatile uint8_t *b = (volatile uint8_t *)p;
    unsigned long i;
    for (i = 0; i < n; i++)
        b[i] = 0;
}

/* Keep the module's raw status where the session reports it:
 * the status records the last leaf the module refused, so a
 * later success (the teardown that follows a failure, say)
 * does not erase it.  Called at failure points, before any
 * teardown runs. */
static void tdxsvc_capture(struct tdxsvc_session *s)
{
    if (s->td.last_status)
        s->last_status = s->td.last_status;
}

/* Release everything a session holds, in an order that works
 * at any stage.  Every step is attempted; the first failure
 * is returned.  The slot is freed either way. */
static int tdxsvc_teardown(struct tdxsvc_session *s)
{
    int first = 0, rc;

    if (s->td_live) {
        rc = tinycvirt_tdx_td_destroy(&s->td);
        if (rc && !first)
            first = rc;
        s->td_live = 0;
    }
    if (s->svc_open) {
        struct tinycsvc_desc req, cmp;
        tdxsvc_memzero(&req, sizeof req);
        req.op = TINYCSVC_OP_TDX_CLOSE;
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

/* Tear the TD down after a refused step and mark the session
 * void: the launch cannot continue and the TD is not worth
 * keeping - destroy stays valid. */
static int tdxsvc_void(struct tdxsvc_session *s, int rc)
{
    tdxsvc_capture(s);
    s->voided = 1;
    if (s->td_live) {
        (void)tinycvirt_tdx_td_destroy(&s->td);
        s->td_live = 0;
    }
    return rc;
}

/* ---------------------------------------------------------- */
/* The face                                                    */
/* ---------------------------------------------------------- */

int tinyctdx_create(const struct tinyctdx_params *params,
                    uint32_t *id_out)
{
    struct tinycvirt_plat_info info;
    struct tdxsvc_session *s = 0;
    struct tinycsvc_desc req, cmp;
    const struct tinyctdx_params_page *pp;
    uint64_t raw = 0;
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
    if (info.vendor != TINYCVIRT_VENDOR_INTEL)
        return TINYCVIRT_E_VENDOR;

    for (i = 0; i < TDXSVC_MAX_SESSIONS; i++)
        if (!tdxsvc_sessions[i].used) {
            s = &tdxsvc_sessions[i];
            break;
        }
    if (!s)
        return TINYCVIRT_E_NOMEM;
    tdxsvc_memzero(s, sizeof *s);
    s->used = 1;

    /* the image first: an image the service side cannot open
     * fails the create before any module state exists.  The
     * create completion also delivers the image's params
     * page in the data area. */
    tdxsvc_memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_TDX_CREATE;
    for (i = 0; params->image[i]; i++)
        req.path[i] = params->image[i];
    req.path[i] = 0;
    rc = tinycvirt_svc_call_raw(&req, &cmp);
    if (rc)
        goto fail;
    s->svc_open = 1;
    s->svc_handle = cmp.handle;
    s->total_pages = (uint32_t)cmp.aux;
    if (cmp.length != TINYCTDX_PAGE_SIZE) {
        rc = TINYCVIRT_E_IO;  /* the component answered no
                                 params page */
        goto fail;
    }
    tinycvirt_svc_data_read(tdxsvc_staging, 0, TINYCTDX_PAGE_SIZE);
    pp = (const struct tinyctdx_params_page *)tdxsvc_staging;
    s->vp_init_rcx = pp->vp_init_rcx;
    s->vp_x2apic_id = pp->vp_x2apic_id;
    s->nr_vp_pages = pp->nr_vp_pages;
    s->mrtd_field = pp->mrtd_field;

    /* the presence proof, and the TDCS size this module
     * needs: TDH.SYS.INFO's tdcs_base_size, in pages.  A
     * module that answers the probe but reports no TDCS
     * size has answered nothing usable. */
    rc = tinycvirt_tdx_module_probe(&tdxsvc_sysinfo, tdxsvc_cmr,
                                    &raw);
    if (rc)
        goto fail;
    if (tdxsvc_sysinfo.tdcs_base_size == 0) {
        rc = TINYCVIRT_E_IO;
        goto fail;
    }

    rc = tinycvirt_tdx_td_create(&s->td, s->pool, sizeof s->pool,
                                 params->hkid,
                                 tdxsvc_sysinfo.tdcs_base_size);
    if (rc)
        goto fail;
    s->td_live = 1;

    /* initialize the TD on the image's TD_PARAMS: the params
     * page is still in the staging page, and MNG.INIT's
     * operand is its address (TD_PARAMS is the page's first
     * 1024 bytes) */
    rc = tinycvirt_tdx_mng_init(&s->td,
                                (uint64_t)(unsigned long)
                                    tdxsvc_staging);
    if (rc)
        goto fail;
    rc = tinycvirt_tdx_vp_create(&s->td, &s->vp0, s->nr_vp_pages);
    if (rc)
        goto fail;
    rc = tinycvirt_tdx_vp_init(&s->vp0, s->vp_init_rcx,
                               s->vp_x2apic_id);
    if (rc)
        goto fail;

    s->stage = TINYCTDX_STAGE_FEEDING;
    *id_out = (uint32_t)(s - tdxsvc_sessions) + 1;
    return 0;

fail:
    /* a failed create leaves nothing behind: no TD, no
     * session bookkeeping, no open image */
    tdxsvc_capture(s);
    tdxsvc_teardown(s);
    return rc;
}

/* Populate the SEPT ahead of a page at gpa: the level-2
 * (1 GiB) page once per session, then the level-1 (2 MiB)
 * page of every chunk up to the page's own, in order - the
 * one-key sequence populates the whole span up front; cut
 * at this face's call boundaries, the same pages are added
 * on demand, each ahead of the first page beneath it, which
 * is the module's only ordering constraint. */
static int tdxsvc_ensure_sept(struct tdxsvc_session *s,
                              uint64_t gpa)
{
    uint64_t chunk = gpa >> 21;
    int rc;

    if (!s->sept_l2_done) {
        rc = tinycvirt_tdx_mem_sept_add_new(&s->td, gpa,
                                            TINYCVIRT_TDX_LEVEL_1G);
        if (rc)
            return rc;
        s->sept_l2_done = 1;
        s->sept_next_chunk = chunk;
    }
    while (s->sept_next_chunk <= chunk) {
        rc = tinycvirt_tdx_mem_sept_add_new(
            &s->td, s->sept_next_chunk << 21,
            TINYCVIRT_TDX_LEVEL_2M);
        if (rc)
            return rc;
        s->sept_next_chunk++;
    }
    return 0;
}

int tinyctdx_load(uint32_t id, uint32_t max_pages,
                  uint32_t *loaded_out)
{
    struct tdxsvc_session *s = tdxsvc_find(id);
    struct tinycsvc_desc req, cmp;
    uint32_t want, i;
    int rc;

    if (!s || !loaded_out)
        return TINYCVIRT_E_INVAL;
    if (s->voided || s->stage != TINYCTDX_STAGE_FEEDING)
        return TINYCVIRT_E_STATE;
    if (max_pages == 0)
        return TINYCVIRT_E_INVAL;
    *loaded_out = 0;
    if (s->pages_fed >= s->total_pages)
        return 0;   /* the sequence is complete; nothing owed */

    want = s->total_pages - s->pages_fed;
    if (want > max_pages)
        want = max_pages;
    if (want > TINYCTDX_BATCH_MAX)
        want = TINYCTDX_BATCH_MAX;

    tdxsvc_memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_TDX_FETCH;
    req.handle = s->svc_handle;
    req.aux = want;
    rc = tinycvirt_svc_call_raw(&req, &cmp);
    if (rc)
        return rc;
    if (cmp.length < TINYCTDX_BATCH_DATA_OFF)
        return TINYCVIRT_E_IO;  /* the component answered nothing
                                   usable while pages are owed */
    tinycvirt_svc_data_read((uint8_t *)&tdxsvc_batch_hdr, 0,
                            sizeof tdxsvc_batch_hdr);
    if (tdxsvc_batch_hdr.count == 0
        || tdxsvc_batch_hdr.count > want
        || cmp.length < TINYCTDX_BATCH_DATA_OFF
            + (uint64_t)tdxsvc_batch_hdr.count * TINYCTDX_PAGE_SIZE)
        return TINYCVIRT_E_IO;

    for (i = 0; i < tdxsvc_batch_hdr.count; i++) {
        const struct tinyctdx_page_desc *pd =
            &tdxsvc_batch_hdr.pages[i];

        tinycvirt_svc_data_read(tdxsvc_staging,
                                TINYCTDX_BATCH_DATA_OFF
                                + i * TINYCTDX_PAGE_SIZE,
                                TINYCTDX_PAGE_SIZE);
        rc = tdxsvc_ensure_sept(s, pd->gpa);
        if (rc)
            return tdxsvc_void(s, rc);
        rc = tinycvirt_tdx_mem_page_add_measured(
            &s->td, pd->gpa,
            (uint64_t)(unsigned long)tdxsvc_staging);
        if (rc)
            return tdxsvc_void(s, rc);
        s->pages_fed++;
    }
    *loaded_out = tdxsvc_batch_hdr.count;
    return 0;
}

int tinyctdx_init(uint32_t id,
                  uint8_t measurement[TINYCTDX_MEASUREMENT_SIZE])
{
    struct tdxsvc_session *s = tdxsvc_find(id);
    unsigned i;
    int rc;

    if (!s || !measurement)
        return TINYCVIRT_E_INVAL;
    if (s->voided || s->stage != TINYCTDX_STAGE_FEEDING)
        return TINYCVIRT_E_STATE;
    if (s->pages_fed < s->total_pages)
        return TINYCVIRT_E_STATE;   /* pages still owed */

    rc = tinycvirt_tdx_mr_finalize(&s->td);
    if (rc)
        return tdxsvc_void(s, rc);

    /* MRTD readback: six 8-byte elements at consecutive
     * field indices from the image-supplied base, the
     * one-key sequence's readback verbatim. */
    for (i = 0; i < 6; i++) {
        uint64_t v = 0, b;
        unsigned k;
        rc = tinycvirt_tdx_mng_rd(&s->td, s->mrtd_field + i,
                                  &v, 0);
        if (rc)
            return tdxsvc_void(s, rc);
        for (k = 0; k < 8; k++) {
            b = (v >> (8 * k)) & 0xffu;
            s->measurement[i * 8 + k] = (uint8_t)b;
        }
    }

    s->has_measurement = 1;
    s->td.state = TINYCVIRT_TDX_TD_LAUNCHED;
    s->stage = TINYCTDX_STAGE_LAUNCHED;
    memcpy(measurement, s->measurement, TINYCTDX_MEASUREMENT_SIZE);
    return 0;
}

int tinyctdx_quote(uint32_t id, const struct tinyctdx_report *report,
                   uint8_t *quote, uint32_t *quote_len)
{
    struct tdxsvc_session *s = tdxsvc_find(id);
    struct tinycsvc_desc req, cmp;
    uint32_t capacity;
    int rc;

    if (!s || !report || !quote || !quote_len)
        return TINYCVIRT_E_INVAL;
    if (s->voided || s->stage != TINYCTDX_STAGE_LAUNCHED)
        return TINYCVIRT_E_STATE;
    capacity = *quote_len;
    if (capacity == 0)
        return TINYCVIRT_E_INVAL;

    /* the report rides the data area; the exchange is the
     * service side's, reached through the component - this
     * face relays the bytes unchanged, exactly as the TDX
     * face's handoff prescribes. */
    tinycvirt_svc_data_write(0, report->tdreport,
                             TINYCVIRT_TDX_TDREPORT_SIZE);
    tdxsvc_memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_TDX_QUOTE;
    req.aux = TINYCVIRT_TDX_TDREPORT_SIZE;
    rc = tinycvirt_svc_call_raw(&req, &cmp);
    if (rc)
        return rc;
    if (cmp.length > TINYCSVC_DATA_SIZE)
        return TINYCVIRT_E_IO;  /* an answer the window cannot
                                   hold is not an answer */
    if (cmp.length > capacity) {
        *quote_len = (uint32_t)cmp.length;
        return TINYCVIRT_E_NOMEM;
    }
    tinycvirt_svc_data_read(quote, 0, (uint32_t)cmp.length);
    *quote_len = (uint32_t)cmp.length;
    return 0;
}

int tinyctdx_status(uint32_t id, struct tinyctdx_status *st)
{
    struct tdxsvc_session *s = tdxsvc_find(id);

    if (!s || !st)
        return TINYCVIRT_E_INVAL;
    tdxsvc_memzero(st, sizeof *st);
    st->stage = s->stage;
    st->pages_fed = s->pages_fed;
    st->total_pages = s->total_pages;
    st->last_status = s->last_status;
    st->has_measurement = s->has_measurement;
    if (s->has_measurement)
        memcpy(st->measurement, s->measurement,
               TINYCTDX_MEASUREMENT_SIZE);
    return 0;
}

int tinyctdx_destroy(uint32_t id)
{
    struct tdxsvc_session *s = tdxsvc_find(id);

    if (!s)
        return TINYCVIRT_E_INVAL;
    return tdxsvc_teardown(s);
}

struct tinycvirt_tdx_td *tinyctdx_td(uint32_t id)
{
    struct tdxsvc_session *s = tdxsvc_find(id);

    if (!s || s->voided || s->stage != TINYCTDX_STAGE_LAUNCHED)
        return 0;
    return &s->td;
}
