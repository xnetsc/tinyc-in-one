/* ccasvc.c - the ccasvc acceptance payload: a flat program
 * that drives the CCA assistant face (tinyccca.h) through
 * its whole lifecycle against the rig's service-machine
 * double (rig.c) and the real TF-A / TF-RMM chain this
 * payload runs under as BL33, and asserts each step.
 *
 * The program is written the way a program using this face
 * is written: enable the service, create a session on a
 * named realm image, load it in batches, init, run it, read
 * the measurement from the session's status, destroy.
 *
 * Phase A is that sequence, with the framework's counters
 * and a registered watch handler as the witnesses that
 * every management call transited the flat side's
 * interception station.  Phase B is the failure shapes.
 * Phase C builds the same image a second time by hand
 * through the lower face (the round-165 sequence, raw SMC,
 * no station) and runs it the same way: the two
 * measurements must agree byte for byte - the assistant
 * path measured what the direct path measures.
 *
 * Exit is PSCI SYSTEM_OFF through TF-A.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycsecfw.h"
#include "tinyccca.h"
#include "tinycvirt-svc.h"
#include "rig.h"

#include "ccasvc-image.h" /* generated: the realm image */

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

void *memmove(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    unsigned long i;

    if (d == s)
        return dst;
    if (d < s) {
        for (i = 0; i < n; i++)
            d[i] = s[i];
    } else {
        for (i = n; i > 0; i--)
            d[i - 1] = s[i - 1];
    }
    return dst;
}

int memcmp(const void *a, const void *b, unsigned long n)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    unsigned long i;

    for (i = 0; i < n; i++)
        if (x[i] != y[i])
            return x[i] < y[i] ? -1 : 1;
    return 0;
}

#define GRAN 0x1000ull
#define REALM_IMG_SIZE 0x4000ull
#define HC_MARKER 0x5253494F4Bull
#define RSI_REV_1_1 ((1u << 16) | 1u)

extern char __bss_start[];
extern char _end[];

/* The bootinfo capture variable the platform library reads
 * comes from the library's own weak definition when the
 * payload brings its own entry shim, as this one does
 * (ccasvc-entry.s): it stays null - "no handoff" - and the
 * service client takes its image from the enable options,
 * as this payload passes one. */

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
        tinycplat_puts("CCASVC-FAIL ");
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

/* ---------------------------------------------------------- */
/* A stand-in service image for the client's enable: header  */
/* only - the rig's machine double does not read the rest    */
/* ---------------------------------------------------------- */

static uint8_t svc_img[4096] __attribute__((aligned(4096)));

static void build_svc_image(void)
{
    struct tinycvirt_svc_image_hdr *h =
        (struct tinycvirt_svc_image_hdr *)svc_img;
    memset(svc_img, 0, sizeof svc_img);
    h->magic = TINYCVIRT_SVC_IMAGE_MAGIC;
    h->version = TINYCVIRT_SVC_IMAGE_VERSION;
    h->kernel_off = 4096;
    h->kernel_size = 0;
    h->initrd_off = 4096;
    h->initrd_size = 0;
    h->dtb_off = 4096;
    h->dtb_size = 0;
}

/* ---------------------------------------------------------- */
/* The interception witness: a handler registered for        */
/* RMI_REALM_CREATE alone, ahead of the face's own           */
/* passthrough, counting both phases and forwarding by the   */
/* default route - the wrap shape, on the flat side.         */
/* ---------------------------------------------------------- */

static int watch_req, watch_rsp;

static enum tinycsec_decision watch_create(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase == TINYCSEC_PHASE_REQUEST)
        watch_req++;
    else
        watch_rsp++;
    return TINYCSEC_FORWARD;
}

/* ---------------------------------------------------------- */
/* Phase A: the assistant sequence                             */
/* ---------------------------------------------------------- */

static struct {
    int exits, host_calls, psci_exits;
    uint64_t gprs[4];
} hook_rec;

