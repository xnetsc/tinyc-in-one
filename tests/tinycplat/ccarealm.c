/* ccarealm.c - the round-165 CCA leg: the round-142/143 CCA
 * surface with a real RMM resident.  This payload is the
 * non-secure host (BL33 under TF-A with RME, TF-RMM at
 * Realm EL2); it is not the monitor - the monitor's chair is
 * TF-A's, and this program sits where the round-142 CHECK's
 * CI design put our side: an NS EL2 client of the RMI.
 *
 * Three legs, each with its own printed evidence:
 *
 *   1. The RMI client face (tinycsec.h) against the resident
 *      RMM.  The RMM boots into its INIT state: the leg reads
 *      the state, activates the RMM, and reads it again.
 *      RMI_VERSION is asked twice: requesting 1.0 - the
 *      revision the round-142 face was written to - is
 *      refused by the RMM itself (ERROR_INPUT, with the
 *      RMM's own revision, 2.0, reported in the result
 *      registers, read raw because the wrapper only unpacks
 *      on success); requesting 2.0 succeeds.  A fabricated
 *      answer (the round-143 kind) would have accepted the
 *      1.0 request; the refusal is the RMM's signature.
 *      Then a realm is built step by step - the 2.0 sequence:
 *      range delegation, realm creation, RIPAS init, data
 *      creation, REC creation, activation - entered, and
 *      reports back through its REC exit block: an
 *      RSI_VERSION the realm took itself (the RMM's RSI
 *      revision is 1.1; status and both revisions are
 *      carried out in a host call), then a PSCI exit,
 *      completed by the host.
 *
 *   2. The callback framework (tinycsecfw.h) in its
 *      host-side composition: the RMI backend is this
 *      program's own SMC issuance, and its RMI calls travel
 *      tinycsecfw_client_dispatch().  A second realm is
 *      built entirely through the station.  The three
 *      decisions each leave one example: forward unchanged
 *      (RMI_VERSION reaches the real RMM), edit then
 *      forward (a delegate staged at a wrong address is
 *      corrected by the handler before the backend issues
 *      it, and succeeds), answer in place (RMI_VERSION
 *      answered by a local handler with its own block -
 *      then the same call, with the handler disarmed, returns
 *      the RMM's real block again).  The REC_ENTER handler
 *      watches the second realm's exits in its response
 *      phase, and the framework ledger is checked against
 *      the exact number of station calls made.
 *
 *   3. Teardown of the first realm (REC destroy, realm
 *      destroy, granule undelegation), with the RMI 2.0
 *      lifecycle spelled by whatever the RMM answers.
 *
 * Exit is PSCI SYSTEM_OFF through TF-A.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycsecfw.h"

#include "ccarealm-image.h" /* generated: the realm image */

/* The none-target runtime archives carry no mem* family;
 * a freestanding payload supplies its own. */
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

/* Host memory plan (QEMU virt DRAM starts at 0x40000000;
 * TF-A and the RMM live below 0x42000000, this image at
 * 0x60000000).  Each realm gets a granule pool - descriptor,
 * root RTT, four data granules, REC, then spare granules
 * for the intermediate RTTs data creation asks for - and a
 * separate home for the image bytes the RMM measures from.
 * Realm 2's pool has one further granule at the end for the
 * framework's staged delegate. */
#define POOL1 0x80000000ull
#define IMG1  0x81000000ull
#define POOL2 0x82000000ull
#define IMG2  0x83000000ull
#define POOL_GRANULES 44
#define LIST_INDEX 11 /* pool index of the SRO address list */
#define STOCK_INDEX 12 /* pool index of the first stock granule */
#define STOCK_GRANULES 32
#define USTOCK_OFF 0x100000 /* undelegated stock offset in a pool */
#define FW_GRANULE (POOL2 + 0x200000) /* framework example granule */
#define SPARE2 FW_GRANULE
#define REC_INDEX 6 /* pool index of the REC granule */

#define REALM_IPA_BITS 40
#define REALM_IMG_SIZE 0x4000ull
#define EXIT_IMM_OFF 0x600 /* rmi_rec_exit.imm, past the 1.0
                            * struct's named fields */

/* RMI_FEATURES register 0, read in leg 1: realm creation
 * takes its breakpoint/watchpoint counts from it (a 2.0 RMM
 * reserves the value 0 in those parameter fields). */
static uint64_t rmi_feat0;

