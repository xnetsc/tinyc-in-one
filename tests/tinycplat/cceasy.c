/* cceasy.c - the round-170 convenience leg: the
 * confidential-computing convenience face (tinycplat-cc.h)
 * against the resident RMM of the round-165 chain (TF-A
 * with RME, TF-RMM, this payload as BL33).
 *
 * Leg A is the convenience face alone: one detect call
 * (the CCA conclusion, every field true), one load call
 * (the realm built and activated), one run call (the guest
 * runs, its host call transits the caller's exit hook, its
 * measurement lands in the handle), one destroy call.
 *
 * Leg B builds the same image a second time by hand
 * through the lower face - the 2.0 sequence the round-165
 * leg drives (range delegation, creation, RIPAS, measured
 * data creation, REC creation, activation; raw SMC, no
 * station) - runs it the same way, and reads the realm's
 * own measurement report out of its host call.  The two
 * measurements must agree byte for byte: the convenience
 * layer measured what the lower face measures.
 *
 * Exit is PSCI SYSTEM_OFF through TF-A.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycplat-cc.h"

#include "cceasy-image.h" /* generated: the realm image */

void *memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = (unsigned char)c;
    return dst;
}

void *memcpy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = s[i];
    return dst;
}

#define GRAN 0x1000ull

/* Leg A's image staging (leg B has its own pool + staging,
 * at the round-165 leg's addresses). */
#define IMG1  0x81000000ull
#define POOL2 0x82000000ull
#define IMG2  0x83000000ull
#define POOL_GRANULES 44
#define STOCK_INDEX 12
#define STOCK_GRANULES 32
#define USTOCK_OFF 0x100000
#define REC_INDEX 6

#define REALM_IPA_BITS 40
#define REALM_IMG_SIZE 0x4000ull
#define HC_MARKER 0x5253494F4Bull
#define RSI_REV_1_1 ((1u << 16) | 1u)

static uint64_t rmi_feat0;

extern char __bss_start[];
extern char _end[];

static int failures;

void host_boot(void)
{
    char *p;

    for (p = __bss_start; p < _end; ++p)
        *p = 0;
    (void)main();
    for (;;) { }
}

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("CCEASY-FAIL ");
        tinycplat_puts(what);
        tinycplat_puts("\n");
        failures++;
    }
}

static void putx(const char *label, uint64_t v)
{
    tinycplat_puts(label);
    tinycplat_print_hex(v);
    tinycplat_puts("\n");
}

static void system_off(void)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = 0x84000008u; /* PSCI_SYSTEM_OFF */
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    for (;;) { }
}

/* ---------------------------------------------------------------- */
/* Leg A: the convenience face                                     */
/* ---------------------------------------------------------------- */

static struct {
    int exits, host_calls, psci_exits;
    uint64_t gprs[4];
} hook_rec;

static int cc_hook(struct tinycsec_rmi_rec_run *run, void *ctx)
{
    int i;

    (void)ctx;
    hook_rec.exits++;
    if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_HOST_CALL) {
        hook_rec.host_calls++;
        for (i = 0; i < 4; i++)
            hook_rec.gprs[i] = run->exit.gprs[i];
    }
    if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_PSCI)
        hook_rec.psci_exits++;
    return TINYCPLAT_CC_EXIT_CONTINUE;
}

static struct tinycplat_cc cc_handle;
static uint64_t rim_a[8];

