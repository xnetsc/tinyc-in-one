/* fwenvpay - the normal-world payload for the round-178
 * firmware-environment construction check.
 *
 * One payload, two positions: it is the BL33 of the
 * round-165 hand-assembled reference chain (TF-A FIP,
 * built exactly as run_cca_realm.sh builds it) and the
 * payload component handed to the construction face in
 * tinycplat-fwenv.h.  What it does is the round-165/170
 * client sequence, cut to one realm: activate the RMM,
 * ask its version, build a realm through the lower face
 * (the round-165 leg's 2.0 sequence over raw SMC), run
 * the measurement guest, read the initial measurement
 * out of its host call, tear everything down.
 *
 * Both boots run the same bytes; the script compares the
 * printed measurement word for word - equality is the
 * evidence that the constructed environment is equivalent
 * to the hand-assembled one.  The realm mechanics below
 * are cceasy.c's leg B, unchanged apart from the markers.
 */

#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"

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

#define POOL2 0x82000000ull
#define IMG2  0x83000000ull
#define POOL_GRANULES 44
#define STOCK_INDEX 12
#define STOCK_GRANULES 32
#define USTOCK_OFF 0x100000
#define REC_INDEX 6

#define REALM_IPA_BITS 40
#define REALM_IMG_SIZE 0x4000ull
#define RSI_REV_2_0 ((2u << 16) | 0u)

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
        tinycplat_puts("FWENVPAY-FAIL ");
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
/* The round-165 leg's 2.0 driver and construction sequence,        */
/* over raw SMC (cceasy.c leg B).                                   */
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

/* ---------------------------------------------------------------- */

int main(void)
{
    static unsigned char params_raw[0x2000];
    static unsigned char rec_params_raw[0x2000];
    static unsigned char run_raw[0x4000];
    static struct tinycsec_realm realm;
    struct tinycsec_rmi_realm_params *params =
        (struct tinycsec_rmi_realm_params *)
        (((uint64_t)params_raw + 0xfff) & ~0xfffull);
    struct tinycsec_rmi_rec_params *rec_params =
        (struct tinycsec_rmi_rec_params *)
        (((uint64_t)rec_params_raw + 0xfff) & ~0xfffull);
    struct tinycsec_rmi_rec_run *run =
        (struct tinycsec_rmi_rec_run *)
        (((uint64_t)run_raw + 0xfff) & ~0xfffull);
    struct rmi_io io;
    struct sro_stock stock;
    uint64_t res[4];
    uint64_t rim[8];
    uint32_t state = 0, lower = 0, higher = 0;
    uint64_t value = 0, ub;
    int rc, i, lvl, guard = 0;

    tinycplat_console_bringup(0);
    tinycplat_puts("FWENVPAY-BOOT\n");
    check(realm_image_size == REALM_IMG_SIZE,
          "realm image is four granules");

    rc = tinycsec_rmi_rmm_state_get(&state);
    check(rc == 0, "RMM state readable");
    if (state == TINYCSEC_RMI_RMM_STATE_INIT) {
        rc = tinycsec_rmi_rmm_activate();
        check(rc == 0, "RMM activates");
    }
    tinycplat_puts("FWENVPAY-ACTIVATED\n");

    /* The round-165 evidence in its own form: the version
     * question, answered by the resident RMM. */
    rc = tinycsec_rmi_version(RSI_REV_2_0, &lower, &higher);
    check(rc == 0, "RMI_VERSION answered");
    putx("FWENVPAY-RMM-VERSION-LOWER ", lower);
    check(TINYCSEC_RMI_VERSION_MAJOR(lower) == 2,
          "RMM interface is 2.x");

    rc = tinycsec_rmi_features(0, &value);
    rmi_feat0 = value;
    check(rc == 0, "RMI_FEATURES answered");

    /* Build and run the one realm. */
    memcpy((void *)IMG2, realm_image, REALM_IMG_SIZE);
    rc = realm_setup2(&realm, POOL2, IMG2, params, rec_params);
    check(rc == 0 && realm.stage == TINYCSEC_REALM_ACTIVE,
          "setup completes");

    for (i = 0; i < 8; i++)
        rim[i] = 0;
    memset(run, 0, sizeof(*run));
    for (;;) {
        rc = tinycsec_rmi_rec_enter(realm.rec, run);
        check(rc == 0, "enter returns success");
        if (rc != 0)
            break;
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_HOST_CALL) {
            for (i = 0; i < 8; i++)
                rim[i] = run->exit.gprs[4 + i];
            memset(&run->enter, 0, sizeof(run->enter));
            if (++guard > 8) {
                check(0, "run guard");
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
            check(rc == 0, "run ends by PSCI");
            break;
        }
        check(0, "run: unexpected exit");
        break;
    }
    tinycplat_puts("FWENVPAY-REALM-RUN-OK\n");
    for (i = 0; i < 8; i++) {
        tinycplat_puts("FWENV rim[");
        tinycplat_print_dec(i);
        tinycplat_puts("]=");
        tinycplat_print_hex(rim[i]);
        tinycplat_puts("\n");
    }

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
        check(t.x[0] == 0, "terminate");
    }
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REC_DESTROY,
                   realm.rec, 0, 0, 0, 0, res);
    check(rc == 0, "REC destroyed");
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
    check(rc == 0, "data unmapped");
    for (lvl = 3; lvl >= 1; lvl--) {
        rc = sro_drive(&io, &stock, TINYCSEC_RMI_RTT_DESTROY,
                       realm.rd, 0, (uint64_t)lvl, 0, 0, res);
        if (rc != 0)
            break;
    }
    check(rc == 0, "tables destroyed");
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REALM_DESTROY,
                   realm.rd, 0, 0, 0, 0, res);
    check(rc == 0, "realm destroyed");
    rc = tinycsec_rmi_granule_range_undelegate(
        POOL2, POOL2 + POOL_GRANULES * GRAN);
    check(rc == 0, "pool undelegated");

    tinycplat_puts("FWENVPAY-TEARDOWN-OK\n");
    if (!failures)
        tinycplat_puts("FWENVPAY-OK\n");
    system_off();
    return 0;
}