#define RSI_REV_2_0 ((2u << 16) | 0u)
#define RSI_REV_1_1 ((1u << 16) | 1u)
#define RMI_REV_1_0 ((1u << 16) | 0u)
#define HC_MARKER 0x5253494F4Bull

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
        tinycplat_puts("CCAREALM-FAIL ");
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

/* ----------------------------------------------------------------
 * Raw SMC helpers for the calls the wrappers do not unpack
 * ---------------------------------------------------------------- */

static void raw_smc(struct tinycvirt_a64_smc_args *a)
{
    tinycvirt_a64_smc_call(a);
}

/* RMI_PSCI_COMPLETE goes through the library wrapper
 * (tinycsec_rmi_psci_complete). */

static void system_off(void)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = 0x84000008u; /* PSCI_SYSTEM_OFF */
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    raw_smc(&a);
    for (;;) { }
}

/* ----------------------------------------------------------------
 * The realm run loop, shared by both legs: enter until the
 * realm ends, collecting what its exit blocks carry.
 * ---------------------------------------------------------------- */

struct run_report {
    uint64_t rsi_status, rsi_lower, rsi_higher, marker, imm;
    int host_calls, psci_exits, sync_exits;
    int psci_complete_rc;
};

typedef int (*enter_once_fn)(void *ctx, uint64_t rec,
                             struct tinycsec_rmi_rec_run *run);

static int drive_realm(enter_once_fn enter, void *ctx,
                       uint64_t rec,
                       struct tinycsec_rmi_rec_run *run,
                       struct run_report *rep)
{
    int guard = 0;

    memset(rep, 0, sizeof(*rep));
    rep->psci_complete_rc = -1;
    memset(run, 0, sizeof(*run));
    for (;;) {
        int rc = enter(ctx, rec, run);

        if (rc != 0)
            return rc;
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_HOST_CALL) {
            rep->host_calls++;
            rep->rsi_status = run->exit.gprs[0];
            rep->rsi_lower = run->exit.gprs[1];
            rep->rsi_higher = run->exit.gprs[2];
            rep->marker = run->exit.gprs[3];
            rep->imm = *(volatile uint32_t *)
                ((char *)&run->exit + EXIT_IMM_OFF);
            /* Re-enter to complete the host call: the RMM
             * copies the enter block's gprs into the realm's
             * host-call structure and resumes it. */
            memset(&run->enter, 0, sizeof(run->enter));
            if (++guard > 8)
                return -100;
            continue;
        }
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_PSCI) {
            uint64_t fid = run->exit.gprs[0];

            rep->psci_exits++;
            /* CPU_OFF and the system calls are notifications
             * in 2.0: the RMM has already marked the REC not
             * runnable and recorded the result; there is no
             * pending request to complete. */
            if (fid == 0x84000002u || fid == 0x84000008u ||
                fid == 0x84000009u) {
                rep->psci_complete_rc = 0;
                return 0;
            }
            rep->psci_complete_rc = tinycsec_rmi_psci_complete(rec, 0);
            return rep->psci_complete_rc;
        }
        if (run->exit.exit_reason == TINYCSEC_RMI_EXIT_SYNC) {
            rep->sync_exits++;
            putx("CCAREALM realm sync exit, esr=", run->exit.esr);
            return -101;
        }
        putx("CCAREALM realm unexpected exit, reason=",
             run->exit.exit_reason);
        return -102;
    }
}

static int enter_direct(void *ctx, uint64_t rec,
                        struct tinycsec_rmi_rec_run *run)
{
    (void)ctx;
    return tinycsec_rmi_rec_enter(rec, run);
}

static void check_run_report(const struct run_report *rep,
                             const char *tag)
{
    int f0 = failures;

    check(rep->host_calls == 1, "realm made its host call");
    check(rep->rsi_status == 0, "realm RSI_VERSION succeeded");
    check(rep->rsi_lower == RSI_REV_1_1 &&
              rep->rsi_higher == RSI_REV_1_1,
          "realm RSI_VERSION reports the RMM's 1.1");
    check(rep->marker == HC_MARKER, "realm marker arrived");
    check(rep->imm == 0x165, "host call imm arrived");
    check(rep->psci_exits == 1, "realm ended with a PSCI exit");
    check(rep->psci_complete_rc == 0, "PSCI exit completed");
    if (failures != f0)
        return;
    tinycplat_puts(tag);
    tinycplat_puts(" rsi_status=");
    tinycplat_print_hex(rep->rsi_status);
    tinycplat_puts(" lower=");
    tinycplat_print_hex(rep->rsi_lower);
    tinycplat_puts(" higher=");
    tinycplat_print_hex(rep->rsi_higher);
    tinycplat_puts(" marker=");
    tinycplat_print_hex(rep->marker);
    tinycplat_puts(" imm=");
    tinycplat_print_hex(rep->imm);
    tinycplat_puts("\n");
}

