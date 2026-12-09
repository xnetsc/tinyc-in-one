/* tinycvirt-ccasvc.c - the flat side of the CCA assistant
 * face (tinyccca.h): the framework's built-in execution face
 * for measured CCA realm launches.
 *
 * A flat program drives the launch one library call at a
 * time.  Each call that needs the realm image's pages makes
 * exactly one round trip over the service channel to the
 * service side's framework component (ccacd, which holds the
 * image and answers page requests; it decides nothing), and
 * each step against the realm manager is issued here,
 * through the secure-world face's call path, in the same
 * order and with the same parameters the one-shot realm
 * sequence (tinycplat-cc-aarch64.c) uses - this unit is that
 * sequence cut at the call boundaries the program asked
 * for, not a second realm implementation.  Every management
 * call travels the callback framework's client station,
 * which this unit installs with its own SMC issuance as the
 * backend and a passthrough registration over the RMI
 * range, so handlers a program registered see each call
 * first, exactly as on the one-shot path.
 *
 * Session state lives here, keyed by the session id the
 * program holds: the realm object (the secure face's own),
 * the granule pool, the counts and the measurement the
 * status call reports.  The service side holds only the
 * image and a fetch cursor.  No policy lives in either: the
 * VMID arrives in the create call, and when to stop is the
 * program's sequence of calls.
 *
 * Linking this unit pulls in the channel client
 * (tinycvirt-svc.c), which carries the __tinycsvc_required
 * marker: a program that references this face is a program
 * that references the service surface, and the compiler's
 * image placement follows from that, as it does for the file
 * and socket surfaces.
 */
#include "tinyccca.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycsecfw.h"
#include "tinycsvc-proto.h"
#include "tinycvirt-svc-int.h"

#include <errno.h>

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

#define CCASVC_GRAN 0x1000ull

/* Pool layout, in granules, for an image of N granules -
 * the one-shot sequence's layout: [0] RD, [1] root RTT,
 * [2, 2+N) data, [2+N] REC, [3+N, 3+N+S) the working
 * stock.  Spare stage-2 tables for the walk and the
 * stateful operations' donations draw from the stock on
 * one cursor, so a granule serves at most one purpose.
 * S is 37 whenever it can be - the delegated total is
 * then N+40 granules, the layout's original span - and
 * grows past it by what a wider image's stage-2 tree
 * needs: an upper estimate of the table count (one
 * level-3 table per 2 MiB of image, plus the two levels
 * above it) with the original 32 granules of donation
 * room kept beyond the tables.  The undelegated stock
 * lives beyond the delegated range (see
 * ccasvc_stock_init). */
#define CCASVC_POOL_USTOCK_OFF 0x100000ull
#define CCASVC_POOL_STOCK      32ull
#define CCASVC_POOL_SPAN       0x120000ull
#define CCASVC_BUILTIN_MAX_IMG 64ull

/* RMI_REALM_TERMINATE has a function id but no wrapper on
 * the secure-world face; issued here the way the wrappers
 * issue theirs (the same gap RMI_PSCI_COMPLETE has, which
 * does have a face constant). */
#define CCASVC_RMI_REALM_TERMINATE 0xC4000201u

#define CCASVC_RMI_REV_2_0 ((2u << 16) | 0u)

static void ccasvc_memzero(void *p, unsigned long n)
{
    volatile uint8_t *b = (volatile uint8_t *)p;
    unsigned long i;
    for (i = 0; i < n; i++)
        b[i] = 0;
}

/* ------------------------------------------------------------------ */
/* The framework station on this program's own call path               */

static struct tinycvirt_a64_smc_frame ccasvc_fw_frame;
static int ccasvc_station_reg = -1; /* passthrough handle */

static int ccasvc_rmi_backend(struct tinycsec_smc_event *ev,
                              void *ctx)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    (void)ctx;
    for (i = 0; i < 8; i++)
        a.x[i] = ev->frame->x[i];
    tinycvirt_a64_smc_call(&a);
    for (i = 0; i < 8; i++)
        ev->frame->x[i] = a.x[i];
    return 0;
}

static uint64_t ccasvc_station_call(uint64_t fid, uint64_t x1,
                                    uint64_t x2, uint64_t x3,
                                    uint64_t x4, uint64_t x5)
{
    struct tinycsec_smc_event ev;
    int i;

    for (i = 0; i < 31; i++)
        ccasvc_fw_frame.x[i] = 0;
    ccasvc_fw_frame.x[0] = fid;
    ccasvc_fw_frame.x[1] = x1;
    ccasvc_fw_frame.x[2] = x2;
    ccasvc_fw_frame.x[3] = x3;
    ccasvc_fw_frame.x[4] = x4;
    ccasvc_fw_frame.x[5] = x5;
    ccasvc_fw_frame.world = TINYCVIRT_A64_WORLD_NONSECURE;
    ev.frame = &ccasvc_fw_frame;
    ev.fid = (uint32_t)fid;
    ev.phase = TINYCSEC_PHASE_REQUEST;
    ev.forwarded = 0;
    (void)tinycsecfw_client_dispatch(&ev);
    return ccasvc_fw_frame.x[0];
}

