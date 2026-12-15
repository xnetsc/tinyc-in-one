/* tinycvirt-svc.c - the service-channel client and the
 * framework's service state machine (portable half of the
 * service component; the per-architecture seat machines
 * that face the co-resident service are
 * tinycvirt-svc-peer-<arch>.c - and on aarch64
 * tinycvirt-svc-peer1-aarch64.c - behind
 * tinycvirt-svc-int.h, dispatched by
 * tinycvirt-svc-machine.c in the shipped archive).
 *
 * This unit owns:
 *
 *   - the state machine (CLOSED / STARTING / READY /
 *     RESTARTING) the lifecycle gate of the stdio surface
 *     consumes, and every transition of it;
 *   - the channel protocol of tinycsvc-proto.h: intents are
 *     submitted into the shared window's request ring, the
 *     doorbell is rung, the machine is pumped, and the
 *     completion is collected from the completion ring.
 *     Completions are processed here, on the drain side of
 *     the pump - the machine's interrupt handling never
 *     touches the protocol;
 *   - the file operations of tinycplat-stdio.h, served from
 *     the intents with the batching that header describes:
 *     a read crosses on a window miss and fetches a range,
 *     writes coalesce in the window and cross on flush, fill
 *     or close, a directory listing crosses once per
 *     opendir, seek is cursor arithmetic against the window
 *     (a seek away from a dirty window flushes it first -
 *     the one crossing a seek can cause), fstat answers from
 *     the open-time stat block;
 *   - the socket surface of tinycvirt-svc.h.
 *
 * One request is in flight at a time: the client is a
 * synchronous engine, and the queue pair carries that one
 * request and its completion (plus the daemon's unsolicited
 * HELLO).  The protocol itself - tokens, rings of 64 - is
 * not limited to one; the policy is this client's.
 *
 * A session is one life of the service daemon.  The daemon
 * announces a fresh session in its HELLO when it starts; if
 * the session changes (or the service dies) while a request
 * is in flight, that request fails with ECONNRESET, every open
 * handle of the old session goes stale with it, and the
 * state machine moves to RESTARTING until the new session's
 * handshake (HELLO, then CONFIG) has completed.
 */
#include "tinycvirt-svc-int.h"
#include "tinycsvc-peer.h" /* the ledger's snapshot decision
                            * section accessors */
#include <errno.h>

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* the deployment marker (see tinycvirt-svc.h) */
const int __tinycsvc_required = 1;

/* ---------------------------------------------------------- */
/* State                                                       */
/* ---------------------------------------------------------- */

static tinycplat_stdio_svc_state_t svc_state_var =
    TINYCPLAT_STDIO_SVC_CLOSED;
static int svc_disabled;      /* an explicit disable stands */
static int svc_machine_up;    /* the machine was started */
static int svc_guest_dead;    /* the machine reported death */
static uint64_t svc_session;  /* current daemon session, 0 = none */
static uint32_t svc_caps;     /* TINYCSVC_CAP_* at READY */
static int svc_stage;         /* handshake stage: 0 = idle,
                               * 1 = HELLO seen, CONFIG sent,
                               * 2 = CONFIG answered */
static int svc_rehello_asked; /* this stage-0 episode has
                               * already asked the daemon
                               * to re-post its HELLO */
static uint64_t svc_token = 1;
static uint64_t svc_generation = 1;  /* bumped per session */
static uint64_t svc_n_requests;
static uint64_t svc_n_restarts;

static struct tinycvirt_svc_options svc_opts;
static int svc_have_opts;
static const void *svc_image;
static unsigned long svc_image_size;

/* The two-stage boot's decision bookkeeping (the ledger's
 * snap section, tinycsvc-peer.h).  svc_state_var stays the
 * underlying state (STARTING or RESTARTING) while a wait is
 * open; the reported state is STAGE1 exactly while
 * svc_snap_stage is 1. */
static int svc_snap_stage;      /* 0 = no wait tracked,
                                 * 1 = wait open, STAGE1
                                 * reported, decision not yet
                                 * given, 2 = decision given,
                                 * the first stage is acting */
static uint32_t svc_snap_seq;   /* the first-stage boot
                                 * sequence tracked */
static struct tinycsvc_snap_info svc_snap_info; /* the
                                 * wait's information, as
                                 * published by the first
                                 * stage (last_result refreshed
                                 * from the ledger's result
                                 * word) */
static int svc_snap_consulting; /* the decision callback is
                                 * on the stack: state queries
                                 * report, they do not drive */
static int32_t svc_snap_refusal; /* a refused restore's
                                 * named result, for enable to
                                 * return; 0 = none pending */

/* A full memory barrier, spelled per architecture: the
 * window's contents must be visible to the other side
 * before the index that publishes them moves.  The platform
 * surface names the barrier only on aarch64 (tinycplat_dsb);
 * the other spellings are the architectures' own fence
 * instructions, issued here directly. */
#if defined(TINYCPLAT_ARCH_AARCH64)
#define svc_barrier() tinycplat_dsb()
#elif defined(TINYCPLAT_ARCH_X86_64)
#define svc_barrier() __asm__ volatile("mfence" ::: "memory")
#elif defined(TINYCPLAT_ARCH_RISCV64)
#define svc_barrier() __asm__ volatile("fence" ::: "memory")
#else
#define svc_barrier() __asm__ volatile("" ::: "memory")
#endif

/* ---------------------------------------------------------- */
/* The shared window                                           */
/* ---------------------------------------------------------- */

static volatile struct tinycsvc_hdr *svc_hdr(void)
{
    return (volatile struct tinycsvc_hdr *)
        tinycvirt_svc_machine_window();
}

static volatile struct tinycsvc_desc *svc_req_ring(void)
{
    return (volatile struct tinycsvc_desc *)
        (tinycvirt_svc_machine_window() + TINYCSVC_REQ_OFF);
}

static volatile struct tinycsvc_desc *svc_cmp_ring(void)
{
    return (volatile struct tinycsvc_desc *)
        (tinycvirt_svc_machine_window() + TINYCSVC_CMP_OFF);
}

static volatile uint8_t *svc_data(void)
{
    return tinycvirt_svc_machine_window() + TINYCSVC_DATA_OFF;
}

static void svc_desc_out(struct tinycsvc_desc *dst,
                         volatile struct tinycsvc_desc *src)
{
    unsigned i;
    uint8_t *d = (uint8_t *)dst;
    volatile uint8_t *s = (volatile uint8_t *)src;
    for (i = 0; i < sizeof(*dst); i++)
        d[i] = s[i];
}

static void svc_desc_in(volatile struct tinycsvc_desc *dst,
                        const struct tinycsvc_desc *src)
{
    unsigned i;
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (i = 0; i < sizeof(*dst); i++)
        d[i] = s[i];
}

/* ---------------------------------------------------------- */
/* Blocking waits                                              */
/* ---------------------------------------------------------- */