/* ----------------------------------------------------------------
 * Leg 2: the framework on this program's own call path
 * ---------------------------------------------------------------- */

static struct tinycvirt_a64_smc_frame fw_frame;
static uint64_t fw_last_x1, fw_last_x2;
static int fw_station_calls;

static int rmi_backend(struct tinycsec_smc_event *ev, void *ctx)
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

/* One RMI call through the station.  Returns the RMI status
 * (frame x[0]); the full result registers stay in fw_frame. */
static uint64_t station_call(uint64_t fid, uint64_t x1,
                             uint64_t x2, uint64_t x3,
                             uint64_t x4, uint64_t x5)
{
    struct tinycsec_smc_event ev;
    int i;

    for (i = 0; i < 31; i++)
        fw_frame.x[i] = 0;
    fw_frame.x[0] = fid;
    fw_frame.x[1] = x1;
    fw_frame.x[2] = x2;
    fw_frame.x[3] = x3;
    fw_frame.x[4] = x4;
    fw_frame.x[5] = x5;
    fw_frame.world = TINYCVIRT_A64_WORLD_NONSECURE;
    ev.frame = &fw_frame;
    ev.fid = (uint32_t)fid;
    ev.phase = TINYCSEC_PHASE_REQUEST;
    ev.forwarded = 0;
    fw_station_calls++;
    (void)tinycsecfw_client_dispatch(&ev);
    fw_last_x1 = fw_frame.x[1];
    fw_last_x2 = fw_frame.x[2];
    return fw_frame.x[0];
}

/* RMI_VERSION, locally answered while armed. */
static struct {
    int armed;
    int entries;
} version_local;

static enum tinycsec_decision version_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase != TINYCSEC_PHASE_REQUEST)
        return TINYCSEC_FORWARD;
    if (!version_local.armed)
        return TINYCSEC_FORWARD;
    version_local.entries++;
    ev->frame->x[0] = TINYCSEC_RMI_SUCCESS;
    ev->frame->x[1] = RMI_REV_1_0; /* this handler's own block,
                                    * plainly not the RMM's */
    ev->frame->x[2] = RMI_REV_1_0;
    return TINYCSEC_ANSWER;
}

/* GRANULE_RANGE_DELEGATE: corrects one staged wrong range
 * (both ends offset by half a granule), passes everything
 * else through untouched. */
static struct {
    uint64_t wrong, right;
    int fixups, passed;
} delegate_fix;

static enum tinycsec_decision delegate_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase != TINYCSEC_PHASE_REQUEST)
        return TINYCSEC_FORWARD;
    if (ev->frame->x[1] != delegate_fix.wrong) {
        delegate_fix.passed++;
        return TINYCSEC_FORWARD;
    }
    ev->frame->x[1] = delegate_fix.right;
    ev->frame->x[2] -= delegate_fix.wrong - delegate_fix.right;
    delegate_fix.fixups++;
    if (tinycsecfw_forward(ev) != 0) {
        ev->frame->x[0] = ~0ull;
        return TINYCSEC_ANSWER;
    }
    return TINYCSEC_FORWARD;
}

/* REC_ENTER: counts transits and records exit reasons from
 * the run block in the response phase. */
static struct {
    struct tinycsec_rmi_rec_run *run;
    int requests, responses;
    uint64_t exits[8];
    int n_exits;
} rec_watch;

static enum tinycsec_decision rec_enter_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase == TINYCSEC_PHASE_RESPONSE) {
        rec_watch.responses++;
        if (rec_watch.n_exits < 8)
            rec_watch.exits[rec_watch.n_exits++] =
                rec_watch.run->exit.exit_reason;
        return TINYCSEC_FORWARD;
    }
    rec_watch.requests++;
    return TINYCSEC_FORWARD;
}

static int enter_station(void *ctx, uint64_t rec,
                         struct tinycsec_rmi_rec_run *run)
{
    (void)ctx;
    return (int)station_call(TINYCSEC_RMI_REC_ENTER, rec,
                             (uint64_t)run, 0, 0, 0);
}


/* ------------------------------------------------------------------ */
/* The 2.0 stateful-operation protocol: a command may answer
 * INCOMPLETE with a handle and a memory request, and the host
 * drives it with OP_MEM_DONATE / OP_MEM_RECLAIM / OP_CONTINUE
 * until it completes.  Donation requests name a block count
 * and the granule state wanted; the address list carries one
 * descriptor per contiguous run (address, count in bits
 * 11:2, state in bits 63:62).  The driver runs over either
 * transport: raw SMC, or the framework station. */

