/* tinycplat-cc-aarch64.c - the aarch64 implementation of
 * the confidential-computing convenience face
 * (tinycplat-cc.h).
 *
 * Detection asks the managers themselves, in order: the
 * realm manager first (its state, activating it if it is
 * still in its initial state - the manager's own bring-up
 * step - then its version), and the secure world second
 * (its capabilities call).  Whether this library's
 * interception station fronts the program's RMI path is
 * not assumed: the station is installed with this file's
 * own SMC issuance as its backend, a passthrough is
 * registered for the whole RMI range, and one version call
 * is driven through it; only a true answer from the
 * manager through the station earns the conclusion.
 *
 * Loading walks the realm sequence the secure-world face
 * defines (the 2.0 spelling: range delegation, realm
 * creation, RIPAS initialisation, measured data creation,
 * REC creation, activation), with every management call
 * travelling the station.  The sequence is the one the
 * lower face's own in-position test drives; the pool
 * layout is that test's, generalised in the image's
 * granule count (at four granules it is that layout,
 * granule for granule).
 */


#include "tinycplat-cc.h"
#include "tinycsecfw.h"
#include "tinycvirt.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


/* The library's translation units carry no libc; the two
 * memory primitives this face needs are its own. */
static void cc_memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = (unsigned char)c;
}

static void cc_memcpy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = s[i];
}


#define CC_GRAN 0x1000ull

/* Pool layout, in granules, for an image of N granules:
 * [0] RD, [1] root RTT, [2, 2+N) data, [2+N] REC,
 * [3+N, 3+N+S) the working stock.  Spare stage-2 tables
 * for the walk and the stateful operations' donations
 * draw from the stock on one cursor, so a granule serves
 * at most one purpose.  S is 37 whenever it can be - the
 * delegated total is then N+40 granules, the layout's
 * original span - and grows past it by what a wider
 * image's stage-2 tree needs: an upper estimate of the
 * table count (one level-3 table per 2 MiB of image,
 * plus the two levels above it) with the original 32
 * granules of donation room kept beyond the tables.
 * The undelegated stock lives beyond the delegated
 * range (see cc_stock_init). */
#define CC_POOL_USTOCK_OFF 0x100000ull
#define CC_POOL_STOCK      32ull
#define CC_POOL_SPAN       0x120000ull
#define CC_BUILTIN_MAX_IMG 64ull

/* RMI_REALM_TERMINATE has a function id but no wrapper on
 * the secure-world face; issued here the way the wrappers
 * issue theirs (the same gap RMI_PSCI_COMPLETE has, which
 * does have a face constant). */
#define CC_RMI_REALM_TERMINATE 0xC4000201u

#define CC_RMI_REV_2_0 ((2u << 16) | 0u)

static uint8_t cc_pool_builtin[CC_POOL_SPAN]
    __attribute__((aligned(4096)));
static unsigned char cc_sro_list_raw[0x2000];

static uint64_t cc_feat0;      /* RMI_FEATURES register 0 */
static int cc_feat_valid;
static int cc_station_reg = -1; /* passthrough handle */
static int cc_station_verified;

/* ------------------------------------------------------------------ */
/* The framework station on this program's own call path               */

static struct tinycvirt_a64_smc_frame cc_fw_frame;

static int cc_rmi_backend(struct tinycsec_smc_event *ev, void *ctx)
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

static uint64_t cc_station_call(uint64_t fid, uint64_t x1,
                                uint64_t x2, uint64_t x3,
                                uint64_t x4, uint64_t x5)
{
    struct tinycsec_smc_event ev;
    int i;

    for (i = 0; i < 31; i++)
        cc_fw_frame.x[i] = 0;
    cc_fw_frame.x[0] = fid;
    cc_fw_frame.x[1] = x1;
    cc_fw_frame.x[2] = x2;
    cc_fw_frame.x[3] = x3;
    cc_fw_frame.x[4] = x4;
    cc_fw_frame.x[5] = x5;
    cc_fw_frame.world = TINYCVIRT_A64_WORLD_NONSECURE;
    ev.frame = &cc_fw_frame;
    ev.fid = (uint32_t)fid;
    ev.phase = TINYCSEC_PHASE_REQUEST;
    ev.forwarded = 0;
    (void)tinycsecfw_client_dispatch(&ev);
    return cc_fw_frame.x[0];
}