/* Every blocking wait in this client - for a request's
 * completion, for the daemon's HELLO, for readiness - runs
 * through the wait/set pair below, in the shape of the
 * platform library's wait/set face: wait blocks only in the
 * normal flow and reports a spent budget to its caller;
 * set is callable from any context, the service machine's
 * event handling included; the latch is set by the event
 * side, so a set that lands before a wait is observed by
 * that wait, never lost.
 *
 * The pair is a minimal in-TU stand-in for that face: the
 * latch is real, and the wait half resolves to bounded
 * machine-pump slices - this client's service machine only
 * makes progress while the host runs it, so pumping is the
 * wait's body here.  When the platform face is consumed,
 * the two bodies below are replaced by it and no call site
 * in this file changes. */
#define SVC_PUMP_SLICE  200000ul   /* exits per pump slice */

static volatile unsigned svc_wait_latch;

static void svc_wait_set(void)
{
    svc_wait_latch = 1;
    svc_barrier();
}

/* Run up to `slices` pump slices; a latched set shortens
 * the wait (the caller then re-checks its own condition -
 * the latch says something landed, never what).  Returns
 * 0, or -1 when the machine reported the service gone. */
static int svc_wait_pump(unsigned slices)
{
    unsigned i;
    for (i = 0; i < slices; i++) {
        /* A slice of pumping always runs: the latch shortens
         * the wait between slices, it never replaces a slice.
         * A wait that returned on a stale latch without
         * pumping would starve the very machine whose
         * progress the caller is waiting on (the daemon's
         * HELLO after a restart is the case that bites: the
         * latch sits set from the old life's last doorbell,
         * and a bounded retry loop above this wait then
         * spends all its retries without driving the new
         * life at all). */
        if (tinycvirt_svc_machine_pump(SVC_PUMP_SLICE) < 0)
            return -1;
        if (svc_wait_latch) {
            svc_wait_latch = 0;
            return 0;
        }
    }
    return 0;
}

/* ---------------------------------------------------------- */
/* Session loss and the handshake                              */
/* ---------------------------------------------------------- */

static void svc_enter_restarting(void)
{
    if (svc_state_var == TINYCPLAT_STDIO_SVC_READY)
        svc_state_var = TINYCPLAT_STDIO_SVC_RESTARTING;
    else if (svc_state_var == TINYCPLAT_STDIO_SVC_STARTING)
        svc_state_var = TINYCPLAT_STDIO_SVC_RESTARTING;
    svc_stage = 0;
    svc_rehello_asked = 0;
    svc_session = 0;
    svc_caps = 0;
    svc_generation++;
    /* a loss voids any boot-decision wait being tracked:
     * the next life's first stage opens its own, with a new
     * sequence */
    svc_snap_stage = 0;
    svc_snap_refusal = 0;
}

/* Collect one completion if the ring holds one.  Returns 1
 * and fills *out (and *is_hello) when it did.  HELLO is
 * consumed here, never handed to a caller: it advances the
 * handshake bookkeeping instead. */
static int svc_take_completion(struct tinycsvc_desc *out,
                               int *is_hello)
{
    volatile struct tinycsvc_hdr *h = svc_hdr();
    struct tinycsvc_desc d;
    *is_hello = 0;
    if (h->cmp_tail == h->cmp_head)
        return 0;
    svc_desc_out(&d, &svc_cmp_ring()[h->cmp_tail % TINYCSVC_RING_SLOTS]);
    h->cmp_tail = h->cmp_tail + 1;
    if (d.op == TINYCSVC_OP_HELLO) {
        *is_hello = 1;
        if (svc_session != 0 && d.handle != svc_session) {
            /* a new daemon life under an old state: the
             * drop the in-flight waiters are about to see */
            svc_enter_restarting();
        }
        /* adopt the session, nothing more: advancing the
         * handshake (svc_stage) is the progress path's
         * business, one step per drive.  Advancing it here,
         * inside an unrelated call's completion drain, let
         * a fast-restarting daemon carry the framework from
         * the drop to the edge of READY before the program
         * could ever observe RESTARTING - the state the
         * lifecycle contract promises it can see (measured
         * on the peer seat: the state query right after the
         * kill call returned READY and the ENOTCONN gate
         * never showed). */
        svc_session = d.handle;


        return 1;
    }
    *out = d;
    svc_wait_set();
    return 1;
}

/* Submit one intent and pump the machine until its
 * completion lands.  Returns 0 with *out filled, or
 * -ECONNRESET when the session was lost under the request.
 *
 * The wait's expiry is the service's own liveness, never a
 * count of pump slices: a slice budget is denominated in
 * this side's clock, and under emulation that clock and
 * the service's pace disagree - the calibration behind the
 * peer seats' clock reads the virtual TSC slow under load,
 * so a counted budget spent itself on a service that was
 * merely slow (measured: calls failing under load while
 * the service booted on and answered, round 262's D2).
 * The wait therefore runs while the machine reports the
 * service alive, and the machine's death watch - the
 * ledger heartbeat gone stale past its window, the
 * announced-restart word - is the bound: a service that
 * stops answering trips it, and the call fails by the same
 * name as a session lost any other way (the lifecycle
 * contract gives an in-flight call exactly one failure
 * name; the daemon-kill leg, noticed by HELLO, and the
 * kernel-restart leg, noticed by the pump, must not
 * report different errors for the same loss).  A service
 * that is only slow - a mount under load, the snapshot
 * take's minutes of freeze and write - keeps its
 * heartbeat, and the call waits for the completion however
 * long it takes: the snapshot take rides this same wait
 * for that reason, with no budget of its own. */
static int svc_call(struct tinycsvc_desc *req,
                    struct tinycsvc_desc *out)
{
    volatile struct tinycsvc_hdr *h = svc_hdr();
    uint64_t token = svc_token++;
    uint64_t issued = svc_session;  /* the session this
                                     * call is issued under */

    req->token = token;
    svc_desc_in(&svc_req_ring()[h->req_head % TINYCSVC_RING_SLOTS],
                req);
    svc_barrier();
    h->req_head = h->req_head + 1;
    svc_n_requests++;
    tinycvirt_svc_machine_doorbell();

    for (;;) {
        struct tinycsvc_desc d;
        int is_hello;
        /* drain first: the completion may already sit there */
        while (svc_take_completion(&d, &is_hello)) {
            if (is_hello) {
                /* a HELLO that changes the session under
                 * the call loses it: a new daemon life
                 * began while the request was in flight.
                 * A HELLO of the same session - the boot
                 * post landing late, or the re-post this
                 * side's own re-hello ask drew - is not a
                 * loss: it is drained and the call goes
                 * on.  (The re-post is what makes the
                 * distinction load-bearing: in RESTARTING
                 * the CONFIG retry can now meet a HELLO
                 * of the very session it is adopting, and
                 * reading that as a loss wedged the
                 * handshake at the CONFIG stage for good,
                 * measured on the peer1 seat.) */
                if (svc_session != issued)
                    return -ECONNRESET;  /* lost under us */
                continue;
            }
            if (d.token == token) {
                *out = d;
                return 0;
            }
            /* a completion for nobody: the serialized client
             * never has two in flight, so this is stale */
        }
        if (svc_wait_pump(1) < 0) {
            svc_guest_dead = 1;
            svc_enter_restarting();
            return -ECONNRESET;
        }
    }
}