struct rmi_io {
    void *ctx;
    void (*call)(void *ctx, uint64_t fid, uint64_t x1, uint64_t x2,
                 uint64_t x3, uint64_t x4, uint64_t x5,
                 uint64_t res[4]);
};

struct sro_stock {
    uint64_t list;  /* address-list granule */
    uint64_t dnext; /* next delegated stock granule */
    uint64_t dend;
    uint64_t unext; /* next undelegated stock granule */
    uint64_t uend;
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

static void io_station_call(void *ctx, uint64_t fid, uint64_t x1,
                            uint64_t x2, uint64_t x3, uint64_t x4,
                            uint64_t x5, uint64_t res[4])
{
    (void)ctx;
    station_call((uint32_t)fid, x1, x2, x3, x4, x5);
    res[0] = fw_frame.x[0];
    res[1] = fw_frame.x[1];
    res[2] = fw_frame.x[2];
    res[3] = fw_frame.x[3];
    if (res[0] == ~0ull)
        res[0] = (uint64_t)TINYCSEC_E_NO_RMM;
}

/* Issue one command and drive its operation to completion.
 * Returns 0 or the command's packed status word. */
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
        /* The handle travels in x1 of the initial call and of
         * OP_CONTINUE; the memory operations answer with a
         * granule count there instead. */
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
            io->call(io->ctx, TINYCSEC_RMI_OP_MEM_DONATE, handle,
                     stock->list, 1, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_DONATE;
            continue;
        }
        if (mem == 2) { /* reclaim: take back what is offered */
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

/* The address list itself stays in host memory: once a
 * granule is delegated the host can no longer touch it, so
 * the list cannot live in the pool. */
static unsigned char sro_list_raw[0x2000];

static uint64_t sro_list_addr(void)
{
    return ((uint64_t)sro_list_raw + 0xfff) & ~0xfffull;
}

static void stock_init(struct sro_stock *stock, uint64_t pool)
{
    stock->list = sro_list_addr();
    stock->dnext = pool + STOCK_INDEX * GRAN;
    stock->dend = pool + POOL_GRANULES * GRAN;
    stock->unext = pool + USTOCK_OFF;
    stock->uend = pool + USTOCK_OFF + STOCK_GRANULES * GRAN;
}

/* The convenience sequence, re-driven through the station:
 * the same steps tinycsec_realm_setup() takes, issued one by
 * one so each travels the framework. */
static int realm_setup_station(uint64_t pool, uint64_t img,
                               struct tinycsec_rmi_realm_params *params,
                               struct tinycsec_rmi_rec_params *rec_params,
                               uint64_t *rd_out, uint64_t *rec_out)
{
    struct rmi_io io;
    struct sro_stock stock;
    uint64_t res[4];
    uint64_t rd = pool, rtt = pool + GRAN;
    uint64_t rec = pool + REC_INDEX * GRAN;
    uint64_t i;
    int rc;

    io.ctx = 0;
    io.call = io_station_call;
    stock_init(&stock, pool);
    /* A range operation answers with the cursor of the next
     * granule to process; drive it chunk by chunk until the
     * cursor reaches the end of the range. */
    {
        uint64_t cur = pool;
        uint64_t end = pool + POOL_GRANULES * GRAN;

        while (cur < end) {
            rc = sro_drive(&io, &stock,
                           TINYCSEC_RMI_GRANULE_RANGE_DELEGATE,
                           cur, end, 0, 0, 0, res);
            if (rc != 0) {
                putx("CCAREALM station delegate rc=",
                     (uint64_t)rc);
                return rc;
            }
            if (res[1] <= cur || res[1] > end)
                break;
            cur = res[1];
        }
    }
    memset(params, 0, sizeof(*params));
    params->s2sz = REALM_IPA_BITS;
    params->algorithm = 0;
    params->rtt_base = rtt;
    params->rtt_level_start = 0;
    params->rtt_num_start = 1;
    params->vmid = 0;
    params->num_bps = (uint32_t)((rmi_feat0 >> 14) & 0x3f);
    params->num_wps = (uint32_t)((rmi_feat0 >> 20) & 0x3f);
    params->vmid = 1; /* realm 1 holds vmid 0 */
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REALM_CREATE, rd,
                   (uint64_t)params, 0, 0, 0, res);
    if (rc != 0) {
        putx("CCAREALM station realm_create rc=", (uint64_t)rc);
        return rc;
    }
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
                if (rc2 != 0) {
                    putx("CCAREALM station ripas rtt_create rc=",
                         (uint64_t)rc2);
                    return rc2;
                }
                spare += GRAN;
                continue;
            }
            putx("CCAREALM station init_ripas rc=", (uint64_t)rc);
            return rc;
        }

        for (i = 0; i < REALM_IMG_SIZE / GRAN; i++) {
            for (;;) {
                rc = sro_drive(&io, &stock,
                               TINYCSEC_RMI_DATA_CREATE, rd,
                               pool + (2 + i) * GRAN, i * GRAN,
                               img + i * GRAN, 1 /* measure */, res);
                if (rc == 0)
                    break;
                if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT &&
                    spare < pool + STOCK_INDEX * GRAN) {
                    int rc2 = sro_drive(
                        &io, &stock, TINYCSEC_RMI_RTT_CREATE, rd,
                        spare, i * GRAN, ((rc >> 8) & 0xff) + 1,
                        0, res);
                    if (rc2 != 0) {
                        putx("CCAREALM station rtt_create rc=",
                             (uint64_t)rc2);
                        return rc2;
                    }
                    spare += GRAN;
                    continue;
                }
                putx("CCAREALM station data_create rc=",
                     (uint64_t)rc);
                return rc;
            }
        }
    }
    memset(rec_params, 0, sizeof(*rec_params));
    rec_params->flags = 1; /* runnable */
    rec_params->mpidr = 0;
    rec_params->pc = 0;
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REC_CREATE, rd, rec,
                   (uint64_t)rec_params, 0, 0, res);
    if (rc != 0) {
        putx("CCAREALM station rec_create rc=", (uint64_t)rc);
        return rc;
    }
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REALM_ACTIVATE, rd, 0,
                   0, 0, 0, res);
    if (rc != 0) {
        putx("CCAREALM station realm_activate rc=", (uint64_t)rc);
        return rc;
    }
    *rd_out = rd;
    *rec_out = rec;
    return 0;
}