static int cca_hook(struct tinycsec_rmi_rec_run *run, void *ctx)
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
    return TINYCCCA_EXIT_CONTINUE;
}

static uint64_t rim_a[8];

static void phase_a(void)
{
    struct tinyccca_params params;
    struct tinyccca_status st;
    const struct tinycsecfw_state *fs;
    uint32_t id = 0, n = 0;
    int rc, i;

    memset(&params, 0, sizeof params);
    params.image = "realm.img";
    params.vmid = 0;
    params.on_exit = cca_hook;
    memset(&hook_rec, 0, sizeof hook_rec);

    rc = tinyccca_create(&params, &id);
    if (rc != 0)
        putx("CCASVC create rc=", (uint64_t)(int64_t)rc);
    check(rc == 0 && id != 0, "assistant create succeeds");
    check(watch_req == 1 && watch_rsp == 1,
          "watch handler saw REALM_CREATE in both phases");
    rc = tinyccca_status(id, &st);
    check(rc == 0 && st.stage == TINYCCCA_STAGE_FEEDING
          && st.total_pages == 4 && st.pages_fed == 0,
          "status after create: feeding, four pages owed");
    if (!failures)
        tinycplat_puts("CCASVC-CREATE-OK\n");

    rc = tinyccca_load(id, 3, &n);
    check(rc == 0 && n == 3, "first load feeds three pages");
    rc = tinyccca_load(id, 3, &n);
    check(rc == 0 && n == 1, "second load feeds the last page");
    rc = tinyccca_load(id, 3, &n);
    check(rc == 0 && n == 0, "load past the end feeds none");
    rc = tinyccca_status(id, &st);
    check(rc == 0 && st.pages_fed == 4, "status: all pages fed");
    if (!failures)
        tinycplat_puts("CCASVC-LOAD-OK\n");

    rc = tinyccca_init(id);
    check(rc == 0, "assistant init succeeds");
    rc = tinyccca_status(id, &st);
    check(rc == 0 && st.stage == TINYCCCA_STAGE_ACTIVE,
          "status after init: active");
    check(tinyccca_realm(id) != 0, "realm object lent after init");
    if (!failures)
        tinycplat_puts("CCASVC-INIT-OK\n");

    rc = tinyccca_run(id);
    if (rc != 0)
        putx("CCASVC run rc=", (uint64_t)(int64_t)rc);
    check(rc == 0, "assistant run completes");
    check(hook_rec.host_calls == 1, "hook saw the host call");
    check(hook_rec.psci_exits == 1, "hook saw the PSCI exit");
    check(hook_rec.gprs[0] == 0, "guest RSI_VERSION status");
    check(hook_rec.gprs[1] == RSI_REV_1_1
          && hook_rec.gprs[2] == RSI_REV_1_1,
          "guest RSI_VERSION reports 1.1");
    check(hook_rec.gprs[3] == HC_MARKER, "guest marker arrived");
    rc = tinyccca_status(id, &st);
    check(rc == 0 && st.has_measurement,
          "status carries the measurement after the run");
    /* the status's measurement is a byte array at byte
     * alignment: copy it out, never cast it to words */
    memcpy(rim_a, st.measurement, sizeof rim_a);
    putx("CCASVC rim[0]=", rim_a[0]);
    putx("CCASVC rim[1]=", rim_a[1]);
    if (!failures)
        tinycplat_puts("CCASVC-RUN-OK\n");

    /* the station's own ledger: every call the face issued
     * was offered, taken by a registered handler, and none
     * went unclaimed */
    fs = tinycsecfw_state();
    putx("CCASVC fw offered=", fs->offered);
    putx("CCASVC fw dispatched=", fs->dispatched);
    putx("CCASVC fw forwarded=", fs->forwarded);
    putx("CCASVC fw unknown=", fs->unknown);
    check(fs->offered > 0 && fs->dispatched == fs->offered
          && fs->forwarded > 0 && fs->unknown == 0,
          "framework ledger: all calls transited the station");
    if (!failures)
        tinycplat_puts("CCASVC-INTERCEPT-OK\n");

    rc = tinyccca_destroy(id);
    check(rc == 0, "assistant destroy succeeds");
    check(ccasvc_rig_opens == 1 && ccasvc_rig_closes == 1,
          "component opened and closed the image once");
    check(tinyccca_realm(id) == 0, "realm loan ends at destroy");
    if (!failures)
        tinycplat_puts("CCASVC-DESTROY-OK\n");
}