/* Ask the daemon to post its HELLO again.  The daemon
 * posts HELLO once, when it starts; on the peer seats
 * disable tears down only this side (the daemon is not
 * stopped, not signalled, not touched), so a re-enable
 * faces a daemon whose one HELLO an earlier enable
 * already consumed - a wait for another would run the
 * guard out on an empty ring.  The ask is one intent on
 * the request ring, fire and forget: its answer is the
 * HELLO completion itself, consumed by the same stage-0
 * path that consumes the boot HELLO.  It is asked once
 * per stage-0 episode (svc_rehello_asked, reset wherever
 * the episode's state is reset); the daemon's own rule -
 * no second HELLO while one is outstanding - keeps an
 * ask that races the boot post from doubling it. */
static void svc_ask_rehello(void)
{
    volatile struct tinycsvc_hdr *h = svc_hdr();
    struct tinycsvc_desc req;

    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_REHELLO;
    req.token = svc_token++;
    svc_desc_in(&svc_req_ring()[h->req_head % TINYCSVC_RING_SLOTS],
                &req);
    svc_barrier();
    h->req_head = h->req_head + 1;
    svc_n_requests++;
    tinycvirt_svc_machine_doorbell();
}

/* Drive the framework one step.  Used by enable (which
 * loops it) and by the state query (which runs a bounded
 * amount of it per call).  Returns the state afterwards.
 *
 * In READY the step is one bounded machine pump.  The pump
 * is the client's one normal-flow drive point, and seats
 * hang work on its head that exists only there - on the
 * peer seat, the resource-request dispatch: requests the
 * service side raises while the flat program has no
 * channel call of its own in flight.  Without a READY
 * drive, a program whose flow is polling the state query
 * starves that work for as long as it polls (measured on
 * the peer seat: the resource callback never ran in READY,
 * and only ever fired when unrelated channel traffic - or
 * a drop into RESTARTING - happened to pump).  A machine
 * that reports the service gone is recorded the way
 * svc_call records it; the restart itself is the
 * RESTARTING arm's business, below. */
/* The reported state: STAGE1 exactly while a boot-decision
 * wait is open and not yet answered, the underlying state
 * otherwise. */
static tinycplat_stdio_svc_state_t svc_reported(void)
{
    if (svc_snap_stage == 1)
        return TINYCPLAT_STDIO_SVC_STAGE1;
    return svc_state_var;
}

/* One step of the two-stage boot's decision, run inside
 * STARTING/RESTARTING before the handshake step - the same
 * one-step-per-drive discipline the handshake itself keeps,
 * so a program polling the state query observes STAGE1,
 * and its callback runs from a drive, never from interrupt
 * context.  Returns 1 when the step consumed the drive.
 *
 * The sequence the ledger carries pairs the decision with
 * the wait: a decision counts only for the boot sequence it
 * answers, and a wait this side already answered is closed
 * when the ledger's section clears (the full kernel's
 * daemon clears it as it starts, on the full-boot path and
 * after a restore alike) or when a newer boot supersedes
 * it.  A refused restore leaves the wait open with the
 * refusal in the result word; the step then reports STAGE1
 * again and the program is consulted again, with the
 * refusal in the information's last_result. */
static int svc_snap_step(void)
{
    uint32_t st = 0, seq = 0;
    int32_t result = 0;
    /* the read below refreshes the information block from
     * the ledger; a refusal recorded for the pending
     * consultation survives it */
    int32_t keep_lr = svc_snap_info.last_result;

    if (tinycsvc_peer_snap_read(&st, &seq, &result,
                                &svc_snap_info) != 0)
        return 0;                      /* no peer ledger */
    if (svc_snap_stage == 1)
        svc_snap_info.last_result = keep_lr;

    if (svc_snap_stage == 2) {
        /* the decision is with the first stage */
        if (st == TINYCSVC_SNAP_ST_NONE || seq != svc_snap_seq) {
            svc_snap_stage = 0;        /* the wait is over */
            return 0;                  /* the handshake's step */
        }
        if (result != 0) {
            /* the chosen restore was refused; the wait is
             * still open.  Report it once more, and let
             * enable return the refusal if it is the drive
             * that sees it first. */
            svc_snap_refusal = result;
            svc_snap_info.last_result = result;
            svc_snap_stage = 1;
            return 1;
        }
        /* still acting on the decision: pace the drive the
         * way the handshake's waits are paced.  One step
         * pumps the same eight slices the HELLO wait pumps
         * per drive: on the full-boot path this wait is
         * closed only when the full kernel's daemon clears
         * the ledger as it starts, a whole service boot
         * after the decision, and a one-slice quantum
         * starves that span inside enable's guard (the
         * hash-refused restore leg of the peer snapshot suite
         * died exactly there: the decision was posted, the
         * full kernel was still in early boot when the
         * guard ran out). */
        if (svc_wait_pump(8) < 0) {
            svc_guest_dead = 1;
            svc_enter_restarting();
        }
        return 1;
    }

    if (svc_snap_stage == 1) {
        /* STAGE1 was reported; this drive consults.  With
         * no callback the decision is the full boot, by the
         * settled rule.  Any return but RESTORE is read as
         * CONTINUE: the decision is a choice between the
         * two, and the full boot is the default of the
         * pair. */
        int dec = TINYCSVC_SNAP_DEC_CONTINUE;
        if (st != TINYCSVC_SNAP_ST_WAITING || seq != svc_snap_seq) {
            svc_snap_stage = 0;        /* the wait vanished */
            return 0;
        }
        if (svc_have_opts && svc_opts.on_snap_decide) {
            svc_snap_consulting = 1;
            dec = svc_opts.on_snap_decide(&svc_snap_info,
                                          svc_opts.snap_decide_ctx);
            svc_snap_consulting = 0;
        }
        if (dec != TINYCSVC_SNAP_DEC_RESTORE)
            dec = TINYCSVC_SNAP_DEC_CONTINUE;
        svc_snap_refusal = 0;   /* the consultation has seen
                                 * any pending refusal */
        tinycsvc_peer_snap_decide(seq, (uint32_t)dec);
        svc_snap_stage = 2;
        return 1;
    }

    /* no wait tracked: a fresh one? */
    if (st == TINYCSVC_SNAP_ST_WAITING) {
        svc_snap_info.last_result = result;
        svc_snap_seq = seq;
        svc_snap_stage = 1;
        return 1;                      /* report STAGE1 */
    }
    return 0;
}