static void leg_a(void)
{
    struct tinycplat_cc_status st;
    struct tinycplat_cc_image img;
    struct tinycplat_cc_options opts;
    int rc, i;

    rc = tinycplat_cc_detect(&st);
    check(rc == 0, "detect returns a conclusion");
    putx("CCEASY detect tech=", st.tech);
    putx("CCEASY detect evidence=", st.evidence);
    check(st.tech == TINYCPLAT_CC_CCA, "detect selects CCA");
    check(st.can_run == 1, "detect can_run");
    check(st.can_measure == 1, "detect can_measure");
    check(st.host_events == 1, "detect host_events");
    check(st.boundary_intercept == 1, "detect boundary");
    check(st.stack == TINYCPLAT_CC_STACK_OWN, "detect stack own");
    check(st.exec_form == TINYCPLAT_CC_EXEC_LOCAL,
          "detect exec local");
    check(st.reason == TINYCPLAT_CC_REASON_OK, "detect reason ok");
    if (!failures)
        tinycplat_puts("CCEASY-DETECT-OK\n");

    memcpy((void *)IMG1, realm_image, REALM_IMG_SIZE);

    memset(&img, 0, sizeof img);
    img.primary = (const uint8_t *)IMG1;
    img.primary_len = REALM_IMG_SIZE;
    memset(&opts, 0, sizeof opts);
    opts.cca_on_exit = cc_hook;
    memset(&cc_handle, 0, sizeof cc_handle);
    memset(&hook_rec, 0, sizeof hook_rec);

    rc = tinycplat_cc_load(&img, &opts, &cc_handle);
    if (rc != 0)
        putx("CCEASY load rc=", (uint64_t)(int64_t)rc);
    check(rc == 0, "cc load succeeds");
    check(cc_handle.loaded == 1, "handle holds the workload");
    check(cc_handle.status.tech == TINYCPLAT_CC_CCA,
          "handle status is the CCA conclusion");
    if (!failures)
        tinycplat_puts("CCEASY-LOAD-OK\n");

    rc = tinycplat_cc_run(&cc_handle);
    if (rc != 0)
        putx("CCEASY run rc=", (uint64_t)(int64_t)rc);
    check(rc == 0, "cc run completes");
    check(hook_rec.host_calls == 1, "hook saw the host call");
    check(hook_rec.psci_exits == 1, "hook saw the PSCI exit");
    check(hook_rec.gprs[0] == 0, "guest RSI_VERSION status");
    check(hook_rec.gprs[1] == RSI_REV_1_1 &&
              hook_rec.gprs[2] == RSI_REV_1_1,
          "guest RSI_VERSION reports 1.1");
    check(hook_rec.gprs[3] == HC_MARKER, "guest marker arrived");
    check(cc_handle.measurement_len == 64,
          "handle carries the 64-byte measurement");
    for (i = 0; i < 8; i++)
        rim_a[i] = ((const uint64_t *)cc_handle.measurement)[i];
    putx("CCEASY rim[0]=", rim_a[0]);
    putx("CCEASY rim[1]=", rim_a[1]);
    if (!failures)
        tinycplat_puts("CCEASY-RUN-OK\n");

    rc = tinycplat_cc_destroy(&cc_handle);
    check(rc == 0 && cc_handle.loaded == 0, "cc destroy");
    if (!failures)
        tinycplat_puts("CCEASY-DESTROY-OK\n");
}

/* ---------------------------------------------------------------- */
/* Leg B: the same image through the lower face, by hand.          */
/* The 2.0 stateful-operation driver and the construction          */
/* sequence are the round-165 leg's, over raw SMC.                 */
/* ---------------------------------------------------------------- */

/* RMI_PSCI_COMPLETE goes through the library wrapper
 * (tinycsec_rmi_psci_complete). */

struct rmi_io {
    void *ctx;
    void (*call)(void *ctx, uint64_t fid, uint64_t x1,
                 uint64_t x2, uint64_t x3, uint64_t x4,
                 uint64_t x5, uint64_t res[4]);
};

struct sro_stock {
    uint64_t list, dnext, dend, unext, uend;
};