/* The realm construction sequence, 2.0 spelling, through
 * the wrappers: range delegation for the whole pool, then
 * the same create / init / populate / activate steps the
 * convenience sequence takes.  Fills *realm like
 * tinycsec_realm_setup() does. */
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
    if (rc != 0) {
        putx("CCAREALM setup2 delegate rc=", (uint64_t)rc);
        return rc;
    }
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
    if (rc != 0) {
        putx("CCAREALM setup2 realm_create rc=", (uint64_t)rc);
        return rc;
    }
    {
        uint64_t spare = pool + 7 * GRAN;

        for (;;) {
            rc = sro_drive(&io, &stock,
                           TINYCSEC_RMI_RTT_INIT_RIPAS, rd, 0,
                           REALM_IMG_SIZE, 0, 0, res);
            if (rc == 0)
                break;
            /* ERROR_RTT names the level of the missing table,
             * as with data creation below: create it from the
             * spare granules and retry. */
            if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT &&
                spare < pool + STOCK_INDEX * GRAN) {
                int rc2 = sro_drive(
                    &io, &stock, TINYCSEC_RMI_RTT_CREATE, rd,
                    spare, 0, ((rc >> 8) & 0xff) + 1, 0, res);
                if (rc2 != 0) {
                    putx("CCAREALM setup2 ripas rtt_create rc=",
                         (uint64_t)rc2);
                    return rc2;
                }
                spare += GRAN;
                continue;
            }
            putx("CCAREALM setup2 init_ripas rc=", (uint64_t)rc);
            return rc;
        }

        for (i = 0; i < REALM_IMG_SIZE / GRAN; i++) {
            for (;;) {
                rc = sro_drive(&io, &stock,
                               TINYCSEC_RMI_DATA_CREATE, rd,
                               pool + (2 + i) * GRAN, i * GRAN,
                               img + i * GRAN, 1 /* measure */, res);
                if (rc == 0)
                    break;
                /* ERROR_RTT names the level of the table the
                 * walk is missing: create it from the spare
                 * granules and retry.  The level travels in
                 * the packed status (bits 15:8). */
                if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT &&
                    spare < pool + STOCK_INDEX * GRAN) {
                    int rc2 = sro_drive(
                        &io, &stock, TINYCSEC_RMI_RTT_CREATE, rd,
                        spare, i * GRAN, ((rc >> 8) & 0xff) + 1,
                        0, res);
                    if (rc2 != 0) {
                        putx("CCAREALM setup2 rtt_create rc=",
                             (uint64_t)rc2);
                        return rc2;
                    }
                    spare += GRAN;
                    continue;
                }
                putx("CCAREALM setup2 data_create rc=",
                     (uint64_t)rc);
                putx("CCAREALM setup2 data_create ipa=", i * GRAN);
                return rc;
            }
        }
    }
    memset(rec_params, 0, sizeof(*rec_params));
    rec_params->flags = 1; /* runnable */
    rec_params->mpidr = 0;
    rec_params->pc = 0;
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REC_CREATE, rd, rec,
                   (uint64_t)rec_params, 0, 0, res);
    if (rc != 0) {
        putx("CCAREALM setup2 rec_create rc=", (uint64_t)rc);
        return rc;
    }
    rc = sro_drive(&io, &stock, TINYCSEC_RMI_REALM_ACTIVATE, rd, 0,
                   0, 0, 0, res);
    if (rc != 0) {
        putx("CCAREALM setup2 realm_activate rc=", (uint64_t)rc);
        return rc;
    }
    realm->rd = rd;
    realm->rtt_base = rtt;
    realm->rec = rec;
    realm->stage = TINYCSEC_REALM_ACTIVE;
    return 0;
}