static tinycplat_stdio_svc_state_t svc_progress(void)
{
    if (svc_state_var == TINYCPLAT_STDIO_SVC_READY) {
        if (tinycvirt_svc_machine_pump(SVC_PUMP_SLICE) < 0) {
            svc_guest_dead = 1;
            svc_enter_restarting();
        }
        return svc_state_var;
    }


    if (svc_state_var != TINYCPLAT_STDIO_SVC_STARTING
        && svc_state_var != TINYCPLAT_STDIO_SVC_RESTARTING)
        return svc_state_var;
    if (svc_guest_dead) {
        /* the service itself went away: stand this side's
         * machinery down and claim the seat again */
        tinycvirt_svc_machine_stop();
        svc_guest_dead = 0;
        if (tinycvirt_svc_machine_start(svc_image, svc_image_size)
            != 0) {
            svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
            svc_machine_up = 0;
            return svc_state_var;
        }
    }
    /* the two-stage boot's decision comes before the
     * handshake: while a wait is open the service does not
     * exist yet, so there is no HELLO to adopt */
    if (svc_snap_step())
        return svc_reported();
    if (svc_stage == 0) {
        /* one step: adopt the daemon's HELLO.  The
         * handshake advances one stage per progress drive,
         * so polling the state query observes each state
         * the contract names; a drive that fell through
         * into CONFIG here could traverse a whole restart
         * inside a single query call and hide RESTARTING
         * from the program waiting on it. */
        unsigned slices;
        if (svc_session == 0) {
            for (slices = 0; slices < 8; slices++) {
                struct tinycsvc_desc d;
                int is_hello = 0;
                int got = svc_take_completion(&d, &is_hello);
                if (got && is_hello)
                    break;
                if (svc_wait_pump(1) < 0) {
                    svc_guest_dead = 1;
                    return svc_state_var;
                }
            }
            if (svc_session == 0 && !svc_rehello_asked) {
                /* no HELLO is on its way: the one the
                 * daemon posted at its start was consumed
                 * by an earlier enable, and the detach in
                 * between was this side's alone.  Ask for
                 * it again, once per episode. */
                svc_ask_rehello();
                svc_rehello_asked = 1;
            }
        }
        if (svc_session != 0) {
            svc_stage = 1;
            svc_rehello_asked = 0;
        }
        return svc_reported();


    }
    if (svc_stage == 1) {
        /* HELLO is in: send CONFIG with the network identity
         * in force now, and the entropy the options offer -
         * after a snapshot restore this is how the restored
         * service gets its identity and a reseeded pool */
        struct tinycsvc_desc req, cmp;
        volatile struct tinycsvc_net_config *cfg =
            (volatile struct tinycsvc_net_config *)svc_data();
        int rc;
        memset(&req, 0, sizeof req);
        memset((void *)cfg, 0, sizeof *cfg);
        cfg->ip = svc_opts.ip;
        cfg->netmask = svc_opts.netmask;
        cfg->gateway = svc_opts.gateway;
        cfg->dns_ip = svc_opts.dns_ip;
        cfg->dns_port = (uint16_t)((svc_opts.dns_port >> 8)
                        | (svc_opts.dns_port << 8));
        cfg->reserved = 0;
        if (svc_opts.entropy && svc_opts.entropy_size) {
            uint32_t n = svc_opts.entropy_size
                > TINYCSVC_CONFIG_ENTROPY_MAX
                ? TINYCSVC_CONFIG_ENTROPY_MAX
                : (uint32_t)svc_opts.entropy_size;
            const uint8_t *e = (const uint8_t *)svc_opts.entropy;
            uint32_t i;
            for (i = 0; i < n; i++)
                cfg->entropy[i] = e[i];
            cfg->entropy_len = n;
        }
        req.op = TINYCSVC_OP_CONFIG;
        req.length = sizeof(*cfg);
        svc_stage = 2;
        rc = svc_call(&req, &cmp);
        if (rc != 0)
            return svc_reported();     /* stays RESTARTING */
        svc_caps = (uint32_t)cmp.aux;
        svc_stage = 0;
        if (svc_state_var == TINYCPLAT_STDIO_SVC_RESTARTING)
            svc_n_restarts++;
        svc_state_var = TINYCPLAT_STDIO_SVC_READY;
    }
    return svc_reported();
}

/* ---------------------------------------------------------- */
/* Enable / disable / query                                    */
/* ---------------------------------------------------------- */

#define SVC_IP(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) \
    | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

static void svc_opts_defaults(struct tinycvirt_svc_options *o)
{
    memset(o, 0, sizeof *o);
    o->enable = 1;
    o->ip = SVC_IP(10, 0, 2, 15);
    o->netmask = SVC_IP(255, 255, 255, 0);
    o->gateway = SVC_IP(10, 0, 2, 2);
    o->dns_ip = SVC_IP(10, 0, 2, 3);
    o->dns_port = 53;
}

int tinycvirt_svc_enable(const struct tinycvirt_svc_options *opts)
{
    struct tinycvirt_svc_options o;

    if (svc_state_var == TINYCPLAT_STDIO_SVC_READY)
        return 0;
    svc_opts_defaults(&o);
    if (opts) {
        if (opts->image) {
            o.image = opts->image;
            o.image_size = opts->image_size;
        }
        if (opts->ip) o.ip = opts->ip;
        if (opts->netmask) o.netmask = opts->netmask;
        if (opts->gateway) o.gateway = opts->gateway;
        if (opts->dns_ip) o.dns_ip = opts->dns_ip;
        if (opts->dns_port) o.dns_port = opts->dns_port;
        if (opts->on_snap_decide) {
            o.on_snap_decide = opts->on_snap_decide;
            o.snap_decide_ctx = opts->snap_decide_ctx;
        }
        if (opts->entropy && opts->entropy_size) {
            o.entropy = opts->entropy;
            o.entropy_size = opts->entropy_size;
        }
        o.enable = opts->enable;
    }
    if (!o.enable) {
        svc_disabled = 1;
        return 0;
    }
    svc_disabled = 0;

    /* resolve the image: the caller's, or the handoff's */
    svc_image = o.image;
    svc_image_size = o.image_size;
    if (!svc_image) {
        const struct tinycplat_bootinfo *bi = tinycplat_bootinfo();
        if (!bi || !bi->svc_image_base || !bi->svc_image_size)
            return TINYCVIRT_SVC_E_NOIMAGE;
        svc_image = (const void *)(unsigned long)bi->svc_image_base;
        svc_image_size = (unsigned long)bi->svc_image_size;
    }
    {
        const struct tinycvirt_svc_image_hdr *h =
            (const struct tinycvirt_svc_image_hdr *)svc_image;
        if (svc_image_size < sizeof *h
            || h->magic != TINYCVIRT_SVC_IMAGE_MAGIC
            || h->version != TINYCVIRT_SVC_IMAGE_VERSION
            || h->kernel_off + h->kernel_size > svc_image_size
            || h->initrd_off + h->initrd_size > svc_image_size
            || h->dtb_off + h->dtb_size > svc_image_size)
            return TINYCVIRT_SVC_E_BADIMAGE;
    }
    svc_opts = o;
    svc_have_opts = 1;

    if (!svc_machine_up) {
        int rc = tinycvirt_svc_machine_start(svc_image,
                                             svc_image_size);
        if (rc != 0)
            return rc;
        svc_machine_up = 1;
    }
    svc_state_var = TINYCPLAT_STDIO_SVC_STARTING;
    svc_stage = 0;
    svc_rehello_asked = 0;
    svc_session = 0;
    svc_snap_stage = 0;
    svc_snap_refusal = 0;
    /* The bring-up waits on the peer, and its expiry is the
     * peer's progress, not a count of drives: a drive's pump
     * slices are denominated in this side's clock, which
     * under emulation runs ahead of the service's pace
     * under load, so a counted guard spent itself while the
     * service was still booting exactly as it should
     * (round 262's D2).  A drive on which the peer moved -
     * a session adopted, the handshake stage advanced, a
     * snapshot wait opened or its sequence superseded - is
     * progress, and the wait runs on; the loss bookkeeping
     * only ever clears those markers, never sets them, so a
     * loss cannot masquerade as its own recovery.  What
     * ends the wait without READY is the machine twice
     * reporting the peer gone with no progress in between:
     * the first report closes the life that was being
     * waited on and the state machine claims the seat again
     * for the next one, which is the RESTARTING contract;
     * a second report, after a whole liveness window of the
     * new claim produced nothing, is the peer not coming,
     * and enable fails with the TINYCVIRT_E_STATE it has
     * always returned for a bring-up that did not arrive.
     * A merely slow peer trips neither report: its worker's
     * heartbeat starts inside the arming grace, and the
     * death watch fires only on silence. */
    {
        unsigned dead_reports = 0;
        uint64_t seen_session = svc_session;
        int seen_stage = svc_stage;
        int seen_snap_stage = svc_snap_stage;
        uint32_t seen_snap_seq = svc_snap_seq;

        for (;;) {
            int reclaim = svc_guest_dead;
            int progressed;

            if (svc_progress() == TINYCPLAT_STDIO_SVC_READY)
                return 0;
            if (svc_snap_refusal) {
                /* the program's chosen restore was refused
                 * at the first stage; the wait stays open
                 * in STAGE1 for a different choice */
                int32_t r = svc_snap_refusal;
                svc_snap_refusal = 0;
                return (int)r;
            }
            if (svc_state_var == TINYCPLAT_STDIO_SVC_CLOSED)
                return TINYCVIRT_E_STATE;
            progressed = (svc_session != 0 && seen_session == 0)
                      || (svc_stage > seen_stage)
                      || (svc_snap_stage != 0 && seen_snap_stage == 0)
                      || (svc_snap_seq != seen_snap_seq);
            seen_session = svc_session;
            seen_stage = svc_stage;
            seen_snap_stage = svc_snap_stage;
            seen_snap_seq = svc_snap_seq;
            if (progressed)
                dead_reports = 0;
            else if (reclaim && ++dead_reports >= 2)
                return TINYCVIRT_E_STATE;
        }
    }
}