static void io_direct_call(void *ctx, uint64_t fid, uint64_t x1,
                           uint64_t x2, uint64_t x3, uint64_t x4,
                           uint64_t x5, uint64_t res[4])
{
    struct tinycvirt_a64_smc_args a;

    (void)ctx;
    memset(&a, 0, sizeof(a));
    a.x[0] = fid;
    a.x[1] = x1;
    a.x[2] = x2;
    a.x[3] = x3;
    a.x[4] = x4;
    a.x[5] = x5;
    tinycvirt_a64_smc_call(&a);
    if (a.x[0] == ~0ull) {
        res[0] = (uint64_t)TINYCSEC_E_NO_RMM;
        res[1] = res[2] = res[3] = 0;
        return;
    }
    res[0] = a.x[0];
    res[1] = a.x[1];
    res[2] = a.x[2];
    res[3] = a.x[3];
}

static int sro_drive(struct rmi_io *io, struct sro_stock *stock,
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
        if (mem == 1) {
            uint64_t req = res[2];
            uint64_t blk = req & 3;
            uint64_t cnt = (req >> 2) & 0x3fff;
            uint64_t mstate = (req >> 17) & 3;
            uint64_t base;
            uint64_t *listp = (uint64_t *)stock->list;

            if (blk != 0 || cnt == 0)
                return -90;
            if (mstate == 1) {
                if (stock->unext + cnt * GRAN > stock->uend)
                    return -91;
                base = stock->unext;
                stock->unext += cnt * GRAN;
            } else {
                if (stock->dnext + cnt * GRAN > stock->dend)
                    return -91;
                base = stock->dnext;
                stock->dnext += cnt * GRAN;
            }
            listp[0] = base | (cnt << 2) |
                       ((mstate == 1 ? 1ull : 0ull) << 62);
            io->call(io->ctx, TINYCSEC_RMI_OP_MEM_DONATE, handle,
                     stock->list, 1, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_DONATE;
            continue;
        }
        if (mem == 2) {
            io->call(io->ctx, TINYCSEC_RMI_OP_MEM_RECLAIM, handle,
                     stock->list, 512, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_RECLAIM;
            continue;
        }
        io->call(io->ctx, TINYCSEC_RMI_OP_CONTINUE, handle, 0, 0,
                 0, 0, res);
        last_fid = TINYCSEC_RMI_OP_CONTINUE;
    }
    return -92;
}

static unsigned char sro_list_raw[0x2000];

static void stock_init(struct sro_stock *stock, uint64_t pool)
{
    stock->list = ((uint64_t)sro_list_raw + 0xfff) & ~0xfffull;
    stock->dnext = pool + STOCK_INDEX * GRAN;
    stock->dend = pool + POOL_GRANULES * GRAN;
    stock->unext = pool + USTOCK_OFF;
    stock->uend = pool + USTOCK_OFF + STOCK_GRANULES * GRAN;
}

static int realm_setup2(struct tinycsec_realm *realm,
                        uint64_t pool, uint64_t img,
                        struct tinycsec_rmi_realm_params *params,
                        struct tinycsec_rmi_rec_params *rec_params)
{
    struct rmi_io io;
    struct sro_stock stock;
    uint64_t res[4];
    uint64_t rd = pool, rtt = pool + GRAN;
    uint64_t rec = pool + REC_INDEX * GRAN;
    uint64_t i;
    int rc;

    io.ctx = 0;
    io.call = io_direct_call;
    stock_init(&stock, pool);
    memset((void *)pool, 0, POOL_GRANULES * GRAN);
    rc = tinycsec_rmi_granule_range_delegate(
        pool, pool + POOL_GRANULES * GRAN);
    if (rc != 0)
        return rc;
    memset(params, 0, sizeof(*params));
    params->s2sz = REALM_IPA_BITS;
    params->algorithm = 0;
    params->rtt_base = rtt;
    params->rtt_level_start = 0;
    params->rtt_num_start = 1;
    params->vmid = 0;
    params->num_bps = (uint32_t)((rmi_feat0 >> 14) & 0x3f);
    params->num_wps = (uint32_t)((rmi_feat0 >> 20) & 0x3f);
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REALM_CREATE, rd,
                   (uint64_t)params, 0, 0, 0, res);
    if (rc != 0)
        return rc;
    {
        uint64_t spare = pool + 7 * GRAN;

        for (;;) {
            rc = sro_drive(&io, &stock,
                           TINYCSEC_RMI_RTT_INIT_RIPAS, rd, 0,
                           REALM_IMG_SIZE, 0, 0, res);
            if (rc == 0)
                break;
            if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT &&
                spare < pool + STOCK_INDEX * GRAN) {
                int rc2 = sro_drive(
                    &io, &stock, TINYCSEC_RMI_RTT_CREATE, rd,
                    spare, 0, ((rc >> 8) & 0xff) + 1, 0, res);
                if (rc2 != 0)
                    return rc2;
                spare += GRAN;
                continue;
            }
            return rc;
        }
        for (i = 0; i < REALM_IMG_SIZE / GRAN; i++) {
            for (;;) {
                rc = sro_drive(&io, &stock,
                               TINYCSEC_RMI_DATA_CREATE, rd,
                               pool + (2 + i) * GRAN, i * GRAN,
                               img + i * GRAN, 1, res);
                if (rc == 0)
                    break;
                if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT &&
                    spare < pool + STOCK_INDEX * GRAN) {
                    int rc2 = sro_drive(
                        &io, &stock, TINYCSEC_RMI_RTT_CREATE,
                        rd, spare, i * GRAN,
                        ((rc >> 8) & 0xff) + 1, 0, res);
                    if (rc2 != 0)
                        return rc2;
                    spare += GRAN;
                    continue;
                }
                return rc;
            }
        }
    }
    memset(rec_params, 0, sizeof(*rec_params));
    rec_params->flags = 1;
    rec_params->mpidr = 0;
    rec_params->pc = 0;
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REC_CREATE, rd, rec,
                   (uint64_t)rec_params, 0, 0, res);
    if (rc != 0)
        return rc;
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REALM_ACTIVATE, rd,
                   0, 0, 0, 0, res);
    if (rc != 0)
        return rc;
    realm->rd = rd;
    realm->rtt_base = rtt;
    realm->rec = rec;
    realm->stage = TINYCSEC_REALM_ACTIVE;
    return 0;
}

