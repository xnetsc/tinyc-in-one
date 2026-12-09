/* tinycvirt-svc-peer1-aarch64.c - the service machine,
 * peer seat second phase (single-CPU co-kernel), aarch64:
 * the framework-internal half of the service component
 * when the flat program and the service Linux share one
 * CPU.
 *
 * The seat's shape is tinycsvc-pipe.h's: the entry stub
 * placed both operating systems on the machine's single
 * (harness) CPU - the service kernel first, entered
 * through the pipe's switch core with a boot-protocol
 * context - and the two domains hand the processor back
 * and forth through the pipe from there.  The service
 * kernel carries the pipe's hook in its interrupt
 * dispatch: an interrupt on one of this side's lines
 * (the channel doorbell toward the flat side, the
 * resource doorbell, this side's virtual timer) is
 * consumed there and switches the CPU here.  This side
 * hands the CPU back through the same switch core:
 * once per pump slice from its normal flow, and from
 * its wake handler when the slice expires under it -
 * so a flat program in the middle of its own arithmetic
 * loses the processor on schedule, exactly as the
 * service does when the timer line lands under it.
 *
 * Everything above this unit is the first phase's,
 * unchanged: the client (tinycvirt-svc.c), the wire
 * protocol, the readiness state machine, the resource
 * ledger and its surface (tinycsvc-peer-aarch64.c).
 * The doorbells are the same distributor lines at the
 * same numbers; what changes is only who programs them
 * and how the two sides take turns on one processor:
 *
 *   - The service side's module programs this side's
 *     doorbell lines (priority, target, enable) when it
 *     arms the pipe, and re-arms them after its own
 *     restarts - in this seat the flat side is frozen
 *     while the service reboots, so the lines' programmer
 *     is the side that is awake to need them.  This unit
 *     writes no distributor state for them at all; it
 *     only registers its handlers and sets its own CPU
 *     interface.
 *   - This side's mask (PMR) passes only its own lines
 *     while it runs: the service's lines pend in the
 *     distributor, delayed, never lost, and are taken
 *     by the service kernel the moment it resumes.
 *   - The virtual timer is the slice both ways: this
 *     side arms it before it waits, and whichever side
 *     consumes its interrupt rearms it one slice out,
 *     so a domain that never yields still loses the
 *     processor on schedule.
 *
 * What this unit never does is the first phase's point
 * as well: it holds no handle on the service Linux.
 * There is no start, no stop, no reset - machine_stop
 * disarms only this side's own machinery.  When the
 * service restarts itself, this side is frozen for the
 * duration (its turns simply stop coming) and sees
 * exactly what the first phase's client sees: the
 * channel session changes, in-flight work fails, the
 * state reads RESTARTING until the new session
 * handshakes.
 */
#include "tinycvirt-svc-int.h"
#include "tinycsvc-peer.h"
#include "tinycsvc-pipe.h"

extern void *memset(void *dst, int c, unsigned long n);

/* the switch core's baked-in layout constants, held
 * against the header they mirror (tinycpipe-core.S) */
_Static_assert(__builtin_offsetof(struct tinycpipe_ctx, q)
               == 0x100, "pipe ctx q offset");
_Static_assert(__builtin_offsetof(struct tinycpipe_ctx,
                                  sp_el1)
               == 0x300, "pipe ctx sp offset");
_Static_assert(sizeof(struct tinycpipe_ctx) == 0x3C0,
               "pipe ctx size");
_Static_assert(__builtin_offsetof(struct tinycpipe_page,
                                  kern_trans_ttbr)
               == 0x80, "pipe page trans offset");
_Static_assert(__builtin_offsetof(struct tinycpipe_page, ctx)
               == 0x88, "pipe page ctx offset");

/* the peer liveness bounds are the first phase's: a
 * rebooting service is given minutes of wall time on
 * the emulated seat before the pump reports it gone */
#define PEER_DEATH_NS   (120ull * 1000000000ull)
#define PEER_GRACE_NS   (900ull * 1000000000ull)

/* this side's CPU-interface mask while it runs: pass
 * the flat lines (priorities 0x70 and 0x80), hold the
 * service's (0xA0 and below in urgency) pending */
#define PIPE_FLAT_PMR   0x90u