/* ---------------------------------------------------------- */
/* Phase B: the failure shapes                                 */
/* ---------------------------------------------------------- */

static void phase_b(void)
{
    struct tinyccca_params params;
    struct tinyccca_status st;
    uint32_t id = 0, n = 0;
    int rc;

    memset(&params, 0, sizeof params);
    params.image = "nosuch.img";
    rc = tinyccca_create(&params, &id);
    check(rc == -2, "missing image answers the opener's ENOENT");
    check(ccasvc_rig_opens == 1, "failed create opened nothing");

    rc = tinyccca_status(999, &st);
    check(rc == TINYCSEC_E_INVAL, "status on an unknown id");
    rc = tinyccca_load(999, 1, &n);
    check(rc == TINYCSEC_E_INVAL, "load on an unknown id");
    rc = tinyccca_destroy(999);
    check(rc == TINYCSEC_E_INVAL, "destroy on an unknown id");

    /* init with pages still owed refuses by name, and the
     * session survives it */
    params.image = "realm.img";
    rc = tinyccca_create(&params, &id);
    check(rc == 0 && id != 0, "second create succeeds");
    rc = tinyccca_init(id);
    check(rc == TINYCVIRT_E_STATE, "init with pages owed: E_STATE");
    rc = tinyccca_load(id, 4, &n);
    check(rc == 0 && n == 4, "the owed pages still feed");
    rc = tinyccca_init(id);
    check(rc == 0, "init after feeding succeeds");
    rc = tinyccca_destroy(id);
    check(rc == 0, "second destroy succeeds");
    check(ccasvc_rig_opens == 2 && ccasvc_rig_closes == 2,
          "component opens and closes balance");
    if (!failures)
        tinycplat_puts("CCASVC-NEG-OK\n");
}

static uint64_t rmi_feat0;  /* RMI_FEATURES(0), read in main */

/* ---------------------------------------------------------- */
/* Phase C: the same image driven by hand through the lower  */
/* face (raw SMC, no station), the round-165 sequence as     */
/* round 170's cceasy leg B spelled it, for the measurement  */
/* comparison.  The machinery below is that leg's,          */
/* transcribed: the SRO drive with its two donation stocks,  */
/* the pool layout (RD, root RTT, data, REC at index 6,      */
/* spare RTTs from index 7, donation stock from index 12),   */
/* and the teardown spelled out step by step.                */
/* ---------------------------------------------------------- */

#define POOL2      0x82000000ull
#define IMG2       0x83000000ull
#define POOL_GRANULES 44u
#define STOCK_INDEX   12u
#define STOCK_GRANULES 32u
#define USTOCK_OFF 0x100000ull
#define REC_INDEX 6u

struct b_io {
    void *ctx;
    void (*call)(void *ctx, uint64_t fid, uint64_t x1,
                 uint64_t x2, uint64_t x3, uint64_t x4,
                 uint64_t x5, uint64_t res[4]);
};

struct b_stock {
    uint64_t list;
    uint64_t dnext, dend;
    uint64_t unext, uend;
};