static uint64_t rim_b[8];

static void leg_b(struct tinycsec_rmi_realm_params *params,
                  struct tinycsec_rmi_rec_params *rec_params,
                  struct tinycsec_rmi_rec_run *run)
{
    static struct tinycsec_realm realm;
    struct rmi_io io;
    struct sro_stock stock;
    uint64_t res[4];
    uint64_t ub;
    int rc, i, lvl, guard = 0, same = 1;

    memcpy((void *)IMG2, realm_image, REALM_IMG_SIZE);
    rc = realm_setup2(&realm, POOL2, IMG2, params, rec_params);
    check(rc == 0 && realm.stage == TINYCSEC_REALM_ACTIVE,
          "direct setup completes");

    memset(run, 0, sizeof(*run));
    for (;;) {
        rc = tinycsec_rmi_rec_enter(realm.rec, run);
        check(rc == 0, "direct enter returns success");
        if (rc != 0)
            break;
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_HOST_CALL) {
            for (i = 0; i < 8; i++)
                rim_b[i] = run->exit.gprs[4 + i];
            memset(&run->enter, 0, sizeof(run->enter));
            if (++guard > 8) {
                check(0, "direct run guard");
                break;
            }
            continue;
        }
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_PSCI) {
            uint64_t fid = run->exit.gprs[0];

            if (fid == 0x84000002u || fid == 0x84000008u ||
                fid == 0x84000009u)
                rc = 0;
            else
                rc = tinycsec_rmi_psci_complete(realm.rec, 0);
            check(rc == 0, "direct run ends by PSCI");
            break;
        }
        check(0, "direct run: unexpected exit");
        break;
    }
    putx("CCEASY direct rim[0]=", rim_b[0]);
    for (i = 0; i < 8; i++)
        if (rim_b[i] != rim_a[i])
            same = 0;
    check(same, "measurements agree byte for byte");
    if (same)
        tinycplat_puts("CCEASY-MEASURE-MATCH\n");

    /* Teardown, the 2.0 lifecycle spelled out. */
    io.ctx = 0;
    io.call = io_direct_call;
    stock_init(&stock, POOL2);
    {
        struct tinycvirt_a64_smc_args t;
        int j;

        for (j = 0; j < 8; j++)
            t.x[j] = 0;
        t.x[0] = 0xC4000201u; /* RMI_REALM_TERMINATE */
        t.x[1] = realm.rd;
        tinycvirt_a64_smc_call(&t);
        check(t.x[0] == 0, "direct terminate");
    }
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REC_DESTROY,
                   realm.rec, 0, 0, 0, 0, res);
    check(rc == 0, "direct REC destroyed");
    ub = 0;
    rc = 0;
    while (ub < REALM_IMG_SIZE) {
        rc = sro_drive(&io, &stock, TINYCSEC_RMI_RTT_DATA_UNMAP,
                       realm.rd, ub, REALM_IMG_SIZE, 0, 0, res);
        if (rc != 0)
            break;
        if (res[1] <= ub || res[1] > REALM_IMG_SIZE)
            break;
        ub = res[1];
    }
    check(rc == 0, "direct data unmapped");
    for (lvl = 3; lvl >= 1; lvl--) {
        rc = sro_drive(&io, &stock, TINYCSEC_RMI_RTT_DESTROY,
                       realm.rd, 0, (uint64_t)lvl, 0, 0, res);
        if (rc != 0)
            break;
    }
    check(rc == 0, "direct tables destroyed");
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REALM_DESTROY,
                   realm.rd, 0, 0, 0, 0, res);
    check(rc == 0, "direct realm destroyed");
    rc = tinycsec_rmi_granule_range_undelegate(
        POOL2, POOL2 + POOL_GRANULES * GRAN);
    check(rc == 0, "direct pool undelegated");
    if (!failures)
        tinycplat_puts("CCEASY-DIRECT-OK\n");
}