static const struct tinycplat_peer_desc *peer_desc;
static volatile struct tinycsvc_ledger *peer_ledger;
static volatile struct tinycpipe_page *pipe_page;
static uint64_t pipe_page_pa;
static int peer_armed;

/* the pump's private wake source: the virtual timer and
 * its interrupt line (PPI 27), disjoint from the physical
 * timer the program may run its own tick on */
#define PEER_WAKE_IRQ 27
void __peer_cntv_arm(uint32_t tval);
void __peer_cntv_mask(void);

static uint64_t peer_arm_tick;       /* cntpct at machine_start */
static uint64_t peer_hb_seen;        /* last heartbeat value */
static uint64_t peer_hb_tick;        /* cntpct when it changed */
static int peer_hb_ever;             /* a heartbeat was seen */
static int peer_was_alive;           /* svc_state was ALIVE */
static uint64_t peer_bells_in;       /* svc -> flat doorbells */
static uint64_t peer_rsrc_in;        /* svc -> flat resource bells */
static uint64_t peer_bells_out;      /* flat -> svc doorbells */

static uint64_t peer_now_ns(void)
{
    uint64_t f = tinycplat_cntfrq();
    if (!f)
        return 0;
    return tinycplat_cntpct() * 1000000000ull / f;
}

/* ---------------------------------------------------------- */
/* the switch, wrapped in this domain's GIC interface words   */
/* ---------------------------------------------------------- */

/* this domain's GIC CPU-interface words, kept in the
 * pipe page around a switch: the interface is one
 * physical unit both domains drive, at addresses only
 * the running side can know, so each side saves and
 * restores its own set in its own code */
static void pipe_gicc_save(unsigned slot)
{
    pipe_page->gicc_ctlr[slot] = tinycplat_gicc_read(0x00);
    pipe_page->gicc_pmr[slot] = tinycplat_gicc_read(0x04);
    pipe_page->gicc_bpr[slot] = tinycplat_gicc_read(0x08);
    pipe_page->gicc_abpr[slot] = tinycplat_gicc_read(0x1C);
}

static void pipe_gicc_restore(unsigned slot)
{
    tinycplat_gicc_write(0x00, pipe_page->gicc_ctlr[slot]);
    tinycplat_gicc_write(0x04, pipe_page->gicc_pmr[slot]);
    tinycplat_gicc_write(0x08, pipe_page->gicc_bpr[slot]);
    tinycplat_gicc_write(0x1C, pipe_page->gicc_abpr[slot]);
}

/* one hand-over to the service domain, from wherever
 * the caller is (the pump's normal flow, or the wake
 * handler's interrupt context - both call with
 * interrupts masked, as the switch core's contract
 * requires).  Returns when the service hands the
 * processor back. */
static void pipe_switch_now(void)
{
    pipe_gicc_save(TINYCPIPE_CTX_FLAT);
    pipe_page->stat_to_kern++;
    tinycpipe_switch((void *)pipe_page, TINYCPIPE_CTX_FLAT,
                     0, pipe_page_pa);
    pipe_gicc_restore(TINYCPIPE_CTX_FLAT);
}

/* ---------------------------------------------------------- */
/* doorbell handlers (this side's two lines)                  */
/* ---------------------------------------------------------- */

static int peer_bell_handler(int irq, struct tinycplat_regs *f,
                             void *ctx)
{
    (void)irq; (void)f; (void)ctx;
    peer_bells_in++;
    return 0;
}

static int peer_rsrc_handler(int irq, struct tinycplat_regs *f,
                             void *ctx)
{
    (void)irq; (void)f; (void)ctx;
    peer_rsrc_in++;
    return 0;
}

static int peer_tick_handler(int irq, struct tinycplat_regs *f,
                             void *ctx)
{
    (void)irq; (void)f; (void)ctx;
    return 0;
}

/* the wake line's handler: the slice expiring under
 * this side hands the processor to the service, from
 * wherever this side was - the wait in the pump below,
 * or the program's own arithmetic above it.  A flat
 * program that never waits still cannot starve the
 * service: its turns are taken from it on schedule.
 * The handler rearms the slice before it switches, so
 * the next expiry is a full slice away whichever side
 * is running when it lands; the line itself is
 * completed by the dispatch after the handler returns,
 * which is after the service's turn - an expiry that
 * fell during that turn simply re-asserts and is taken
 * again, one hand-over per expiry, never a lost one. */