int tinycvirt_svc_disable(void)
{
    if (svc_machine_up) {
        tinycvirt_svc_machine_stop();
        svc_machine_up = 0;
    }
    svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
    svc_stage = 0;
    svc_rehello_asked = 0;
    svc_session = 0;
    svc_caps = 0;
    svc_disabled = 1;
    svc_generation++;
    svc_snap_stage = 0;
    svc_snap_refusal = 0;
    return 0;
}

tinycplat_stdio_svc_state_t tinycvirt_svc_state(void)
{
    if (svc_state_var == TINYCPLAT_STDIO_SVC_READY) {
        /* one bounded progress drive, then the state it
         * leaves: the query's contract is unchanged (it
         * reports the state machine, never waits on a
         * request), and the stdio gate's query stays the
         * pure read it is documented to be - this drive is
         * the state query's own, the same kind it already
         * runs in the transient states below. */
        svc_progress();
        return svc_state_var;
    }
    if (svc_state_var == TINYCPLAT_STDIO_SVC_STARTING
        || svc_state_var == TINYCPLAT_STDIO_SVC_RESTARTING) {
        /* one progress drive per query: the header's word
         * is "briefly".  The drive this replaced looped up
         * to 24 progress calls - with one-stage-per-drive
         * progress that still traversed a whole restart
         * inside a single query when the daemon was already
         * back, so the program polling for the restart
         * could never observe RESTARTING at all (measured
         * on the peer seat).  Polling the query repeatedly
         * is the documented wait; each poll advances the
         * handshake one step.  A query from inside the
         * snapshot decision callback is the one exception:
         * it reports the wait it is deciding, and drives
         * nothing - driving here would consult the callback
         * again from inside itself. */
        if (svc_snap_consulting)
            return TINYCPLAT_STDIO_SVC_STAGE1;
        return svc_progress();
    }
    return svc_state_var;
}

uint32_t tinycvirt_svc_capabilities(void)
{
    return svc_state_var == TINYCPLAT_STDIO_SVC_READY
           ? svc_caps : 0;
}

void tinycvirt_svc_stats(struct tinycvirt_svc_stats *out)
{
    uint64_t exits = 0, doorbells = 0;
    tinycvirt_svc_machine_stats(&exits, &doorbells);
    out->exits = exits;
    out->requests = svc_n_requests;
    out->restarts = svc_n_restarts;
    out->doorbells = doorbells;
}

/* The gate query the stdio surface consumes: a pure read.
 * Progress is driven by tinycvirt_svc_state() and by the
 * client's own calls, never as a side effect of the gate -
 * a file call that finds the service down must fail with
 * the state it found, not with the outcome of a wait. */
static tinycplat_stdio_svc_state_t svc_gate_query(void *ctx)
{
    (void)ctx;
    return svc_state_var;
}

static int svc_bound;
void tinycvirt_svc_bind_stdio(void)
{
    if (svc_bound)
        return;
    svc_bound = 1;
    tinycplat_stdio_bind_fs(&tinycsvc_fs_ops);
    tinycplat_stdio_bind_fs_gate(svc_gate_query, 0);
}

/* Bring the service to READY for a client call, or report
 * why not, as an errno value: the lazy arm (a linked client
 * with a handoff image and no explicit disable) enables
 * with defaults; every other not-READY state fails at once
 * with the gate's own vocabulary. */
static int svc_ensure(int starting_call)
{
    tinycvirt_svc_bind_stdio();
    if (svc_state_var == TINYCPLAT_STDIO_SVC_READY)
        return 0;
    if (svc_state_var == TINYCPLAT_STDIO_SVC_CLOSED
        && !svc_disabled) {
        if (tinycvirt_svc_enable(0) == 0
            && svc_state_var == TINYCPLAT_STDIO_SVC_READY)
            return 0;
    }
    return starting_call ? ENOTCONN : ECONNRESET;
}

/* Ask the running service to snapshot itself (see
 * tinycvirt-svc.h).  The intent is an ordinary channel
 * call; the answer's information block rides the data area.
 * The wait is svc_call's own: the daemon's freeze and write
 * take as long as they take, and a daemon that stops
 * answering is a lost service by the same rule as every
 * other call. */
static void svc_data_out(uint8_t *dst, uint32_t off, uint32_t n);
int tinycvirt_svc_snapshot_take(struct tinycsvc_snap_info *info_out)
{
    struct tinycsvc_desc req, cmp;
    int rc = svc_ensure(1);
    if (rc != 0)
        return -rc;
    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_SNAPSHOT;
    if (svc_call(&req, &cmp) != 0)
        return -ECONNRESET;
    if (cmp.status < 0)
        return (int)cmp.status;
    if (info_out) {
        if (cmp.length >= sizeof *info_out)
            svc_data_out((uint8_t *)info_out, 0,
                         (uint32_t)sizeof *info_out);
        else
            memset(info_out, 0, sizeof *info_out);
    }
    return 0;
}

/* ---------------------------------------------------------- */
/* File operations (the tinycplat-stdio.h binding table)       */
/* ---------------------------------------------------------- */