static int ccasvc_station_install(void)
{
    if (ccasvc_station_reg >= 0)
        return 0;
    if (tinycsecfw_client_install(ccasvc_rmi_backend, 0) != 0)
        return -1;
    ccasvc_station_reg = tinycsecfw_register(TINYCSEC_RMI_VERSION,
                                             0xC4000210u - 1,
                                             tinycsecfw_passthrough,
                                             0);
    return ccasvc_station_reg >= 0 ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* The 2.0 stateful-operation protocol, driven over the station        */

struct ccasvc_rmi_io {
    void *ctx;
    void (*call)(void *ctx, uint64_t fid, uint64_t x1,
                 uint64_t x2, uint64_t x3, uint64_t x4,
                 uint64_t x5, uint64_t res[4]);
};

struct ccasvc_sro_stock {
    uint64_t list;
    uint64_t dnext, dend;
    uint64_t unext, uend;
};

static void ccasvc_io_station_call(void *ctx, uint64_t fid,
                                   uint64_t x1, uint64_t x2,
                                   uint64_t x3, uint64_t x4,
                                   uint64_t x5, uint64_t res[4])
{
    (void)ctx;
    ccasvc_station_call((uint32_t)fid, x1, x2, x3, x4, x5);
    res[0] = ccasvc_fw_frame.x[0];
    res[1] = ccasvc_fw_frame.x[1];
    res[2] = ccasvc_fw_frame.x[2];
    res[3] = ccasvc_fw_frame.x[3];
    if (res[0] == ~0ull)
        res[0] = (uint64_t)TINYCSEC_E_NO_RMM;
}

static int ccasvc_sro_drive(struct ccasvc_rmi_io *io,
                            struct ccasvc_sro_stock *stock,
                            uint64_t fid, uint64_t x1,
                            uint64_t x2, uint64_t x3,
                            uint64_t x4, uint64_t x5,
                            uint64_t res[4])
{
    uint64_t handle = 0;
    uint64_t last_fid = fid;
    int guard;

    io->call(io->ctx, fid, x1, x2, x3, x4, x5, res);
    for (guard = 0; guard < 512; guard++) {
        uint64_t status = res[0] & 0xff;
        uint64_t mem;

        if (status == 0)
            return 0;
        if (last_fid != TINYCSEC_RMI_OP_MEM_DONATE &&
            last_fid != TINYCSEC_RMI_OP_MEM_RECLAIM)
            handle = res[1];
        if (status == TINYCSEC_RMI_BUSY) {
            io->call(io->ctx, TINYCSEC_RMI_OP_CONTINUE, handle,
                     0, 0, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_CONTINUE;
            continue;
        }
        if (status != TINYCSEC_RMI_INCOMPLETE)
            return (int)res[0];
        mem = (res[0] >> 8) & 3;
        if (mem == 1) { /* donate */
            uint64_t req = res[2];
            uint64_t blk = req & 3;
            uint64_t cnt = (req >> 2) & 0x3fff;
            uint64_t mstate = (req >> 17) & 3;
            uint64_t base;
            uint64_t *listp = (uint64_t *)stock->list;

            if (blk != 0 || cnt == 0)
                return -90;
            if (mstate == 1) {
                if (stock->unext + cnt * CCASVC_GRAN
                    > stock->uend)
                    return -91;
                base = stock->unext;
                stock->unext += cnt * CCASVC_GRAN;
            } else {
                if (stock->dnext + cnt * CCASVC_GRAN
                    > stock->dend)
                    return -91;
                base = stock->dnext;
                stock->dnext += cnt * CCASVC_GRAN;
            }
            listp[0] = base | (cnt << 2) |
                       ((mstate == 1 ? 1ull : 0ull) << 62);
            io->call(io->ctx, TINYCSEC_RMI_OP_MEM_DONATE,
                     handle, stock->list, 1, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_DONATE;
            continue;
        }
        if (mem == 2) { /* reclaim */
            io->call(io->ctx, TINYCSEC_RMI_OP_MEM_RECLAIM,
                     handle, stock->list, 512, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_RECLAIM;
            continue;
        }
        io->call(io->ctx, TINYCSEC_RMI_OP_CONTINUE, handle, 0,
                 0, 0, 0, res);
        last_fid = TINYCSEC_RMI_OP_CONTINUE;
    }
    return -92;
}

static unsigned char ccasvc_sro_list_raw[0x2000];

/* The delegated range's size, in granules, for an image
 * of n granules: the layout's fixed part (descriptor,
 * root table, data, execution context) plus the working
 * stock, sized by the layout comment above. */
static uint64_t ccasvc_delegated(uint64_t n)
{
    uint64_t tables = (n + 511) / 512 + 2;
    uint64_t stock = tables + 32;

    if (stock < 37)
        stock = 37;
    return n + 3 + stock;
}

/* Where the undelegated donation stock lives: beyond the
 * delegated range, never inside it - a granule the range
 * delegation or a data creation owns cannot double as a
 * donation.  At the +1 MiB offset whenever the delegated
 * range fits under it (every size this face was first
 * proven with, the built-in pool included), else at the
 * first whole MiB past the range; the pool span the
 * header's contract states covers both placements. */
static uint64_t ccasvc_ustock_off(uint64_t delegated)
{
    uint64_t off = delegated * CCASVC_GRAN;

    if (off <= CCASVC_POOL_USTOCK_OFF)
        return CCASVC_POOL_USTOCK_OFF;
    return (off + 0xfffff) & ~0xfffffull;
}

/* The pool span a layout for an image of n granules
 * needs: the delegated range, then the undelegated
 * donation stock beyond it. */
static uint64_t ccasvc_pool_span(uint64_t n)
{
    return ccasvc_ustock_off(ccasvc_delegated(n)) +
           CCASVC_POOL_STOCK * CCASVC_GRAN;
}

static void ccasvc_stock_init(struct ccasvc_sro_stock *stock,
                              uint64_t pool, uint64_t n_img)
{
    uint64_t delegated = ccasvc_delegated(n_img);

    stock->list = ((uint64_t)(unsigned long)ccasvc_sro_list_raw
                   + 0xfff) & ~0xfffull;
    stock->dnext = pool + (n_img + 3) * CCASVC_GRAN;
    stock->dend = pool + delegated * CCASVC_GRAN;
    stock->unext = pool + ccasvc_ustock_off(delegated);
    stock->uend = stock->unext + CCASVC_POOL_STOCK * CCASVC_GRAN;
}

/* Create the stage-2 table the manager's packed
 * ERROR_RTT names, for the walk at address at_ipa, from
 * the working stock's cursor.  An exhausted stock hands
 * the manager's own error back: the launch fails with
 * the refusal that caused it, as it did when the spare
 * run was a separate cursor. */
static int ccasvc_rtt_fix(struct ccasvc_rmi_io *io,
                          struct ccasvc_sro_stock *stock,
                          uint64_t rd, uint64_t at_ipa,
                          int packed)
{
    uint64_t res[4];
    int rc;

    if (stock->dnext >= stock->dend)
        return packed;
    rc = ccasvc_sro_drive(io, stock, TINYCSEC_RMI_RTT_CREATE,
                          rd, stock->dnext, at_ipa,
                          (uint64_t)(((packed >> 8) & 0xff) + 1),
                          0, res);
    if (rc == 0)
        stock->dnext += CCASVC_GRAN;
    return rc;
}

/* Delegate (delegate=1) or undelegate the granule range
 * [base, end) by cursor, through the station. */
static int ccasvc_range_drive(struct ccasvc_rmi_io *io,
                              struct ccasvc_sro_stock *stock,
                              uint64_t fid, uint64_t base,
                              uint64_t end)
{
    uint64_t res[4];
    uint64_t cur = base;
    int rc;

    while (cur < end) {
        rc = ccasvc_sro_drive(io, stock, fid, cur, end, 0, 0, 0,
                              res);
        if (rc != 0)
            return rc;
        if (res[1] <= cur || res[1] > end)
            break;
        cur = res[1];
    }
    return 0;
}

/* RMI_PSCI_COMPLETE: a face constant with no wrapper; issued
 * the way the wrappers issue theirs. */
static int ccasvc_psci_complete(uint64_t rec, uint64_t status)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = TINYCSEC_RMI_PSCI_COMPLETE;
    a.x[1] = rec;
    a.x[2] = status;
    for (i = 3; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    if (a.x[0] == ~0ull)
        return TINYCSEC_E_NO_RMM;
    return (int)a.x[0];
}

/* ------------------------------------------------------------------ */
/* Sessions                                                            */

#define CCASVC_MAX_SESSIONS 4

struct ccasvc_session {
    int      used;
    int      voided;        /* a manager step failed: only
                               destroy remains valid */
    int      svc_open;      /* the component holds the image  */
    uint32_t stage;         /* enum tinyccca_stage (0 = none) */
    uint64_t svc_handle;
    uint32_t total_pages;
    uint32_t pages_fed;
    uint32_t last_rmi_error;
    int      has_measurement;
    uint8_t  measurement[64];
    uint64_t last_exit_reason;
    uint64_t last_esr;
    int (*on_exit)(struct tinycsec_rmi_rec_run *run, void *ctx);
    void    *exit_ctx;
    uint64_t entry_pc;      /* the create call's entry state, */
    uint64_t entry_gprs[8]; /* consumed at init               */
    struct tinycsec_realm realm;
    uint64_t pool_base;
    uint64_t stock_dnext;   /* the working stock's cursors:
                               spare stage-2 tables and the
                               stateful operations' donations
                               are consumed across create,
                               load, init and teardown alike,
                               so the cursors are the
                               session's, not any one call's
                               - a granule once handed out
                               is never offered twice */
    uint64_t stock_unext;
    int      pool_builtin;  /* pool_base is the shared
                               built-in workspace */
    uint64_t image_granules;
    uint8_t  params_raw[0x2000];
    uint8_t  rec_params_raw[0x2000];
    uint8_t  run_raw[0x4000];
};

static struct ccasvc_session ccasvc_sessions[CCASVC_MAX_SESSIONS];

static uint8_t ccasvc_pool_builtin[CCASVC_POOL_SPAN]
    __attribute__((aligned(4096)));
static int ccasvc_pool_builtin_held;

/* one staging granule for data creation, shared by all
 * sessions: the channel client serializes calls, and a load
 * step consumes each page before fetching the next, so it
 * is never held across calls.  Fetch batches are read out
 * of the channel's data area page by page into this staging
 * granule - the batch itself never needs a second home. */
static uint8_t ccasvc_staging[4096]
    __attribute__((aligned(4096)));
static struct {
    uint32_t count;
    uint32_t reserved;
    struct tinyccca_page_desc pages[TINYCCCA_BATCH_MAX];
} ccasvc_batch_hdr;

static uint64_t ccasvc_feat0;      /* RMI_FEATURES register 0 */
static int ccasvc_feat_valid;

static struct ccasvc_session *ccasvc_find(uint32_t id)
{
    if (id == 0 || id > CCASVC_MAX_SESSIONS)
        return 0;
    if (!ccasvc_sessions[id - 1].used)
        return 0;
    return &ccasvc_sessions[id - 1];
}

/* Prime a call's SRO stock from the session's cursors, and
 * store them back when the call is done: the stock itself
 * is per-call scratch, the cursors are the session's. */
static void ccasvc_stock_prime(struct ccasvc_session *s,
                               struct ccasvc_sro_stock *stock)
{
    ccasvc_stock_init(stock, s->pool_base, s->image_granules);
    stock->dnext = s->stock_dnext;
    stock->unext = s->stock_unext;
}

static void ccasvc_stock_store(struct ccasvc_session *s,
                               struct ccasvc_sro_stock *stock)
{
    s->stock_dnext = stock->dnext;
    s->stock_unext = stock->unext;
}

/* Take down whatever of the realm exists, by the stage the
 * realm object recorded; every step best-effort, through
 * the station.  The session's bookkeeping of the failure is
 * the caller's; this only moves the manager's state. */
static void ccasvc_realm_teardown(struct ccasvc_session *s)
{
    struct ccasvc_rmi_io io;
    struct ccasvc_sro_stock stock;
    uint64_t res[4];
    uint64_t pool = s->pool_base;
    uint64_t n = s->image_granules;
    int stage = s->realm.stage;
    int lvl;

    if (stage == TINYCSEC_REALM_EMPTY || pool == 0)
        return;
    io.ctx = 0;
    io.call = ccasvc_io_station_call;
    ccasvc_stock_prime(s, &stock);

    if (stage == TINYCSEC_REALM_ACTIVE) {
        uint64_t st0 = ccasvc_station_call(
            CCASVC_RMI_REALM_TERMINATE, s->realm.rd, 0, 0, 0, 0);
        if (st0 != 0 && s->last_rmi_error == 0)
            s->last_rmi_error = (uint32_t)st0;
    }
    if (stage >= TINYCSEC_REALM_REC_READY)
        (void)ccasvc_sro_drive(&io, &stock,
                               TINYCSEC_RMI_REC_DESTROY,
                               s->realm.rec, 0, 0, 0, 0, res);
    if (stage >= TINYCSEC_REALM_POPULATED) {
        uint64_t ub = 0;

        while (ub < n * CCASVC_GRAN) {
            int rc = ccasvc_sro_drive(
                &io, &stock, TINYCSEC_RMI_RTT_DATA_UNMAP,
                s->realm.rd, ub, n * CCASVC_GRAN, 0, 0, res);
            if (rc != 0)
                break;
            if (res[1] <= ub || res[1] > n * CCASVC_GRAN)
                break;
            ub = res[1];
        }
    }
    if (stage >= TINYCSEC_REALM_CREATED) {
        uint64_t ipa;

        /* one level-3 table covers 2 MiB of the realm, and
         * the manager destroys one table per call: a realm
         * wider than 2 MiB has one table per chunk, each
         * destroyed at its own address, before the levels
         * above it (whose refcounts count the children) */
        for (ipa = 0; ipa < n * CCASVC_GRAN; ipa += 0x200000)
            (void)ccasvc_sro_drive(&io, &stock,
                                   TINYCSEC_RMI_RTT_DESTROY,
                                   s->realm.rd, ipa, 3,
                                   0, 0, res);
        for (lvl = 2; lvl >= 1; lvl--)
            (void)ccasvc_sro_drive(&io, &stock,
                                   TINYCSEC_RMI_RTT_DESTROY,
                                   s->realm.rd, 0, (uint64_t)lvl,
                                   0, 0, res);
        (void)ccasvc_sro_drive(&io, &stock,
                               TINYCSEC_RMI_REALM_DESTROY,
                               s->realm.rd, 0, 0, 0, 0, res);
    }
    if (stage >= TINYCSEC_REALM_DELEGATED)
        (void)ccasvc_range_drive(
            &io, &stock, TINYCSEC_RMI_GRANULE_RANGE_UNDELEGATE,
            pool, pool + ccasvc_delegated(n) * CCASVC_GRAN);
    ccasvc_stock_store(s, &stock);
    s->realm.stage = TINYCSEC_REALM_EMPTY;
}

/* Release everything a session holds, in an order that works
 * at any stage.  Every step is attempted; the first failure
 * is returned.  The slot is freed either way. */
static int ccasvc_teardown(struct ccasvc_session *s)
{
    int first = 0, rc;

    ccasvc_realm_teardown(s);
    if (s->pool_builtin) {
        ccasvc_pool_builtin_held = 0;
        s->pool_builtin = 0;
    }
    if (s->svc_open) {
        struct tinycsvc_desc req, cmp;
        ccasvc_memzero(&req, sizeof req);
        req.op = TINYCSVC_OP_CCA_CLOSE;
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

/* ------------------------------------------------------------------ */
/* The face                                                            */

int tinyccca_create(const struct tinyccca_params *params,
                    uint32_t *id_out)
{
    struct ccasvc_session *s = 0;
    struct tinycsvc_desc req, cmp;
    struct ccasvc_rmi_io io;
    struct ccasvc_sro_stock stock;
    struct tinycsec_rmi_realm_params *rparams;
    uint64_t res[4];
    uint64_t pool, n;
    uint32_t state = 0;
    unsigned i;
    int rc;

    if (!params || !params->image || !id_out)
        return TINYCSEC_E_INVAL;
    for (i = 0; params->image[i]; i++)
        if (i >= 79)
            return -ENAMETOOLONG;

    /* the manager's answer is never masked by anything
     * below: no realm manager, no session, whatever the
     * service side holds.  A manager still in its initial
     * state is activated here - its own bring-up step,
     * which every later call assumes. */
    rc = tinycsec_rmi_rmm_state_get(&state);
    if (rc != 0)
        return rc;
    if (state == TINYCSEC_RMI_RMM_STATE_INIT) {
        rc = tinycsec_rmi_rmm_activate();
        if (rc != 0)
            return rc;
    }
    if (!ccasvc_feat_valid) {
        uint64_t v = 0;

        if (tinycsec_rmi_features(0, &v) == 0) {
            ccasvc_feat0 = v;
            ccasvc_feat_valid = 1;
        }
    }

    for (i = 0; i < CCASVC_MAX_SESSIONS; i++)
        if (!ccasvc_sessions[i].used) {
            s = &ccasvc_sessions[i];
            break;
        }
    if (!s)
        return TINYCVIRT_E_NOMEM;
    ccasvc_memzero(s, sizeof *s);
    s->used = 1;
    s->on_exit = params->on_exit;
    s->exit_ctx = params->ctx;
    s->entry_pc = params->entry_pc;
    memcpy(s->entry_gprs, params->entry_gprs,
           sizeof s->entry_gprs);

    /* the image first: an image the service side cannot
     * open fails the create before any manager state
     * exists */
    ccasvc_memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_CCA_CREATE;
    for (i = 0; params->image[i]; i++)
        req.path[i] = params->image[i];
    req.path[i] = 0;
    rc = tinycvirt_svc_call_raw(&req, &cmp);
    if (rc)
        goto fail;
    s->svc_open = 1;
    s->svc_handle = cmp.handle;
    s->total_pages = (uint32_t)cmp.aux;
    if (s->total_pages == 0) {
        rc = TINYCSEC_E_INVAL;  /* the component opened an
                                   image with no pages in it */
        goto fail;
    }
    n = s->total_pages;
    s->image_granules = n;

    if (params->pool_base) {
        if (params->pool_size < ccasvc_pool_span(n)
            || (params->pool_base & (CCASVC_GRAN - 1))) {
            rc = TINYCSEC_E_INVAL;
            goto fail;
        }
        pool = params->pool_base;
    } else {
        if (n > CCASVC_BUILTIN_MAX_IMG
            || ccasvc_pool_builtin_held) {
            rc = TINYCVIRT_E_NOMEM;
            goto fail;
        }
        pool = (uint64_t)(unsigned long)ccasvc_pool_builtin;
        ccasvc_pool_builtin_held = 1;
        s->pool_builtin = 1;
    }
    s->pool_base = pool;

    if (ccasvc_station_install() != 0) {
        rc = TINYCSEC_E_NO_RMM;
        goto fail;
    }

    s->realm.rd = pool;
    s->realm.rtt_base = pool + CCASVC_GRAN;
    s->realm.rec = pool + (n + 2) * CCASVC_GRAN;

    io.ctx = 0;
    io.call = ccasvc_io_station_call;
    ccasvc_stock_init(&stock, pool, n);
    ccasvc_stock_store(s, &stock);   /* the session's cursors
                                        are born here */

    memset((void *)(unsigned long)pool, 0,
           (size_t)(ccasvc_delegated(n) * CCASVC_GRAN));
    rc = ccasvc_range_drive(&io, &stock,
                            TINYCSEC_RMI_GRANULE_RANGE_DELEGATE,
                            pool, pool + ccasvc_delegated(n) *
                            CCASVC_GRAN);
    if (rc != 0)
        goto fail;
    s->realm.stage = TINYCSEC_REALM_DELEGATED;

    rparams = (struct tinycsec_rmi_realm_params *)
        (((uint64_t)(unsigned long)s->params_raw + 0xfff)
         & ~0xfffull);
    ccasvc_memzero(rparams, sizeof(*rparams));
    rparams->s2sz = 40; /* the realm IPA width this sequence
                         * is proven with */
    rparams->algorithm = 0;
    rparams->rtt_base = s->realm.rtt_base;
    rparams->rtt_level_start = 0;
    rparams->rtt_num_start = 1;
    rparams->vmid = (uint16_t)params->vmid;
    rparams->num_bps = (uint32_t)((ccasvc_feat0 >> 14) & 0x3f);
    rparams->num_wps = (uint32_t)((ccasvc_feat0 >> 20) & 0x3f);
    rc = ccasvc_sro_drive(&io, &stock, TINYCSEC_RMI_REALM_CREATE,
                          s->realm.rd,
                          (uint64_t)(unsigned long)rparams,
                          0, 0, 0, res);
    if (rc != 0)
        goto fail;
    s->realm.stage = TINYCSEC_REALM_CREATED;

    for (;;) {
        rc = ccasvc_sro_drive(&io, &stock,
                              TINYCSEC_RMI_RTT_INIT_RIPAS,
                              s->realm.rd, 0,
                              n * CCASVC_GRAN, 0, 0, res);
        if (rc == 0)
            break;
        if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
            int rc2 = ccasvc_rtt_fix(&io, &stock,
                                     s->realm.rd, 0, rc);
            if (rc2 != 0) {
                rc = rc2;
                goto fail;
            }
            continue;
        }
        goto fail;
    }

    s->stage = TINYCCCA_STAGE_FEEDING;
    ccasvc_stock_store(s, &stock);
    *id_out = (uint32_t)(s - ccasvc_sessions) + 1;
    return 0;

fail:
    /* a failed create leaves nothing behind: no realm, no
     * delegated granules, no open image */
    if (rc > 0 && s->last_rmi_error == 0)
        s->last_rmi_error = (uint32_t)rc;
    if (s->realm.stage != TINYCSEC_REALM_EMPTY)
        ccasvc_stock_store(s, &stock);
    ccasvc_teardown(s);
    return rc;
}

int tinyccca_load(uint32_t id, uint32_t max_pages,
                  uint32_t *loaded_out)
{
    struct ccasvc_session *s = ccasvc_find(id);
    struct tinycsvc_desc req, cmp;
    struct ccasvc_rmi_io io;
    struct ccasvc_sro_stock stock;
    uint64_t res[4];
    uint64_t pool;
    uint32_t want, i;
    int rc;

    if (!s || !loaded_out)
        return TINYCSEC_E_INVAL;
    if (s->voided || s->stage != TINYCCCA_STAGE_FEEDING)
        return TINYCVIRT_E_STATE;
    if (max_pages == 0)
        return TINYCSEC_E_INVAL;
    *loaded_out = 0;
    if (s->pages_fed >= s->total_pages)
        return 0;   /* the sequence is complete; nothing owed */

    want = s->total_pages - s->pages_fed;
    if (want > max_pages)
        want = max_pages;
    if (want > TINYCCCA_BATCH_MAX)
        want = TINYCCCA_BATCH_MAX;

    ccasvc_memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_CCA_FETCH;
    req.handle = s->svc_handle;
    req.aux = want;
    rc = tinycvirt_svc_call_raw(&req, &cmp);
    if (rc)
        return rc;
    if (cmp.length < TINYCCCA_BATCH_DATA_OFF)
        return TINYCSEC_E_INVAL;  /* the component answered
                                     nothing usable while
                                     pages are owed */
    tinycvirt_svc_data_read((uint8_t *)&ccasvc_batch_hdr, 0,
                            sizeof ccasvc_batch_hdr);
    if (ccasvc_batch_hdr.count == 0
        || ccasvc_batch_hdr.count > want
        || cmp.length < TINYCCCA_BATCH_DATA_OFF
            + (uint64_t)ccasvc_batch_hdr.count * CCASVC_GRAN)
        return TINYCSEC_E_INVAL;

    pool = s->pool_base;
    io.ctx = 0;
    io.call = ccasvc_io_station_call;
    ccasvc_stock_prime(s, &stock);

    for (i = 0; i < ccasvc_batch_hdr.count; i++) {
        const struct tinyccca_page_desc *pd =
            &ccasvc_batch_hdr.pages[i];
        uint64_t idx = s->pages_fed;

        if (pd->ipa != idx * CCASVC_GRAN
            || pd->kind != TINYCCCA_PAGE_MEASURED) {
            ccasvc_stock_store(s, &stock);
            return TINYCSEC_E_INVAL;  /* the component's walk
                                         disagrees with the
                                         sequence's own order */
        }
        tinycvirt_svc_data_read(
            ccasvc_staging,
            TINYCCCA_BATCH_DATA_OFF + i * CCASVC_GRAN,
            CCASVC_GRAN);
        for (;;) {
            rc = ccasvc_sro_drive(
                &io, &stock, TINYCSEC_RMI_DATA_CREATE,
                s->realm.rd, pool + (2 + idx) * CCASVC_GRAN,
                pd->ipa,
                (uint64_t)(unsigned long)ccasvc_staging,
                1 /* measure */, res);
            if (rc == 0)
                break;
            if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                int rc2 = ccasvc_rtt_fix(&io, &stock,
                                         s->realm.rd, pd->ipa,
                                         rc);
                if (rc2 != 0) {
                    rc = rc2;
                    goto fail;
                }
                continue;
            }
            goto fail;
        }
        s->pages_fed++;
    }
    if (s->pages_fed >= s->total_pages)
        s->realm.stage = TINYCSEC_REALM_POPULATED;
    ccasvc_stock_store(s, &stock);
    *loaded_out = ccasvc_batch_hdr.count;
    return 0;

fail:
    /* the manager refused a page: the launch cannot
     * continue and the realm is not worth keeping - void
     * the session, destroy stays valid */
    s->voided = 1;
    if (rc > 0)
        s->last_rmi_error = (uint32_t)rc;
    ccasvc_stock_store(s, &stock);
    ccasvc_realm_teardown(s);
    return rc;
}

int tinyccca_init(uint32_t id)
{
    struct ccasvc_session *s = ccasvc_find(id);
    struct tinycsec_rmi_rec_params *rec_params;
    struct ccasvc_rmi_io io;
    struct ccasvc_sro_stock stock;
    uint64_t res[4];
    int rc;

    if (!s)
        return TINYCSEC_E_INVAL;
    if (s->voided || s->stage != TINYCCCA_STAGE_FEEDING)
        return TINYCVIRT_E_STATE;
    if (s->pages_fed < s->total_pages)
        return TINYCVIRT_E_STATE;   /* pages still owed */

    io.ctx = 0;
    io.call = ccasvc_io_station_call;
    ccasvc_stock_prime(s, &stock);

    rec_params = (struct tinycsec_rmi_rec_params *)
        (((uint64_t)(unsigned long)s->rec_params_raw + 0xfff)
         & ~0xfffull);
    ccasvc_memzero(rec_params, sizeof(*rec_params));
    rec_params->flags = 1; /* runnable */
    rec_params->mpidr = 0;
    rec_params->pc = s->entry_pc;   /* the image base, unless
                                       the create call stated
                                       an entry state */
    memcpy(rec_params->gprs, s->entry_gprs,
           sizeof rec_params->gprs);
    rc = ccasvc_sro_drive(&io, &stock, TINYCSEC_RMI_REC_CREATE,
                          s->realm.rd, s->realm.rec,
                          (uint64_t)(unsigned long)rec_params,
                          0, 0, res);
    if (rc != 0)
        goto fail;
    s->realm.stage = TINYCSEC_REALM_REC_READY;

    rc = ccasvc_sro_drive(&io, &stock,
                          TINYCSEC_RMI_REALM_ACTIVATE,
                          s->realm.rd, 0, 0, 0, 0, res);
    if (rc != 0)
        goto fail;
    s->realm.stage = TINYCSEC_REALM_ACTIVE;
    s->stage = TINYCCCA_STAGE_ACTIVE;
    ccasvc_stock_store(s, &stock);
    return 0;

fail:
    s->voided = 1;
    if (rc > 0)
        s->last_rmi_error = (uint32_t)rc;
    ccasvc_stock_store(s, &stock);
    ccasvc_realm_teardown(s);
    return rc;
}

int tinyccca_run(uint32_t id)
{
    struct ccasvc_session *s = ccasvc_find(id);
    struct tinycsec_rmi_rec_run *run;
    int guard = 0;

    if (!s)
        return TINYCSEC_E_INVAL;
    if (s->voided || s->stage != TINYCCCA_STAGE_ACTIVE)
        return TINYCVIRT_E_STATE;

    run = (struct tinycsec_rmi_rec_run *)
        (((uint64_t)(unsigned long)s->run_raw + 0xfff)
         & ~0xfffull);
    ccasvc_memzero(run, sizeof(*run));
    for (;;) {
        uint64_t st0 = ccasvc_station_call(
            TINYCSEC_RMI_REC_ENTER, s->realm.rec,
            (uint64_t)(unsigned long)run, 0, 0, 0);

        if (st0 != 0) {
            s->last_rmi_error = (uint32_t)st0;
            s->last_exit_reason = run->exit.exit_reason;
            s->last_esr = run->exit.esr;
            return TINYCCCA_E_EXIT;
        }
        if (s->on_exit) {
            int d = s->on_exit(run, s->exit_ctx);

            if (d == TINYCCCA_EXIT_STOP)
                return 0;
        }
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_HOST_CALL) {
            if (!s->has_measurement) {
                int i, any = 0;

                for (i = 4; i < 12; i++)
                    if (run->exit.gprs[i] != 0)
                        any = 1;
                if (any) {
                    /* a byte copy: the measurement array
                     * carries byte alignment only */
                    memcpy(s->measurement,
                           &run->exit.gprs[4],
                           sizeof s->measurement);
                    s->has_measurement = 1;
                }
            }
            ccasvc_memzero(&run->enter, sizeof(run->enter));
            if (++guard > 1024) {
                s->last_rmi_error = 0;
                return TINYCCCA_E_EXIT;
            }
            continue;
        }
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_PSCI) {
            uint64_t fid = run->exit.gprs[0];
            int rc;

            if (fid == 0x84000002u || fid == 0x84000008u ||
                fid == 0x84000009u)
                return 0; /* notifications: the manager has
                           * already marked the REC not
                           * runnable */
            rc = ccasvc_psci_complete(s->realm.rec, 0);
            if (rc != 0)
                s->last_rmi_error = (uint32_t)rc;
            return rc;
        }
        s->last_exit_reason = run->exit.exit_reason;
        s->last_esr = run->exit.esr;
        return TINYCCCA_E_EXIT;
    }
}

int tinyccca_status(uint32_t id, struct tinyccca_status *st)
{
    struct ccasvc_session *s = ccasvc_find(id);

    if (!s || !st)
        return TINYCSEC_E_INVAL;
    ccasvc_memzero(st, sizeof *st);
    st->stage = s->stage;
    st->pages_fed = s->pages_fed;
    st->total_pages = s->total_pages;
    st->last_rmi_error = s->last_rmi_error;
    st->has_measurement = s->has_measurement;
    if (s->has_measurement)
        memcpy(st->measurement, s->measurement, 64);
    st->last_exit_reason = s->last_exit_reason;
    st->last_esr = s->last_esr;
    return 0;
}

int tinyccca_destroy(uint32_t id)
{
    struct ccasvc_session *s = ccasvc_find(id);

    if (!s)
        return TINYCSEC_E_INVAL;
    return ccasvc_teardown(s);
}

struct tinycsec_realm *tinyccca_realm(uint32_t id)
{
    struct ccasvc_session *s = ccasvc_find(id);

    if (!s || s->voided || s->stage != TINYCCCA_STAGE_ACTIVE)
        return 0;
    return &s->realm;
}