static int peer_wake_handler(int irq, struct tinycplat_regs *f,
                             void *ctx)
{
    uint64_t frq;

    (void)irq; (void)f; (void)ctx;
    if (!pipe_page)
        return 0;
    pipe_page->stat_flat_ticks++;
    frq = tinycplat_cntfrq();
    if (frq)
        __peer_cntv_arm((uint32_t)(frq / 40));
    if (pipe_page->state == TINYCPIPE_ST_LIVE
        && pipe_page->kern_valid) {
        /* complete this line here, before the switch:
         * the dispatch completes it after the handler
         * returns, but a switch in between would carry
         * it into the service's turn still active - and
         * an active line at this priority holds back
         * every line of the service's band (its tick,
         * its storage, its doorbell) for as long as the
         * service runs, since only this side's dispatch
         * can complete it.  Completed here, the service
         * starts its turn with a clean interface; the
         * dispatch's own completion on the way out then
         * finds nothing active and is dropped by the
         * controller. */
        tinycplat_gic_eoi(PEER_WAKE_IRQ);
        pipe_switch_now();
    }
    return 0;
}

/* ---------------------------------------------------------- */
/* the pipe yield                                             */
/* ---------------------------------------------------------- */

/* hand the processor to the service domain until it
 * hands it back (its doorbell toward this side, or
 * this side's slice expiring under it).  A no-op when
 * the pipe is not live or the service has no resumable
 * context - during the service's own restarts the turns
 * simply stop coming, and this side's caller observes
 * the state words as in the first phase. */
static void pipe_yield(void)
{
    if (!pipe_page || pipe_page->state != TINYCPIPE_ST_LIVE
        || !pipe_page->kern_valid)
        return;
    tinycplat_irq_disable();
    pipe_switch_now();
    tinycplat_irq_enable();
}

/* the peer's liveness, from its worker's heartbeat and
 * its state word in the ledger - the first phase's
 * reading, word for word */
static int peer_alive_now(void)
{
    uint64_t hb, now;

    if (!peer_armed || !peer_ledger)
        return 0;
    if (peer_ledger->svc_state == TINYCSVC_PEER_SVC_REBOOTING
        && peer_was_alive)
        return 0;
    if (peer_ledger->svc_state == TINYCSVC_PEER_SVC_ALIVE)
        peer_was_alive = 1;
    hb = peer_ledger->svc_heartbeat;
    now = peer_now_ns();
    if (hb != peer_hb_seen) {
        peer_hb_seen = hb;
        peer_hb_tick = now;
        peer_hb_ever = 1;
    }
    if (!peer_hb_ever)
        return (now - peer_arm_tick) < PEER_GRACE_NS;
    return (now - peer_hb_tick) < PEER_DEATH_NS;
}

/* ---------------------------------------------------------- */
/* the machine contract (tinycvirt-svc-int.h)                 */
/* ---------------------------------------------------------- */

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    if (!peer_desc)
        return 0;
    return (volatile uint8_t *)(unsigned long)peer_desc->window_pa;
}

void tinycvirt_svc_machine_doorbell(void)
{
    unsigned id;
    if (!peer_desc)
        return;
    id = peer_desc->bell_to_svc_irq;
    /* pend the doorbell toward the service: the line is
     * the service's own, masked off on this side, so the
     * pend waits in the distributor until the service
     * resumes - which the pump's yield arranges */
    tinycplat_gicd_write(0x200 + 4 * (id / 32), 1u << (id % 32));
    peer_bells_out++;
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    *exits = peer_bells_in + peer_rsrc_in;
    *doorbells = peer_bells_out;
}

int tinycvirt_svc_machine_alive(void)
{
    return peer_alive_now();
}