static void b_raw_call(void *ctx, uint64_t fid, uint64_t x1,
                       uint64_t x2, uint64_t x3, uint64_t x4,
                       uint64_t x5, uint64_t res[4])
{
    struct tinycvirt_a64_smc_args a;

    (void)ctx;
    a.x[0] = fid;
    a.x[1] = x1;
    a.x[2] = x2;
    a.x[3] = x3;
    a.x[4] = x4;
    a.x[5] = x5;
    a.x[6] = 0;
    a.x[7] = 0;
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

static int b_sro_drive(struct b_io *io, struct b_stock *stock,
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

static unsigned char b_sro_list_raw[0x2000];

static void b_stock_init(struct b_stock *stock, uint64_t pool)
{
    stock->list = ((uint64_t)(unsigned long)b_sro_list_raw
                   + 0xfff) & ~0xfffull;
    stock->dnext = pool + STOCK_INDEX * GRAN;
    stock->dend = pool + POOL_GRANULES * GRAN;
    stock->unext = pool + USTOCK_OFF;
    stock->uend = pool + USTOCK_OFF + STOCK_GRANULES * GRAN;
}

static int b_psci_complete(uint64_t rec, uint64_t status)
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

static int b_realm_setup(struct tinycsec_realm *realm,
                         struct tinycsec_rmi_realm_params *params,
                         struct tinycsec_rmi_rec_params *rec_params)
{
    struct b_io io;
    struct b_stock stock;
    uint64_t res[4];
    uint64_t pool = POOL2, img = IMG2;
    uint64_t rd = pool, rtt = pool + GRAN;
    uint64_t rec = pool + REC_INDEX * GRAN;
    uint64_t i;
    int rc;

    io.ctx = 0;
    io.call = b_raw_call;
    b_stock_init(&stock, pool);
    memset((void *)(unsigned long)pool, 0,
           POOL_GRANULES * GRAN);
    rc = tinycsec_rmi_granule_range_delegate(
        pool, pool + POOL_GRANULES * GRAN);
    if (rc != 0)
        return rc;
    memset(params, 0, sizeof(*params));
    params->s2sz = 40;
    params->algorithm = 0;
    params->rtt_base = rtt;
    params->rtt_level_start = 0;
    params->rtt_num_start = 1;
    params->vmid = 0;
    params->num_bps = (uint32_t)((rmi_feat0 >> 14) & 0x3f);
    params->num_wps = (uint32_t)((rmi_feat0 >> 20) & 0x3f);
    rc = b_sro_drive(&io, &stock, TINYCSEC_RMI_REALM_CREATE,
                     rd, (uint64_t)(unsigned long)params,
                     0, 0, 0, res);
    if (rc != 0)
        return rc;
    {
        uint64_t spare = pool + 7 * GRAN;

        for (;;) {
            rc = b_sro_drive(&io, &stock,
                             TINYCSEC_RMI_RTT_INIT_RIPAS,
                             rd, 0, REALM_IMG_SIZE, 0, 0, res);
            if (rc == 0)
                break;
            if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT &&
                spare < pool + STOCK_INDEX * GRAN) {
                int rc2 = b_sro_drive(
                    &io, &stock, TINYCSEC_RMI_RTT_CREATE,
                    rd, spare, 0, ((rc >> 8) & 0xff) + 1,
                    0, res);
                if (rc2 != 0)
                    return rc2;
                spare += GRAN;
                continue;
            }
            return rc;
        }
        for (i = 0; i < REALM_IMG_SIZE / GRAN; i++) {
            for (;;) {
                rc = b_sro_drive(&io, &stock,
                                 TINYCSEC_RMI_DATA_CREATE,
                                 rd, pool + (2 + i) * GRAN,
                                 i * GRAN, img + i * GRAN,
                                 1, res);
                if (rc == 0)
                    break;
                if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT &&
                    spare < pool + STOCK_INDEX * GRAN) {
                    int rc2 = b_sro_drive(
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
    rc = b_sro_drive(&io, &stock, TINYCSEC_RMI_REC_CREATE,
                     rd, rec,
                     (uint64_t)(unsigned long)rec_params,
                     0, 0, res);
    if (rc != 0)
        return rc;
    rc = b_sro_drive(&io, &stock, TINYCSEC_RMI_REALM_ACTIVATE,
                     rd, 0, 0, 0, 0, res);
    if (rc != 0)
        return rc;
    realm->rd = rd;
    realm->rtt_base = rtt;
    realm->rec = rec;
    realm->stage = TINYCSEC_REALM_ACTIVE;
    return 0;
}

static unsigned char b_params_raw[0x2000];
static unsigned char b_rec_params_raw[0x2000];
static unsigned char b_run_raw[0x2000];
static struct tinycsec_realm b_realm;
static uint64_t rim_b[8];

static void phase_c(void)
{
    struct tinycsec_rmi_realm_params *params =
        (struct tinycsec_rmi_realm_params *)
            (((uint64_t)(unsigned long)b_params_raw + 0xfff)
             & ~0xfffull);
    struct tinycsec_rmi_rec_params *rec_params =
        (struct tinycsec_rmi_rec_params *)
            (((uint64_t)(unsigned long)b_rec_params_raw + 0xfff)
             & ~0xfffull);
    struct tinycsec_rmi_rec_run *run =
        (struct tinycsec_rmi_rec_run *)
            (((uint64_t)(unsigned long)b_run_raw + 0xfff)
             & ~0xfffull);
    struct b_io io;
    struct b_stock stock;
    uint64_t res[4];
    uint64_t ub;
    int rc, i, lvl, guard = 0;

    memcpy((void *)(unsigned long)IMG2, realm_image,
           REALM_IMG_SIZE);
    memset(&b_realm, 0, sizeof b_realm);
    rc = b_realm_setup(&b_realm, params, rec_params);
    if (rc != 0)
        putx("CCASVC direct setup rc=",
             (uint64_t)(int64_t)rc);
    check(rc == 0 && b_realm.stage == TINYCSEC_REALM_ACTIVE,
          "direct leg: realm built and activated");
    if (rc != 0)
        return;

    memset(run, 0, sizeof(*run));
    for (;;) {
        rc = tinycsec_rmi_rec_enter(b_realm.rec, run);
        check(rc == 0, "direct leg: REC_ENTER returns success");
        if (rc != 0)
            break;
        if (run->exit.exit_reason
                == TINYCSEC_RMI_EXIT_HOST_CALL) {
            for (i = 0; i < 8; i++)
                rim_b[i] = run->exit.gprs[4 + i];
            memset(&run->enter, 0, sizeof(run->enter));
            if (++guard > 8) {
                check(0, "direct leg: run guard");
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
                rc = b_psci_complete(b_realm.rec, 0);
            check(rc == 0, "direct leg: run ends by PSCI");
            break;
        }
        check(0, "direct leg: unexpected exit reason");
        break;
    }
    putx("CCASVC direct rim[0]=", rim_b[0]);
    check(memcmp(rim_a, rim_b, sizeof rim_a) == 0,
          "assistant measurement matches the direct leg's");
    if (!failures)
        tinycplat_puts("CCASVC-MEASURE-MATCH\n");

    /* Teardown, the 2.0 lifecycle spelled out. */
    io.ctx = 0;
    io.call = b_raw_call;
    b_stock_init(&stock, POOL2);
    {
        struct tinycvirt_a64_smc_args t;
        int j;

        for (j = 0; j < 8; j++)
            t.x[j] = 0;
        t.x[0] = 0xC4000201u; /* RMI_REALM_TERMINATE */
        t.x[1] = b_realm.rd;
        tinycvirt_a64_smc_call(&t);
        check(t.x[0] == 0, "direct leg: realm terminate");
    }
    rc = b_sro_drive(&io, &stock, TINYCSEC_RMI_REC_DESTROY,
                     b_realm.rec, 0, 0, 0, 0, res);
    check(rc == 0, "direct leg: REC destroy");
    ub = 0;
    rc = 0;
    while (ub < REALM_IMG_SIZE) {
        rc = b_sro_drive(&io, &stock,
                         TINYCSEC_RMI_RTT_DATA_UNMAP,
                         b_realm.rd, ub, REALM_IMG_SIZE,
                         0, 0, res);
        if (rc != 0)
            break;
        if (res[1] <= ub || res[1] > REALM_IMG_SIZE)
            break;
        ub = res[1];
    }
    check(rc == 0, "direct leg: data unmap");
    for (lvl = 3; lvl >= 1; lvl--) {
        rc = b_sro_drive(&io, &stock, TINYCSEC_RMI_RTT_DESTROY,
                         b_realm.rd, 0, (uint64_t)lvl,
                         0, 0, res);
        if (rc != 0)
            break;
    }
    check(rc == 0, "direct leg: RTT destroy");
    rc = b_sro_drive(&io, &stock, TINYCSEC_RMI_REALM_DESTROY,
                     b_realm.rd, 0, 0, 0, 0, res);
    check(rc == 0, "direct leg: realm destroy");
    rc = tinycsec_rmi_granule_range_undelegate(
        POOL2, POOL2 + POOL_GRANULES * GRAN);
    check(rc == 0, "direct leg: undelegate");
    if (!failures)
        tinycplat_puts("CCASVC-DIRECT-OK\n");
}


/* ---------------------------------------------------------- */
/* main                                                        */
/* ---------------------------------------------------------- */

int main(void)
{
    struct tinycvirt_svc_options opts;
    uint32_t ver_lo = 0, ver_hi = 0;
    uint64_t features = 0;
    int rc, i;

    tinycplat_console_bringup(0);
    tinycplat_puts("CCASVC-BOOT\n");

    rc = tinycsec_rmi_version((2u << 16) | 0u, &ver_lo, &ver_hi);
    check(rc == TINYCSEC_RMI_SUCCESS
          && ver_lo == ((2u << 16) | 0u)
          && ver_hi == ((2u << 16) | 0u), "RMI version answers");
    {
        /* the state word rides x1, which the wrapper does
         * not return - read it raw */
        struct tinycvirt_a64_smc_args a;
        a.x[0] = TINYCSEC_RMI_RMM_STATE_GET;
        for (i = 1; i < 8; i++)
            a.x[i] = 0;
        tinycvirt_a64_smc_call(&a);
        check((a.x[0] & 0xff) == TINYCSEC_RMI_SUCCESS,
              "RMM state answers");
        if ((a.x[0] & 0xff) == TINYCSEC_RMI_SUCCESS
            && a.x[1] == TINYCSEC_RMI_RMM_STATE_INIT) {
            rc = tinycsec_rmi_rmm_activate();
            check(rc == TINYCSEC_RMI_SUCCESS,
                  "RMM activates from INIT");
        }
    }
    rc = tinycsec_rmi_features(0, &features);
    check(rc == TINYCSEC_RMI_SUCCESS, "RMI features answer");
    rmi_feat0 = features;

    /* the interception witness, registered before the face
     * installs its own passthrough at its first create */
    rc = tinycsecfw_register_fid(TINYCSEC_RMI_REALM_CREATE,
                                 watch_create, 0);
    check(rc >= 0, "watch handler registered");

    check(realm_image_size == REALM_IMG_SIZE,
          "realm image is four granules");
    ccasvc_rig_add_image("realm.img", realm_image,
                         realm_image_size);

    build_svc_image();
    memset(&opts, 0, sizeof opts);
    opts.enable = 1;
    opts.image = svc_img;
    opts.image_size = sizeof svc_img;
    rc = tinycvirt_svc_enable(&opts);
    check(rc == 0, "service channel enables");
    check(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
          "service channel reaches READY");

    if (!failures)
        phase_a();
    if (!failures)
        phase_b();
    if (!failures)
        phase_c();

    if (!failures)
        tinycplat_puts("CCASVC-OK\n");
    system_off();
    return 0;
}