#define SVC_MAX_FILES 8
#define SVC_WIN_SIZE  16384u

struct svc_file {
    int used;
    uint64_t generation;
    uint64_t handle;
    uint64_t size;
    uint32_t mode;
    uint64_t mtime;       /* as reported at open */
    uint64_t pos;         /* the binding cursor */
    uint64_t win_off;     /* file offset the window covers */
    uint32_t win_len;     /* valid bytes in the window */
    uint32_t dirty_lo, dirty_hi;  /* dirty span in the window */
    int dirty;
    int append;
    uint8_t win[SVC_WIN_SIZE];
};

static struct svc_file svc_files[SVC_MAX_FILES];

/* move bytes between a user buffer and the shared data area */
static void svc_data_out(uint8_t *dst, uint32_t off, uint32_t n)
{
    volatile uint8_t *s = svc_data() + off;
    uint32_t i;
    for (i = 0; i < n; i++)
        dst[i] = s[i];
}

static void svc_data_in(uint32_t off, const uint8_t *src, uint32_t n)
{
    volatile uint8_t *d = svc_data() + off;
    uint32_t i;
    for (i = 0; i < n; i++)
        d[i] = src[i];
    svc_barrier();
}

/* one ranged transfer against the daemon */
static int svc_range(struct svc_file *f, uint32_t op,
                     uint64_t off, uint32_t len, uint64_t *moved)
{
    struct tinycsvc_desc req, cmp;
    memset(&req, 0, sizeof req);
    req.op = op;
    req.handle = f->handle;
    req.offset = off;
    req.length = len;
    if (svc_call(&req, &cmp) != 0)
        return -ECONNRESET;
    if (cmp.status < 0)
        return (int)cmp.status;
    *moved = cmp.length;
    return 0;
}

static int svc_flush(struct svc_file *f)
{
    uint64_t moved = 0;
    int rc;
    if (!f->dirty)
        return 0;
    svc_data_in(0, f->win + f->dirty_lo, f->dirty_hi - f->dirty_lo);
    rc = svc_range(f, TINYCSVC_OP_WRITE,
                   f->win_off + f->dirty_lo,
                   f->dirty_hi - f->dirty_lo, &moved);
    if (rc != 0)
        return rc;
    f->dirty = 0;
    f->dirty_lo = f->dirty_hi = 0;
    return 0;
}

static int svc_fresh(struct svc_file *f);

/* Push every open file's dirty window to the daemon.
 * Path-observable operations (stat by path, directory
 * listing, a second open of the same object) read the
 * daemon's state, and the binding's contract is the
 * bound-stdio one: bytes a caller has written and flushed
 * at the stdio layer are visible to them.  Without this,
 * a stat between fflush and fclose would observe the
 * file as it was before the write. */
static int svc_flush_all(void)
{
    int i;
    for (i = 0; i < SVC_MAX_FILES; i++) {
        struct svc_file *f = &svc_files[i];
        if (f->used && f->dirty && svc_fresh(f)) {
            if (svc_flush(f) != 0)
                return -ECONNRESET;
        }
    }
    return 0;
}



/* fetch the window covering [pos, pos+want) from the daemon */
static int svc_fill(struct svc_file *f)
{
    uint64_t moved = 0;
    int rc = svc_range(f, TINYCSVC_OP_READ, f->pos,
                       SVC_WIN_SIZE, &moved);
    if (rc != 0)
        return rc;
    if (moved > SVC_WIN_SIZE)
        moved = SVC_WIN_SIZE;
    svc_data_out(f->win, 0, (uint32_t)moved);
    f->win_off = f->pos;
    f->win_len = (uint32_t)moved;
    return 0;
}

static void *svc_open(const char *path, unsigned flags, int *err)
{
    struct svc_file *f = 0;
    struct tinycsvc_desc req, cmp;
    unsigned oflags = 0;
    int i, rc;

    rc = svc_ensure(1);
    if (rc != 0) {
        *err = rc;
        return 0;
    }
    if (svc_flush_all() != 0) {
        *err = ECONNRESET;
        return 0;
    }


    for (i = 0; path[i]; i++) {
        if (i >= 79) {
            *err = ENAMETOOLONG;
            return 0;
        }
    }
    for (i = 0; i < SVC_MAX_FILES; i++)
        if (!svc_files[i].used) {
            f = &svc_files[i];
            break;
        }
    if (!f) {
        *err = EMFILE;
        return 0;
    }
    if ((flags & (TINYCPLAT_STDIO_FS_READ
                  | TINYCPLAT_STDIO_FS_WRITE))
        == (TINYCPLAT_STDIO_FS_READ | TINYCPLAT_STDIO_FS_WRITE))
        oflags |= TINYCSVC_O_RDWR;
    else if (flags & TINYCPLAT_STDIO_FS_WRITE)
        oflags |= TINYCSVC_O_WRONLY;
    if (flags & TINYCPLAT_STDIO_FS_CREATE)
        oflags |= TINYCSVC_O_CREAT;
    if (flags & TINYCPLAT_STDIO_FS_EXCL)
        oflags |= TINYCSVC_O_EXCL;
    if (flags & TINYCPLAT_STDIO_FS_TRUNC)
        oflags |= TINYCSVC_O_TRUNC;
    if (flags & TINYCPLAT_STDIO_FS_APPEND)
        oflags |= TINYCSVC_O_APPEND;

    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_OPEN;
    req.flags = oflags;
    for (i = 0; path[i]; i++)
        req.path[i] = path[i];
    req.path[i] = 0;
    if (svc_call(&req, &cmp) != 0) {
        *err = ECONNRESET;
        return 0;
    }
    if (cmp.status < 0) {
        *err = (int)-cmp.status;
        return 0;
    }
    memset(f, 0, sizeof *f);
    f->used = 1;
    f->generation = svc_generation;
    f->handle = cmp.handle;
    f->size = cmp.aux;
    f->mode = cmp.stat.mode;
    f->mtime = cmp.stat.mtime;
    if (flags & TINYCPLAT_STDIO_FS_APPEND) {
        f->append = 1;
        f->pos = f->size;
    }
    *err = 0;
    return f;
}

static int svc_fresh(struct svc_file *f)
{
    return f->used && f->generation == svc_generation
           && svc_state_var == TINYCPLAT_STDIO_SVC_READY;
}

static long svc_read(void *vfh, void *buf, unsigned long n)
{
    struct svc_file *f = (struct svc_file *)vfh;
    uint8_t *out = (uint8_t *)buf;
    unsigned long done = 0;

    if (!svc_fresh(f))
        return -ECONNRESET;
    while (done < n) {
        uint64_t off;
        uint32_t avail;
        if (f->pos >= f->win_off
            && f->pos < f->win_off + f->win_len) {
            off = f->pos - f->win_off;
            avail = f->win_len - (uint32_t)off;
            if (avail > n - done)
                avail = (uint32_t)(n - done);
            memcpy(out + done, f->win + off, avail);
            f->pos += avail;
            done += avail;
            continue;
        }
        if (f->pos >= f->size)
            break;                       /* end of file */
        if (svc_flush(f) != 0)
            return -ECONNRESET;
        f->win_len = 0;
        if (svc_fill(f) != 0)
            return -ECONNRESET;
        if (f->win_len == 0)
            break;
    }
    return (long)done;
}