static int cc_station_install(void)
{
    if (cc_station_reg >= 0)
        return 0;
    if (tinycsecfw_client_install(cc_rmi_backend, 0) != 0)
        return -1;
    cc_station_reg = tinycsecfw_register(TINYCSEC_RMI_VERSION,
                                         0xC4000210u - 1,
                                         tinycsecfw_passthrough,
                                         0);
    return cc_station_reg >= 0 ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* The 2.0 stateful-operation protocol, driven over the station        */

struct cc_rmi_io {
    void *ctx;
    void (*call)(void *ctx, uint64_t fid, uint64_t x1,
                 uint64_t x2, uint64_t x3, uint64_t x4,
                 uint64_t x5, uint64_t res[4]);
};

struct cc_sro_stock {
    uint64_t list;
    uint64_t dnext, dend;
    uint64_t unext, uend;
};

static void cc_io_station_call(void *ctx, uint64_t fid,
                               uint64_t x1, uint64_t x2,
                               uint64_t x3, uint64_t x4,
                               uint64_t x5, uint64_t res[4])
{
    (void)ctx;
    cc_station_call((uint32_t)fid, x1, x2, x3, x4, x5);
    res[0] = cc_fw_frame.x[0];
    res[1] = cc_fw_frame.x[1];
    res[2] = cc_fw_frame.x[2];
    res[3] = cc_fw_frame.x[3];
    if (res[0] == ~0ull)
        res[0] = (uint64_t)TINYCSEC_E_NO_RMM;
}

static int cc_sro_drive(struct cc_rmi_io *io,
                        struct cc_sro_stock *stock,
                        uint64_t fid, uint64_t x1, uint64_t x2,
                        uint64_t x3, uint64_t x4, uint64_t x5,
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
                if (stock->unext + cnt * CC_GRAN > stock->uend)
                    return -91;
                base = stock->unext;
                stock->unext += cnt * CC_GRAN;
            } else {
                if (stock->dnext + cnt * CC_GRAN > stock->dend)
                    return -91;
                base = stock->dnext;
                stock->dnext += cnt * CC_GRAN;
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

/* The delegated range's size, in granules, for an image
 * of n granules: the layout's fixed part (descriptor,
 * root table, data, execution context) plus the working
 * stock, sized by the layout comment above. */
static uint64_t cc_delegated(uint64_t n)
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
static uint64_t cc_ustock_off(uint64_t delegated)
{
    uint64_t off = delegated * CC_GRAN;

    if (off <= CC_POOL_USTOCK_OFF)
        return CC_POOL_USTOCK_OFF;
    return (off + 0xfffff) & ~0xfffffull;
}

/* The pool span a layout for an image of n granules
 * needs: the delegated range, then the undelegated
 * donation stock beyond it. */
static uint64_t cc_pool_span(uint64_t n)
{
    return cc_ustock_off(cc_delegated(n)) +
           CC_POOL_STOCK * CC_GRAN;
}

static void cc_stock_init(struct cc_sro_stock *stock,
                          uint64_t pool, uint64_t n_img)
{
    uint64_t delegated = cc_delegated(n_img);

    stock->list = ((uint64_t)cc_sro_list_raw + 0xfff) &
                  ~0xfffull;
    stock->dnext = pool + (n_img + 3) * CC_GRAN;
    stock->dend = pool + delegated * CC_GRAN;
    stock->unext = pool + cc_ustock_off(delegated);
    stock->uend = stock->unext + CC_POOL_STOCK * CC_GRAN;
}

/* Create the stage-2 table the manager's packed
 * ERROR_RTT names, for the walk at address at_ipa, from
 * the working stock's cursor.  An exhausted stock hands
 * the manager's own error back: the launch fails with
 * the refusal that caused it, as it did when the spare
 * run was a separate cursor. */
static int cc_rtt_fix(struct cc_rmi_io *io,
                      struct cc_sro_stock *stock,
                      uint64_t rd, uint64_t at_ipa,
                      int packed)
{
    uint64_t res[4];
    int rc;

    if (stock->dnext >= stock->dend)
        return packed;
    rc = cc_sro_drive(io, stock, TINYCSEC_RMI_RTT_CREATE,
                      rd, stock->dnext, at_ipa,
                      (uint64_t)(((packed >> 8) & 0xff) + 1),
                      0, res);
    if (rc == 0)
        stock->dnext += CC_GRAN;
    return rc;
}

/* Delegate (dir > 0) or undelegate (dir < 0) the granule
 * range [base, end) by cursor, through the station. */
static int cc_range_drive(struct cc_rmi_io *io,
                          struct cc_sro_stock *stock,
                          uint64_t fid, uint64_t base,
                          uint64_t end)
{
    uint64_t res[4];
    uint64_t cur = base;
    int rc;

    while (cur < end) {
        rc = cc_sro_drive(io, stock, fid, cur, end, 0, 0, 0,
                          res);
        if (rc != 0)
            return rc;
        if (res[1] <= cur || res[1] > end)
            break;
        cur = res[1];
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Detection                                                           */

static void cc_status_none(struct tinycplat_cc_status *st,
                           int32_t reason, const char *text)
{
    st->tech = TINYCPLAT_CC_NONE;
    st->can_run = 0;
    st->can_measure = 0;
    st->host_events = 0;
    st->boundary_intercept = 0;
    st->exec_form = TINYCPLAT_CC_EXEC_LOCAL;
    st->stack = TINYCPLAT_CC_STACK_ABSENT;
    st->reason = reason;
    st->reason_text = text;
}

int tinycplat_cc_detect(struct tinycplat_cc_status *st)
{
    uint32_t state = 0, lower = 0, higher = 0;
    uint64_t value = 0;
    int rc, refused = 0;

    if (!st)
        return TINYCPLAT_CC_E_INVAL;
    cc_memset(st, 0, sizeof(*st));

    /* First: the realm manager. */
    rc = tinycsec_rmi_rmm_state_get(&state);
    if (rc == 0) {
        st->evidence |= 1ull; /* a realm manager answered */
        if (state == TINYCSEC_RMI_RMM_STATE_INIT) {
            if (tinycsec_rmi_rmm_activate() == 0)
                st->evidence |= 2ull; /* activation was
                                       * needed */
            (void)tinycsec_rmi_rmm_state_get(&state);
        }
        rc = tinycsec_rmi_version(CC_RMI_REV_2_0, &lower,
                                  &higher);
        if (rc == 0 && state == TINYCSEC_RMI_RMM_STATE_ACTIVE) {
            st->tech = TINYCPLAT_CC_CCA;
            st->can_run = 1;
            st->can_measure = 1;
            st->host_events = 1;
            st->exec_form = TINYCPLAT_CC_EXEC_LOCAL;
            st->reason = TINYCPLAT_CC_REASON_OK;
            st->reason_text = tinycplat_cc_reason_text(
                TINYCPLAT_CC_REASON_OK);
            if (tinycsec_rmi_features(0, &value) == 0) {
                cc_feat0 = value;
                cc_feat_valid = 1;
            }
            /* The boundary question is answered by driving
             * one call through the station, not by the
             * station's mere presence. */
            if (cc_station_install() == 0) {
                uint64_t v = cc_station_call(
                    TINYCSEC_RMI_VERSION, CC_RMI_REV_2_0, 0,
                    0, 0, 0);

                if (v == 0 &&
                    cc_fw_frame.x[1] == CC_RMI_REV_2_0) {
                    cc_station_verified = 1;
                    st->boundary_intercept = 1;
                    st->stack = TINYCPLAT_CC_STACK_OWN;
                    st->evidence |= 8ull;
                }
            }
            if (!st->boundary_intercept) {
                st->stack = TINYCPLAT_CC_STACK_VENDOR;
                st->reason = TINYCPLAT_CC_REASON_OK;
                st->reason_text =
                    "a realm manager answers, but this "
                    "library's interception station could "
                    "not be verified in front of this "
                    "program's calls to it";
            }
            return 0;
        }
        refused = (rc != TINYCSEC_E_NO_RMM);
    }

    /* Second: the secure world. */
    {
        uint32_t caps = 0;
        uint32_t src = tinycsec_optee_exchange_capabilities(
            &caps);

        if (src == TINYCSEC_OPTEE_RETURN_OK) {
            const struct tinycsec_component_info *comp =
                tinycsec_component();

            st->evidence |= 4ull; /* a secure-world
                                   * component answered */
            st->tech = TINYCPLAT_CC_TZ;
            st->can_run = 1;
            st->can_measure = 0;
            st->host_events = 0;
            st->exec_form = TINYCPLAT_CC_EXEC_LOCAL;
            st->reason = TINYCPLAT_CC_REASON_NO_MEASURE;
            st->reason_text =
                "a secure-world component answers and can "
                "be adopted, but this face has no image "
                "measurement for it";
            if (comp && comp->ready) {
                st->boundary_intercept = 1;
                st->stack = TINYCPLAT_CC_STACK_OWN;
                st->evidence |= 8ull;
            } else {
                st->boundary_intercept = 0;
                st->stack = TINYCPLAT_CC_STACK_VENDOR;
            }
            return 0;
        }
    }

    if (refused) {
        cc_status_none(st, TINYCPLAT_CC_REASON_STACK_REFUSED,
                       "a manager stack answered, but "
                       "refused the probe");
        return 0;
    }
    cc_status_none(st, TINYCPLAT_CC_REASON_NO_STACK,
                   "no realm manager and no secure-world "
                   "component answers on this machine");
    return 0;
}

/* ------------------------------------------------------------------ */
/* Loading, running, teardown                                          */

/* RMI_PSCI_COMPLETE: a face constant with no wrapper; issued
 * the way the wrappers issue theirs. */
static int cc_psci_complete(uint64_t rec, uint64_t status)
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

/* Take down whatever of the realm exists, by the stage the
 * handle recorded; every step best-effort, through the
 * station. */
static void cc_teardown(struct tinycplat_cc *cc)
{
    struct cc_rmi_io io;
    struct cc_sro_stock stock;
    uint64_t res[4];
    uint64_t pool = cc->pool_base;
    uint64_t n = cc->image_granules;
    int stage = cc->realm.stage;
    int lvl;

    if (stage == TINYCSEC_REALM_EMPTY || pool == 0)
        return;
    io.ctx = 0;
    io.call = cc_io_station_call;
    cc_stock_init(&stock, pool, n);

    if (stage == TINYCSEC_REALM_ACTIVE) {
        uint64_t st0 = cc_station_call(CC_RMI_REALM_TERMINATE,
                                       cc->realm.rd, 0, 0, 0,
                                       0);
        if (st0 != 0 && cc->last_error == 0)
            cc->last_error = (int32_t)st0;
    }
    if (stage >= TINYCSEC_REALM_REC_READY)
        (void)cc_sro_drive(&io, &stock, TINYCSEC_RMI_REC_DESTROY,
                           cc->realm.rec, 0, 0, 0, 0, res);
    if (stage >= TINYCSEC_REALM_POPULATED) {
        uint64_t ub = 0;

        while (ub < n * CC_GRAN) {
            int rc = cc_sro_drive(&io, &stock,
                                  TINYCSEC_RMI_RTT_DATA_UNMAP,
                                  cc->realm.rd, ub,
                                  n * CC_GRAN, 0, 0, res);
            if (rc != 0)
                break;
            if (res[1] <= ub || res[1] > n * CC_GRAN)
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
        for (ipa = 0; ipa < n * CC_GRAN; ipa += 0x200000)
            (void)cc_sro_drive(&io, &stock,
                               TINYCSEC_RMI_RTT_DESTROY,
                               cc->realm.rd, ipa, 3,
                               0, 0, res);
        for (lvl = 2; lvl >= 1; lvl--)
            (void)cc_sro_drive(&io, &stock,
                               TINYCSEC_RMI_RTT_DESTROY,
                               cc->realm.rd, 0, (uint64_t)lvl,
                               0, 0, res);
        (void)cc_sro_drive(&io, &stock,
                           TINYCSEC_RMI_REALM_DESTROY,
                           cc->realm.rd, 0, 0, 0, 0, res);
    }
    if (stage >= TINYCSEC_REALM_DELEGATED)
        (void)cc_range_drive(&io, &stock,
                             TINYCSEC_RMI_GRANULE_RANGE_UNDELEGATE,
                             pool, pool + cc_delegated(n) * CC_GRAN);
    cc->realm.stage = TINYCSEC_REALM_EMPTY;
}

static int cc_cca_load(const struct tinycplat_cc_image *img,
                       struct tinycplat_cc *cc)
{
    struct cc_rmi_io io;
    struct cc_sro_stock stock;
    struct tinycsec_rmi_realm_params *params;
    struct tinycsec_rmi_rec_params *rec_params;
    uint64_t res[4];
    uint64_t pool, n, i;
    int rc;

    if (!img->primary || img->primary_len == 0)
        return TINYCPLAT_CC_E_INVAL;
    if ((uint64_t)(unsigned long)img->primary & (CC_GRAN - 1))
        return TINYCPLAT_CC_E_INVAL; /* the manager copies
                                      * whole granules from
                                      * the source address */
    n = (img->primary_len + CC_GRAN - 1) / CC_GRAN;
    if (img->mem_size != 0 && img->mem_size != n * CC_GRAN)
        return TINYCPLAT_CC_E_INVAL; /* this sequence's realm
                                      * memory is the image */

    if (cc->opts.pool_base) {
        if (cc->opts.pool_size < cc_pool_span(n))
            return TINYCPLAT_CC_E_INVAL;
        pool = cc->opts.pool_base;
    } else {
        if (n > CC_BUILTIN_MAX_IMG)
            return TINYCPLAT_CC_E_INVAL;
        pool = (uint64_t)(unsigned long)cc_pool_builtin;
    }
    if (pool & (CC_GRAN - 1))
        return TINYCPLAT_CC_E_INVAL;

    if (cc_station_install() != 0) {
        cc->last_error = TINYCPLAT_CC_E_NOSTACK;
        return TINYCPLAT_CC_E_NOSTACK;
    }
    if (!cc_feat_valid) {
        uint64_t v = 0;

        if (tinycsec_rmi_features(0, &v) == 0) {
            cc_feat0 = v;
            cc_feat_valid = 1;
        }
    }

    params = (struct tinycsec_rmi_realm_params *)
        (((uint64_t)(unsigned long)cc->params_raw + 0xfff) &
         ~0xfffull);
    rec_params = (struct tinycsec_rmi_rec_params *)
        (((uint64_t)(unsigned long)cc->rec_params_raw + 0xfff) &
         ~0xfffull);

    cc_memset(&cc->realm, 0, sizeof cc->realm);
    cc->pool_base = pool;
    cc->pool_delegated = 0;
    cc->image_granules = n;
    cc->fw_reg = cc_station_reg;
    cc->realm.rd = pool;
    cc->realm.rtt_base = pool + CC_GRAN;
    cc->realm.rec = pool + (n + 2) * CC_GRAN;

    io.ctx = 0;
    io.call = cc_io_station_call;
    cc_stock_init(&stock, pool, n);

    cc_memset((void *)(unsigned long)pool, 0,
           (size_t)(cc_delegated(n) * CC_GRAN));
    rc = cc_range_drive(&io, &stock,
                        TINYCSEC_RMI_GRANULE_RANGE_DELEGATE,
                        pool, pool + cc_delegated(n) * CC_GRAN);
    if (rc != 0)
        goto fail;
    cc->realm.stage = TINYCSEC_REALM_DELEGATED;
    cc->pool_delegated = cc_delegated(n);

    cc_memset(params, 0, sizeof(*params));
    params->s2sz = 40; /* the realm IPA width this sequence
                        * is proven with */
    params->algorithm = 0;
    params->rtt_base = cc->realm.rtt_base;
    params->rtt_level_start = 0;
    params->rtt_num_start = 1;
    params->vmid = (uint16_t)cc->opts.cca_vmid;
    params->num_bps = (uint32_t)((cc_feat0 >> 14) & 0x3f);
    params->num_wps = (uint32_t)((cc_feat0 >> 20) & 0x3f);
    rc = cc_sro_drive(&io, &stock, TINYCSEC_RMI_REALM_CREATE,
                      cc->realm.rd, (uint64_t)(unsigned long)params,
                      0, 0, 0, res);
    if (rc != 0)
        goto fail;
    cc->realm.stage = TINYCSEC_REALM_CREATED;

    for (;;) {
        rc = cc_sro_drive(&io, &stock,
                          TINYCSEC_RMI_RTT_INIT_RIPAS,
                          cc->realm.rd, 0, n * CC_GRAN, 0, 0,
                          res);
        if (rc == 0)
            break;
        if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
            int rc2 = cc_rtt_fix(&io, &stock, cc->realm.rd,
                                 0, rc);
            if (rc2 != 0) {
                rc = rc2;
                goto fail;
            }
            continue;
        }
        goto fail;
    }
    for (i = 0; i < n; i++) {
        for (;;) {
            rc = cc_sro_drive(
                &io, &stock, TINYCSEC_RMI_DATA_CREATE,
                cc->realm.rd, pool + (2 + i) * CC_GRAN,
                i * CC_GRAN,
                (uint64_t)(unsigned long)img->primary +
                    i * CC_GRAN,
                1 /* measure */, res);
            if (rc == 0)
                break;
            if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                int rc2 = cc_rtt_fix(&io, &stock,
                                     cc->realm.rd,
                                     i * CC_GRAN, rc);
                if (rc2 != 0) {
                    rc = rc2;
                    goto fail;
                }
                continue;
            }
            goto fail;
        }
    }
    cc->realm.stage = TINYCSEC_REALM_POPULATED;

    cc_memset(rec_params, 0, sizeof(*rec_params));
    rec_params->flags = 1; /* runnable */
    rec_params->mpidr = 0;
    rec_params->pc = img->entry;
    cc_memcpy(rec_params->gprs, img->entry_gprs,
              sizeof rec_params->gprs);
    rc = cc_sro_drive(&io, &stock, TINYCSEC_RMI_REC_CREATE,
                      cc->realm.rd, cc->realm.rec,
                      (uint64_t)(unsigned long)rec_params, 0,
                      0, res);
    if (rc != 0)
        goto fail;
    cc->realm.stage = TINYCSEC_REALM_REC_READY;

    rc = cc_sro_drive(&io, &stock, TINYCSEC_RMI_REALM_ACTIVATE,
                      cc->realm.rd, 0, 0, 0, 0, res);
    if (rc != 0)
        goto fail;
    cc->realm.stage = TINYCSEC_REALM_ACTIVE;
    cc->loaded = 1;
    return 0;

fail:
    cc->last_error = rc;
    cc_teardown(cc);
    return rc;
}

int tinycplat_cc_load(const struct tinycplat_cc_image *img,
                      const struct tinycplat_cc_options *opts,
                      struct tinycplat_cc *cc)
{
    struct tinycplat_cc_status st;
    uint32_t want;
    int rc;

    if (!img || !cc)
        return TINYCPLAT_CC_E_INVAL;
    if (cc->loaded)
        return TINYCPLAT_CC_E_STATE;
    cc_memset(&cc->opts, 0, sizeof cc->opts);
    if (opts)
        cc_memcpy(&cc->opts, opts, sizeof cc->opts);
    if (cc->opts.flags != 0)
        return TINYCPLAT_CC_E_INVAL;
    /* Values for a technology this CPU cannot select are
     * not silently accepted. */
    if (cc->opts.sev_policy != 0 || cc->opts.sev_entry_rsp != 0 ||
        cc->opts.sev_entry_cr3 != 0 ||
        cc->opts.sev_handler != NULL ||
        cc->opts.sev_backend != NULL)
        return TINYCPLAT_CC_E_INVAL;

    (void)tinycplat_cc_detect(&st);
    cc_memcpy(&cc->status, &st, sizeof st);
    want = cc->opts.tech ? cc->opts.tech : st.tech;
    if (cc->opts.tech && cc->opts.tech != st.tech) {
        cc->last_error = TINYCPLAT_CC_E_NOSTACK;
        return TINYCPLAT_CC_E_NOSTACK;
    }

    switch (want) {
    case TINYCPLAT_CC_CCA:
        if (!st.can_run) {
            cc->last_error = TINYCPLAT_CC_E_NOSTACK;
            return TINYCPLAT_CC_E_NOSTACK;
        }
        rc = cc_cca_load(img, cc);
        if (rc == 0)
            cc_memcpy(&cc->status, &st, sizeof st);
        return rc;
    case TINYCPLAT_CC_TZ: {
        const struct tinycsec_component_info *comp =
            tinycsec_component();

        if (!comp || !comp->ready) {
            cc->last_error = TINYCPLAT_CC_E_NOSEAT;
            return TINYCPLAT_CC_E_NOSEAT;
        }
        cc->loaded = 1; /* adopted; nothing was built here */
        return 0;
    }
    default:
        cc->last_error = TINYCPLAT_CC_E_NOSTACK;
        return TINYCPLAT_CC_E_NOSTACK;
    }
}

int tinycplat_cc_run(struct tinycplat_cc *cc)
{
    struct tinycsec_rmi_rec_run *run;
    int guard = 0;

    if (!cc)
        return TINYCPLAT_CC_E_INVAL;
    if (!cc->loaded)
        return TINYCPLAT_CC_E_STATE;
    if (cc->status.tech != TINYCPLAT_CC_CCA)
        return TINYCPLAT_CC_E_STATE; /* an adopted component
                                      * runs on its own */

    run = (struct tinycsec_rmi_rec_run *)
        (((uint64_t)(unsigned long)cc->run_raw + 0xfff) &
         ~0xfffull);
    cc_memset(run, 0, sizeof(*run));
    for (;;) {
        uint64_t st0 = cc_station_call(TINYCSEC_RMI_REC_ENTER,
                                       cc->realm.rec,
                                       (uint64_t)(unsigned long)run,
                                       0, 0, 0);

        if (st0 != 0) {
            cc->last_error = (int32_t)st0;
            cc->last_exit_reason = run->exit.exit_reason;
            cc->last_esr = run->exit.esr;
            return TINYCPLAT_CC_E_EXIT;
        }
        if (cc->opts.cca_on_exit) {
            int d = cc->opts.cca_on_exit(run, cc->opts.cca_ctx);

            if (d == TINYCPLAT_CC_EXIT_STOP)
                return 0;
        }
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_HOST_CALL) {
            if (cc->measurement_len == 0) {
                int i, any = 0;

                for (i = 4; i < 12; i++)
                    if (run->exit.gprs[i] != 0)
                        any = 1;
                if (any) {
                    uint64_t *m = (uint64_t *)cc->measurement;

                    for (i = 0; i < 8; i++)
                        m[i] = run->exit.gprs[4 + i];
                    cc->measurement_len = 64;
                }
            }
            cc_memset(&run->enter, 0, sizeof(run->enter));
            if (++guard > 1024) {
                cc->last_error = TINYCPLAT_CC_E_EXIT;
                return TINYCPLAT_CC_E_EXIT;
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
            rc = cc_psci_complete(cc->realm.rec, 0);
            if (rc != 0)
                cc->last_error = rc;
            return rc;
        }
        cc->last_exit_reason = run->exit.exit_reason;
        cc->last_esr = run->exit.esr;
        cc->last_error = TINYCPLAT_CC_E_EXIT;
        return TINYCPLAT_CC_E_EXIT;
    }
}

int tinycplat_cc_destroy(struct tinycplat_cc *cc)
{
    if (!cc)
        return TINYCPLAT_CC_E_INVAL;
    if (!cc->loaded)
        return 0;
    if (cc->status.tech == TINYCPLAT_CC_CCA)
        cc_teardown(cc);
    cc->loaded = 0;
    return 0;
}