/* ---------------------------------------------------------------- */

int main(void)
{
    static unsigned char params_raw[0x2000];
    static unsigned char rec_params_raw[0x2000];
    static unsigned char run_raw[0x4000];
    struct tinycsec_rmi_realm_params *params =
        (struct tinycsec_rmi_realm_params *)
        (((uint64_t)params_raw + 0xfff) & ~0xfffull);
    struct tinycsec_rmi_rec_params *rec_params =
        (struct tinycsec_rmi_rec_params *)
        (((uint64_t)rec_params_raw + 0xfff) & ~0xfffull);
    struct tinycsec_rmi_rec_run *run =
        (struct tinycsec_rmi_rec_run *)
        (((uint64_t)run_raw + 0xfff) & ~0xfffull);
    uint32_t state = 0;
    uint64_t value = 0;
    int rc;

    tinycplat_console_bringup(0);
    tinycplat_puts("CCEASY-BOOT host under TF-A, RMM resident\n");
    check(realm_image_size == REALM_IMG_SIZE,
          "realm image is four granules");

    rc = tinycsec_rmi_rmm_state_get(&state);
    check(rc == 0, "RMM state readable");
    if (state == TINYCSEC_RMI_RMM_STATE_INIT) {
        rc = tinycsec_rmi_rmm_activate();
        check(rc == 0, "RMM activates");
    }
    rc = tinycsec_rmi_features(0, &value);
    rmi_feat0 = value;
    check(rc == 0, "RMI_FEATURES answered");

    leg_a();
    leg_b(params, rec_params, run);

    if (!failures)
        tinycplat_puts("CCEASY-OK\n");
    else
        tinycplat_puts("CCEASY-DONE-WITH-FAILURES\n");
    system_off();
    return 0;
}