static long svc_write(void *vfh, const void *buf, unsigned long n)
{
    struct svc_file *f = (struct svc_file *)vfh;
    const uint8_t *in = (const uint8_t *)buf;
    unsigned long done = 0;

    if (!svc_fresh(f))
        return -ECONNRESET;
    if (f->append)
        f->pos = f->size;
    while (done < n) {
        uint64_t off;
        uint32_t space;
        if (f->pos < f->win_off
            || f->pos >= f->win_off + SVC_WIN_SIZE) {
            if (svc_flush(f) != 0)
                return -ECONNRESET;
            f->win_off = f->pos;
            f->win_len = 0;
            f->dirty = 0;
            f->dirty_lo = f->dirty_hi = 0;
        }
        off = f->pos - f->win_off;
        space = SVC_WIN_SIZE - (uint32_t)off;
        if (space > n - done)
            space = (uint32_t)(n - done);
        memcpy(f->win + off, in + done, space);
        if (!f->dirty) {
            f->dirty = 1;
            f->dirty_lo = (uint32_t)off;
            f->dirty_hi = (uint32_t)off + space;
        } else {
            if ((uint32_t)off < f->dirty_lo)
                f->dirty_lo = (uint32_t)off;
            if ((uint32_t)off + space > f->dirty_hi)
                f->dirty_hi = (uint32_t)off + space;
        }
        if ((uint32_t)off + space > f->win_len)
            f->win_len = (uint32_t)off + space;
        f->pos += space;
        if (f->pos > f->size)
            f->size = f->pos;
        done += space;
        if (off + space >= SVC_WIN_SIZE) {
            if (svc_flush(f) != 0)
                return -ECONNRESET;
        }
    }
    return (long)done;
}

static long long svc_seek(void *vfh, long long off, int whence)
{
    struct svc_file *f = (struct svc_file *)vfh;
    long long target;

    if (!svc_fresh(f))
        return -ECONNRESET;
    if (whence == 0)                        /* SEEK_SET */
        target = off;
    else if (whence == 1)                   /* SEEK_CUR */
        target = (long long)f->pos + off;
    else if (whence == 2)                   /* SEEK_END */
        target = (long long)f->size + off;
    else
        return -EINVAL;
    if (target < 0)
        return -EINVAL;
    if (f->dirty
        && ((uint64_t)target < f->win_off + f->dirty_lo
            || (uint64_t)target > f->win_off + f->dirty_hi)) {
        if (svc_flush(f) != 0)
            return -ECONNRESET;
    }
    f->pos = (uint64_t)target;
    return target;
}

static int svc_close(void *vfh)
{
    struct svc_file *f = (struct svc_file *)vfh;
    int rc = 0;
    if (f->used && f->generation == svc_generation
        && svc_state_var == TINYCPLAT_STDIO_SVC_READY) {
        struct tinycsvc_desc req, cmp;
        rc = svc_flush(f);
        memset(&req, 0, sizeof req);
        req.op = TINYCSVC_OP_CLOSE;
        req.handle = f->handle;
        if (svc_call(&req, &cmp) != 0 && rc == 0)
            rc = -ECONNRESET;
    }
    f->used = 0;
    return rc;
}

static void svc_fill_stat(struct tinycplat_stdio_stat *st,
                          const struct tinycsvc_stat *ws)
{
    memset(st, 0, sizeof *st);
    st->carried = TINYCPLAT_STDIO_STAT_SIZE
                | TINYCPLAT_STDIO_STAT_TYPE
                | TINYCPLAT_STDIO_STAT_MTIME;
    st->size = ws->size;
    st->is_dir = (ws->mode & 0xF000u) == 0x4000u;
    st->mtime = (long long)ws->mtime;
}

static int svc_stat(const char *path,
                    struct tinycplat_stdio_stat *st)
{
    struct tinycsvc_desc req, cmp;
    int i, rc = svc_ensure(1);
    if (rc != 0)
        return rc;
    if (svc_flush_all() != 0)
        return ECONNRESET;


    for (i = 0; path[i]; i++)
        if (i >= 79)
            return ENAMETOOLONG;
    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_STAT_PATH;
    for (i = 0; path[i]; i++)
        req.path[i] = path[i];
    req.path[i] = 0;
    if (svc_call(&req, &cmp) != 0)
        return ECONNRESET;
    if (cmp.status < 0)
        return (int)-cmp.status;
    svc_fill_stat(st, &cmp.stat);
    return 0;
}

static int svc_fstat(void *vfh, struct tinycplat_stdio_stat *st)
{
    struct svc_file *f = (struct svc_file *)vfh;
    struct tinycsvc_stat ws;
    if (!svc_fresh(f))
        return ECONNRESET;
    /* the open-time stat block, its size kept current by
     * the client's own ledger: fstat does not cross the
     * channel */
    memset(&ws, 0, sizeof ws);
    ws.size = f->size;
    ws.mode = f->mode;
    ws.mtime = f->mtime;
    svc_fill_stat(st, &ws);
    return 0;
}

/* ---------------------------------------------------------- */
/* Directory operations                                        */
/* ---------------------------------------------------------- */

#define SVC_MAX_DIRS 2
#define SVC_MAX_DIRENTS 128

struct svc_dir {
    int used;
    uint64_t generation;
    uint32_t count;
    uint32_t next;
    struct tinycsvc_dirent entries[SVC_MAX_DIRENTS];
};

static struct svc_dir svc_dirs[SVC_MAX_DIRS];

static void *svc_opendir(const char *path, int *err)
{
    struct svc_dir *d = 0;
    struct tinycsvc_desc req, cmp;
    uint32_t i;
    int rc = svc_ensure(1);

    if (rc != 0) {
        *err = rc;
        return 0;
    }
    if (svc_flush_all() != 0) {
        *err = ECONNRESET;
        return 0;
    }


    for (i = 0; path[i]; i++)
        if (i >= 79) {
            *err = ENAMETOOLONG;
            return 0;
        }
    for (i = 0; i < SVC_MAX_DIRS; i++)
        if (!svc_dirs[i].used) {
            d = &svc_dirs[i];
            break;
        }
    if (!d) {
        *err = EMFILE;
        return 0;
    }
    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_LIST;
    for (i = 0; path[i]; i++)
        req.path[i] = path[i];
    req.path[i] = 0;
    if (svc_call(&req, &cmp) != 0) {
        *err = ECONNRESET;
        return 0;
    }
    if (cmp.status < 0) {
        *err = (int)-cmp.status;
        return 0;
    }
    if (cmp.aux > SVC_MAX_DIRENTS) {
        *err = EIO;
        return 0;
    }
    memset(d, 0, sizeof *d);
    d->used = 1;
    d->generation = svc_generation;
    d->count = (uint32_t)cmp.aux;
    svc_data_out((uint8_t *)d->entries, 0,
                 d->count * (uint32_t)sizeof(struct tinycsvc_dirent));
    *err = 0;
    return d;
}