int tinycvirt_svc_machine_pump(unsigned long budget_exits)
{
    volatile struct tinycsvc_hdr *h;
    uint32_t cmp_head0;
    uint64_t bells0, deadline;

    (void)budget_exits;
    if (!peer_armed || !peer_desc)
        return -1;
    /* resource requests are dispatched here, in the
     * caller's normal flow - the resource bell only
     * counted the arrival, no callback ever runs in
     * interrupt context */
    tinycsvc_peer_rsrc_dispatch();
    if (!peer_alive_now())
        return -1;
    h = (volatile struct tinycsvc_hdr *)
        (unsigned long)peer_desc->window_pa;
    cmp_head0 = h->cmp_head;
    bells0 = peer_bells_in;
    deadline = peer_now_ns() + 100ull * 1000000ull;
    {
        int rc = 0;
        for (;;) {
            if (h->cmp_head != cmp_head0
                || peer_bells_in != bells0) {
                rc = 0;
                break;
            }
            if (!peer_alive_now()) {
                rc = -1;
                break;
            }
            if (peer_now_ns() >= deadline) {
                rc = 0;
                break;
            }
            /* the wait, in this seat: arm this side's
             * slice and hand the processor over.  The
             * service runs, services the doorbell this
             * side pended, posts its completion and
             * rings back - and the hand-back (or the
             * slice expiring under the service) resumes
             * this side right here.  A lost doorbell
             * costs at most one slice, as in the first
             * phase.  The slice stays armed when the
             * wait ends: it is this side's perpetual
             * turn-taker, not a per-wait timer - the
             * wake handler rearms it at every expiry,
             * and a program that goes on to compute
             * without waiting (the co-residency case) is
             * still taken from on schedule.  Masking it
             * here would starve the service for exactly
             * as long as the program's own flow runs. */
            {
                uint64_t f = tinycplat_cntfrq();
                if (f)
                    __peer_cntv_arm((uint32_t)(f / 40));
            }
            pipe_yield();
            {
                uint64_t f = tinycplat_cntfrq();
                if (f)
                    __peer_cntv_arm((uint32_t)(f / 40));
            }
        }
        return rc;
    }
}