/* ---------------------------------------------------------------- */

int main(void)
{
    /* The RMM reads the parameter and run blocks from
     * granule-aligned addresses; keep them in raw buffers
     * and align the pointers up. */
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
    static struct tinycsec_realm realm;
    struct run_report rep;
    struct tinycvirt_a64_smc_args a;
    const struct tinycsecfw_state *fst;
    uint32_t lower = 0, higher = 0, rmm_state = 0;
    uint64_t value = 0, st;
    uint64_t rd2 = 0, rec2 = 0;
    int rc, i, f0;

    tinycplat_console_bringup(0);
    tinycplat_puts("CCAREALM-BOOT host under TF-A, RMM resident\n");

    check(realm_image_size == REALM_IMG_SIZE,
          "realm image is four granules");

    /* The RMM boots into INIT: read the state, activate,
     * read it again.  Realm commands are refused with
     * ERROR_GLOBAL until the state is ACTIVE. */
    rc = tinycsec_rmi_rmm_state_get(&rmm_state);
    check(rc == 0 && rmm_state == TINYCSEC_RMI_RMM_STATE_INIT,
          "RMM reports INIT before activation");
    putx("CCAREALM RMM-STATE-BEFORE state=", rmm_state);
    rc = tinycsec_rmi_rmm_activate();
    check(rc == 0, "RMM_ACTIVATE succeeds");
    rc = tinycsec_rmi_rmm_state_get(&rmm_state);
    check(rc == 0 && rmm_state == TINYCSEC_RMI_RMM_STATE_ACTIVE,
          "RMM reports ACTIVE after activation");
    putx("CCAREALM RMM-ACTIVE state=", rmm_state);

    /* --- Leg 1: the RMI client face, direct --------------- */

    /* Requesting the round-142 revision: the RMM itself
     * refuses, and reports its own revision in the result
     * registers (read raw; the wrapper unpacks on success
     * only). */
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = TINYCSEC_RMI_VERSION;
    a.x[1] = RMI_REV_1_0;
    raw_smc(&a);
    putx("CCAREALM rmi_version req=1.0 status=", a.x[0]);
    putx("CCAREALM rmi_version req=1.0 reported=", a.x[1]);
    check(a.x[0] == TINYCSEC_RMI_ERROR_INPUT,
          "RMM refuses the 1.0 request itself");
    check(a.x[1] == RSI_REV_2_0 && a.x[2] == RSI_REV_2_0,
          "RMM reports its own 2.0 revision");

    rc = tinycsec_rmi_version(RSI_REV_2_0, &lower, &higher);
    check(rc == 0 && lower == RSI_REV_2_0 && higher == RSI_REV_2_0,
          "RMI_VERSION 2.0 answered by the RMM");
    putx("CCAREALM RMI-VERSION-OK lower=", lower);

    rc = tinycsec_rmi_features(0, &value);
    rmi_feat0 = value;
    check(rc == 0, "RMI_FEATURES answered by the RMM");
    putx("CCAREALM RMI-FEATURES-OK reg0=", value);

    /* Realm 1 through the 2.0 construction sequence. */
    memcpy((void *)IMG1, realm_image, REALM_IMG_SIZE);
    f0 = failures;
    rc = realm_setup2(&realm, POOL1, IMG1, params, rec_params);
    check(rc == 0 && realm.stage == TINYCSEC_REALM_ACTIVE,
          "realm 1 setup completes");
    if (failures == f0)
        putx("CCAREALM REALM1-SETUP-OK stage=",
             (uint64_t)realm.stage);

    rc = drive_realm(enter_direct, 0, realm.rec, run, &rep);
    check(rc == 0, "realm 1 run completes");
    check_run_report(&rep, "CCAREALM REALM1-RUN-OK");

    /* --- Leg 2: the framework on our own call path -------- */

    check(tinycsecfw_client_install(rmi_backend, 0) == 0,
          "framework client install");
    check(tinycsecfw_register_fid(TINYCSEC_RMI_VERSION,
                                  version_handler, 0) >= 0,
          "register version handler");
    check(tinycsecfw_register_fid(
              TINYCSEC_RMI_GRANULE_RANGE_DELEGATE,
              delegate_handler, 0) >= 0,
          "register delegate handler");
    check(tinycsecfw_register_fid(TINYCSEC_RMI_REC_ENTER,
                                  rec_enter_handler, 0) >= 0,
          "register rec enter handler");
    check(tinycsecfw_register(TINYCSEC_RMI_VERSION,
                              0xC4000210u - 1,
                              tinycsecfw_passthrough, 0) >= 0,
          "register RMI range passthrough");

    /* Forward unchanged: RMI_VERSION reaches the real RMM. */
    st = station_call(TINYCSEC_RMI_VERSION, RSI_REV_2_0, 0, 0,
                      0, 0);
    check(st == 0 && fw_last_x1 == RSI_REV_2_0,
          "forwarded RMI_VERSION returns the RMM's 2.0");
    putx("CCAREALM FW-VERSION-FWD lower=", fw_last_x1);

    /* Edit then forward: the staged range delegate's range
     * is wrong (both ends offset by half a granule); the
     * handler corrects it before the backend issues the
     * call. */
    f0 = failures;
    delegate_fix.wrong = SPARE2 + GRAN / 2;
    delegate_fix.right = SPARE2;
    st = station_call(TINYCSEC_RMI_GRANULE_RANGE_DELEGATE,
                      delegate_fix.wrong,
                      delegate_fix.wrong + GRAN, 0, 0, 0);
    check(st == 0 && delegate_fix.fixups == 1,
          "edited delegate succeeds at the corrected range");
    if (failures == f0)
        tinycplat_puts("CCAREALM FW-DELEGATE-FIXED\n");
    st = station_call(TINYCSEC_RMI_GRANULE_RANGE_UNDELEGATE,
                      SPARE2, SPARE2 + GRAN, 0, 0, 0);
    check(st == 0, "spare range undelegated again");

    /* Realm 2, built and run entirely through the station. */
    memcpy((void *)IMG2, realm_image, REALM_IMG_SIZE);
    memset((void *)POOL2, 0,
           (POOL_GRANULES + 1) * GRAN);
    f0 = failures;
    rc = realm_setup_station(POOL2, IMG2, params, rec_params,
                             &rd2, &rec2);
    check(rc == 0, "realm 2 setup through the station");
    if (failures == f0)
        tinycplat_puts("CCAREALM REALM2-SETUP-OK\n");

    rec_watch.run = run;
    rc = drive_realm(enter_station, 0, rec2, run, &rep);
    check(rc == 0, "realm 2 run through the station");
    check_run_report(&rep, "CCAREALM REALM2-RUN-OK");
    f0 = failures;
    check(rec_watch.requests == 2 && rec_watch.responses == 2 &&
              rec_watch.n_exits == 2 &&
              rec_watch.exits[0] == TINYCSEC_RMI_EXIT_HOST_CALL &&
              rec_watch.exits[1] == TINYCSEC_RMI_EXIT_PSCI,
          "REC exits transited the framework response phase");
    if (failures == f0)
        tinycplat_puts("CCAREALM FW-REC-EXITS-OK\n");

    /* Answer in place: with the handler armed, RMI_VERSION
     * is the framework's own block; disarmed, the RMM's. */
    version_local.armed = 1;
    st = station_call(TINYCSEC_RMI_VERSION, RSI_REV_2_0, 0, 0,
                      0, 0);
    check(st == 0 && fw_last_x1 == RMI_REV_1_0 &&
              version_local.entries == 1,
          "armed handler answers RMI_VERSION in place");
    putx("CCAREALM FW-VERSION-LOCAL lower=", fw_last_x1);
    version_local.armed = 0;
    st = station_call(TINYCSEC_RMI_VERSION, RSI_REV_2_0, 0, 0,
                      0, 0);
    check(st == 0 && fw_last_x1 == RSI_REV_2_0,
          "disarmed, RMI_VERSION is the RMM's again");

    /* The ledger must match the station traffic exactly:
     * every call was offered and dispatched (the range
     * passthrough claims whatever the specific handlers do
     * not), one call was answered in place, the rest were
     * forwarded and each forwarded call came back through
     * the response phase. */
    fst = tinycsecfw_state();
    putx("CCAREALM fw offered=", fst->offered);
    putx("CCAREALM fw dispatched=", fst->dispatched);
    putx("CCAREALM fw forwarded=", fst->forwarded);
    putx("CCAREALM fw answered=", fst->answered);
    putx("CCAREALM fw responses=", fst->responses);
    check(fst->offered == (uint64_t)fw_station_calls &&
              fst->dispatched == (uint64_t)fw_station_calls,
          "framework offered/dispatched match station calls");
    check(fst->answered == 1 &&
              fst->forwarded == (uint64_t)fw_station_calls - 1 &&
              fst->responses == (uint64_t)fw_station_calls - 1 &&
              fst->unknown == 0,
          "framework ledger is exact");
    tinycplat_puts("CCAREALM FW-LEDGER-OK\n");

    /* --- Leg 3: teardown of realm 1 ------------------------ */

    {
        struct rmi_io io;
        struct sro_stock stock;
        uint64_t res[4];
        struct tinycvirt_a64_smc_args t;
        uint64_t ub;
        int lvl, j;

        io.ctx = 0;
        io.call = io_direct_call;
        stock_init(&stock, POOL1);
        f0 = failures;

        /* The 2.0 lifecycle: terminate moves the RD to the
         * zombie state once no REC is running; only then do
         * the destroys below become available. */
        for (j = 0; j < 8; j++)
            t.x[j] = 0;
        t.x[0] = 0xC4000201u; /* RMI_REALM_TERMINATE */
        t.x[1] = realm.rd;
        raw_smc(&t);
        putx("CCAREALM realm_terminate answer=", t.x[0]);
        check(t.x[0] == 0, "realm 1 terminated");

        rc = sro_drive(&io, &stock, TINYCSEC_RMI_REC_DESTROY,
                       realm.rec, 0, 0, 0, 0, res);
        check(rc == 0, "realm 1 REC destroyed");

        /* Unmap the data range; the call answers with the
         * top IPA it processed, so drive it by cursor. */
        ub = 0;
        rc = 0;
        while (ub < REALM_IMG_SIZE) {
            /* oaddr_type NONE: no output address is wanted,
             * and the output-address argument must be zero
             * for the non-LIST types. */
            rc = sro_drive(&io, &stock,
                           TINYCSEC_RMI_RTT_DATA_UNMAP, realm.rd,
                           ub, REALM_IMG_SIZE, 0, 0,
                           res);
            if (rc != 0)
                break;
            if (res[1] <= ub || res[1] > REALM_IMG_SIZE)
                break;
            ub = res[1];
        }
        if (rc != 0)
            putx("CCAREALM data_unmap rc=", (uint64_t)rc);
        check(rc == 0, "realm 1 data unmapped");

        /* Destroy the tables leaf-up: L3, L2, L1. */
        for (lvl = 3; lvl >= 1; lvl--) {
            rc = sro_drive(&io, &stock, TINYCSEC_RMI_RTT_DESTROY,
                           realm.rd, 0, (uint64_t)lvl, 0, 0,
                           res);
            if (rc != 0) {
                putx("CCAREALM rtt_destroy rc=", (uint64_t)rc);
                putx("CCAREALM rtt_destroy level=",
                     (uint64_t)lvl);
                break;
            }
        }
        check(rc == 0, "realm 1 tables destroyed");

        rc = sro_drive(&io, &stock, TINYCSEC_RMI_REALM_DESTROY,
                       realm.rd, 0, 0, 0, 0, res);
        check(rc == 0, "realm 1 destroyed");
        rc = tinycsec_rmi_granule_range_undelegate(
            POOL1, POOL1 + POOL_GRANULES * GRAN);
        check(rc == 0, "realm 1 pool range undelegated");
        if (failures == f0)
            tinycplat_puts("CCAREALM TEARDOWN-OK\n");
    }

    if (!failures)
        tinycplat_puts("CCAREALM-OK\n");
    else
        tinycplat_puts("CCAREALM-DONE-WITH-FAILURES\n");
    system_off();
    return 0;
}