static int svc_readdir(void *vdh, struct tinycplat_stdio_dirent *de)
{
    struct svc_dir *d = (struct svc_dir *)vdh;
    struct tinycsvc_dirent *e;
    unsigned i;

    if (!d->used || d->generation != svc_generation)
        return 0;
    if (d->next >= d->count)
        return 0;
    e = &d->entries[d->next];
    for (i = 0; i < TINYCPLAT_STDIO_NAME_MAX - 1 && i < e->name_len
         && e->name[i]; i++)
        de->name[i] = e->name[i];
    de->name[i] = 0;
    de->type = e->type == 4 ? TINYCPLAT_STDIO_DT_DIR
               : e->type == 8 ? TINYCPLAT_STDIO_DT_FILE
               : TINYCPLAT_STDIO_DT_UNKNOWN;
    de->ino = d->next + 1;
    de->cookie = (long)d->next;
    d->next++;
    return 1;
}

static long svc_telldir(void *vdh)
{
    struct svc_dir *d = (struct svc_dir *)vdh;
    return (long)d->next;
}

static int svc_seekdir(void *vdh, long cookie)
{
    struct svc_dir *d = (struct svc_dir *)vdh;
    if (cookie < 0)
        cookie = 0;
    if ((unsigned long)cookie > d->count)
        cookie = (long)d->count;
    d->next = (uint32_t)cookie;
    return 0;
}

static void svc_closedir(void *vdh)
{
    struct svc_dir *d = (struct svc_dir *)vdh;
    d->used = 0;
}

const struct tinycplat_stdio_fs_ops tinycsvc_fs_ops = {
    svc_open, svc_read, svc_write, svc_seek, svc_close,
    svc_stat, svc_fstat, svc_opendir, svc_readdir,
    svc_telldir, svc_seekdir, svc_closedir
};

/* ---------------------------------------------------------- */
/* Socket surface                                              */
/* ---------------------------------------------------------- */

#define SVC_SOCK_CHUNK 49152u

static int svc_sock_call(struct tinycsvc_desc *req,
                         struct tinycsvc_desc *cmp)
{
    if (svc_ensure(0) != 0)
        return -ENOTCONN;
    if (svc_call(req, cmp) != 0)
        return -ECONNRESET;
    if (cmp->status < 0)
        return (int)cmp->status;
    return 0;
}

int tinycvirt_svc_sock_open(int udp, struct tinycvirt_svc_sock *s)
{
    struct tinycsvc_desc req, cmp;
    int rc;
    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_SOCK_OPEN;
    req.aux = udp ? TINYCSVC_SOCK_UDP : TINYCSVC_SOCK_TCP;
    rc = svc_sock_call(&req, &cmp);
    if (rc != 0)
        return rc;
    s->handle = cmp.handle;
    s->is_udp = udp;
    s->is_open = 1;
    return 0;
}

int tinycvirt_svc_sock_connect(struct tinycvirt_svc_sock *s,
                               uint32_t ipv4_be, uint16_t port)
{
    struct tinycsvc_desc req, cmp;
    if (!s->is_open)
        return -ENOTCONN;
    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_SOCK_CONNECT;
    req.handle = s->handle;
    req.aux = ipv4_be;
    req.length = port;
    return svc_sock_call(&req, &cmp);
}

long tinycvirt_svc_sock_send(struct tinycvirt_svc_sock *s,
                             const void *buf, unsigned long len)
{
    const uint8_t *in = (const uint8_t *)buf;
    unsigned long done = 0;
    if (!s->is_open)
        return -ENOTCONN;
    while (done < len) {
        struct tinycsvc_desc req, cmp;
        uint32_t chunk = len - done > SVC_SOCK_CHUNK
                         ? SVC_SOCK_CHUNK : (uint32_t)(len - done);
        int rc;
        svc_data_in(0, in + done, chunk);
        memset(&req, 0, sizeof req);
        req.op = TINYCSVC_OP_SOCK_SEND;
        req.handle = s->handle;
        req.length = chunk;
        rc = svc_sock_call(&req, &cmp);
        if (rc != 0)
            return done ? (long)done : rc;
        if (cmp.length == 0)
            break;
        done += cmp.length;
    }
    return (long)done;
}

long tinycvirt_svc_sock_recv(struct tinycvirt_svc_sock *s,
                             void *buf, unsigned long len)
{
    struct tinycsvc_desc req, cmp;
    int rc;
    if (!s->is_open)
        return -ENOTCONN;
    if (len > SVC_SOCK_CHUNK)
        len = SVC_SOCK_CHUNK;
    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_SOCK_RECV;
    req.handle = s->handle;
    req.length = len;
    rc = svc_sock_call(&req, &cmp);
    if (rc != 0)
        return rc;
    if (cmp.length > len)
        return -EIO;
    svc_data_out((uint8_t *)buf, 0, (uint32_t)cmp.length);
    return (long)cmp.length;
}

int tinycvirt_svc_sock_close(struct tinycvirt_svc_sock *s)
{
    struct tinycsvc_desc req, cmp;
    int rc;
    if (!s->is_open)
        return 0;
    s->is_open = 0;
    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_SOCK_CLOSE;
    req.handle = s->handle;
    rc = svc_sock_call(&req, &cmp);
    return rc;
}

int tinycvirt_svc_dns_resolve(const char *name,
                              uint32_t *ipv4_be_out)
{
    struct tinycsvc_desc req, cmp;
    int i, rc;
    for (i = 0; name[i]; i++)
        if (i >= 79)
            return -ENAMETOOLONG;
    memset(&req, 0, sizeof req);
    req.op = TINYCSVC_OP_DNS;
    for (i = 0; name[i]; i++)
        req.path[i] = name[i];
    req.path[i] = 0;
    rc = svc_sock_call(&req, &cmp);
    if (rc != 0)
        return rc;
    *ipv4_be_out = (uint32_t)cmp.aux;
    return 0;
}

/* ---------------------------------------------------------- */
/* Internal channel access for the framework's other faces     */
/* ---------------------------------------------------------- */

/* One serialized intent round trip for a framework unit that
 * rides this channel beside the file and socket surfaces
 * (tinycvirt-sevsvc.c is the current one): the same readiness
 * gate, the same session-loss vocabulary, the completion's
 * status returned as the call's result.  Internal to the
 * framework - declared in tinycvirt-svc-int.h, not a public
 * surface - so every rider shares the one state machine and
 * the one in-flight discipline instead of growing its own. */
int tinycvirt_svc_call_raw(struct tinycsvc_desc *req,
                           struct tinycsvc_desc *cmp)
{
    if (svc_ensure(0) != 0)
        return -ENOTCONN;
    if (svc_call(req, cmp) != 0)
        return -ECONNRESET;
    if (cmp->status < 0)
        return (int)cmp->status;
    return 0;
}

/* Move bytes between a local buffer and the shared data area
 * (the only place payload bytes may sit while crossing). */
void tinycvirt_svc_data_write(uint32_t off, const uint8_t *src,
                              uint32_t n)
{
    svc_data_in(off, src, n);
}

void tinycvirt_svc_data_read(uint8_t *dst, uint32_t off,
                             uint32_t n)
{
    svc_data_out(dst, off, n);
}