int tinycvirt_svc_machine_start(const void *image,
                                unsigned long image_size)
{
    const struct tinycvirt_svc_image_hdr *h =
        (const struct tinycvirt_svc_image_hdr *)image;
    const struct tinycplat_bootinfo *bi = tinycplat_bootinfo();
    const struct tinycplat_peer_desc *d;

    (void)image_size;
    if (!h || h->magic != TINYCVIRT_SVC_IMAGE_MAGIC)
        return TINYCVIRT_SVC_E_BADIMAGE;
    if (!bi || !bi->peer_desc) {
        tinycplat_puts("tinycsvc peer1: the boot handoff "
            "carries no partition descriptor, so this "
            "program was not booted in a partitioned seat. "
            "Boot it with the UEFI stub and a peerplan.bin "
            "beside it (build-peer1-image.sh writes the "
            "plan), or use the nested service seat.\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }
    d = (const struct tinycplat_peer_desc *)
        (unsigned long)bi->peer_desc;
    if (d->magic != TINYCPLAT_PEER_DESC_MAGIC
        || d->version != TINYCPLAT_PEER_DESC_VERSION) {
        tinycplat_puts("tinycsvc peer1: the boot handoff's "
            "partition descriptor does not match the "
            "format this library reads: expected magic "
            "0x31445054, format version 1; the descriptor "
            "found has a different magic or version.  The "
            "boot files were not built together: rebuild "
            "the stub, the partition plan and the service "
            "image from one tree and copy them together.\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }
    peer_desc = d;
    peer_ledger = (volatile struct tinycsvc_ledger *)
        (unsigned long)d->ledger_pa;
    pipe_page_pa = d->ledger_pa + TINYCPIPE_PAGE_OFF;
    pipe_page = (volatile struct tinycpipe_page *)
        (unsigned long)pipe_page_pa;

    if (pipe_page->magic != TINYCPIPE_MAGIC
        || pipe_page->version != TINYCPIPE_VERSION) {
        tinycplat_puts("tinycsvc peer1: the shared pipe "
            "page does not carry the co-kernel pipe's "
            "format: expected magic 0x31504954, format "
            "version 1.  The partition plan beside the "
            "stub is not a single-CPU co-kernel plan, or "
            "the stub that booted this program was built "
            "without the pipe.  Rebuild the plan and the "
            "service image with build-peer1-image.sh and "
            "the stub with the pipe core, and copy the "
            "boot files together.\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }
    if (pipe_page->state != TINYCPIPE_ST_LIVE) {
        tinycplat_puts("tinycsvc peer1: the co-kernel "
            "pipe is not armed: the service kernel booted "
            "but its channel module has not armed the "
            "pipe, so the two domains cannot take turns. "
            "The service image does not match this seat: "
            "rebuild it with build-peer1-image.sh (its "
            "kernel carries the pipe and its device tree "
            "names the pipe's lines) and copy the boot "
            "files together.\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }

    /* this side's interrupt machinery: vectors and the
     * CPU interface are this CPU's own - shared with the
     * service in this seat, and exchanged by the pipe
     * around every switch.  The mask passes only this
     * side's lines while this side runs.  The doorbell
     * lines' distributor state belongs to the service
     * side's module in this seat (see the head comment):
     * this unit registers handlers and nothing more. */
    if (!(tinycplat_state.flags & TINYCPLAT_F_VECTORS))
        tinycplat_vectors_install();
    tinycplat_gicc_write(0x004, PIPE_FLAT_PMR);
    tinycplat_gicc_write(0x000, 1);      /* CPU interface on */
    tinycplat_irq_register((int)d->bell_to_flat_irq,
                           peer_bell_handler, 0);
    tinycplat_irq_register((int)d->rsrc_to_flat_irq,
                           peer_rsrc_handler, 0);
    if (!tinycplat_irq_lookup(PEER_WAKE_IRQ, 0))
        tinycplat_irq_register(PEER_WAKE_IRQ,
                               peer_wake_handler, 0);
    /* the return leg of the turn-taking: the flat
     * side's platform tick (the physical timer, a pipe
     * line) is what lands under the service and brings
     * the processor back - the hook consumes it there.
     * A program that armed its own platform tick has
     * it running already; a program that did not (the
     * minimal co-kernel test program is one) would
     * otherwise hand the processor over with no way
     * back short of a service doorbell, so the machine
     * arms the platform tick itself when it finds it
     * unarmed - the platform's own handler, which
     * rearms it every tick.  The rate is a turn bound,
     * not a timebase (the program reads the counter
     * for time): ten a second leaves the service long
     * runs at its own work - the phases that wait on
     * the service are bound by how much of it gets
     * done per turn, and a faster tick spends the
     * machine on switching instead. */
    if (!(tinycplat_state.flags & TINYCPLAT_F_TIMER))
        tinycplat_timer_arm(10);
    /* the wake line is this CPU's own banked PPI: its
     * enable is this side's bank state to keep, and so
     * is its priority.  The service kernel set the line
     * up as its own tick (the shared priority, 0xA0);
     * this side's interface mask holds that band back
     * while this side runs, so as the service left it
     * the wake could never be signalled here at all.
     * In this side's own band (0x80, with its doorbells)
     * it passes here, and it still passes the service's
     * mask on its turns - the line is one, the two
     * domains simply read it at their own urgency. */
    tinycplat_gic_set_priority(PEER_WAKE_IRQ, 0x80);
    tinycplat_gic_enable_intid(PEER_WAKE_IRQ, 1);
    /* and the slice itself is armed from here on: the
     * wake handler rearms it at every expiry, the pump
     * refreshes it around its waits, and only the
     * machine's stop masks it again */
    {
        uint64_t f = tinycplat_cntfrq();
        if (f)
            __peer_cntv_arm((uint32_t)(f / 40));
    }
    if (!(tinycplat_state.flags & TINYCPLAT_F_TIMER))
        tinycplat_gic_enable_intid(TINYCPLAT_IRQ_TIMER, 1);
    tinycplat_irq_enable();

    peer_hb_seen = peer_ledger ? peer_ledger->svc_heartbeat : 0;
    peer_hb_tick = peer_now_ns();
    peer_hb_ever = peer_hb_seen != 0;
    peer_was_alive = peer_ledger
        && peer_ledger->svc_state == TINYCSVC_PEER_SVC_ALIVE;
    peer_arm_tick = peer_now_ns();
    peer_armed = 1;
    return TINYCVIRT_OK;
}

void tinycvirt_svc_machine_stop(void)
{
    if (!peer_armed)
        return;
    /* disarm only this side's own machinery.  The peer
     * is not stopped, not signalled, not touched:
     * detaching is a local act, the way unbinding a
     * driver is. */
    __peer_cntv_mask();
    if (peer_desc) {
        tinycplat_irq_unregister(
            (int)peer_desc->bell_to_flat_irq);
        tinycplat_irq_unregister(
            (int)peer_desc->rsrc_to_flat_irq);
    }
    peer_armed = 0;
}
