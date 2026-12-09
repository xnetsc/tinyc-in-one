/* tinycvirt-svc-peer-aarch64.c - the service machine, peer
 * seat, aarch64: the framework-internal half of the service
 * component when the service Linux is not a guest.
 *
 * The entry stub partitioned the machine and started the
 * service Linux on its own CPUs beside this program (see
 * tinycsvc-peer.h).  There is no VM here, no vCPU, no exit
 * to service: this unit is only the channel transport.  It
 * claims the shared window at the physical address the
 * partition descriptor names, rings the service by pending
 * a real distributor interrupt toward the service CPU, and
 * takes the service's doorbell as a real interrupt on this
 * side.  The client above it (tinycvirt-svc.c) and the wire
 * protocol are the nested seat's, unchanged; the readiness
 * state machine the client runs is the same one, word for
 * word.
 *
 * What this unit never does is as much the point as what
 * it does: it holds no handle on the service Linux.  There
 * is no start (the stub started it, before this program
 * ran), no stop, no reset - machine_stop below disarms only
 * this side's own interrupt lines.  The service's life is
 * its own; when it restarts itself, this side sees exactly
 * what the nested seat's client sees: the channel session
 * changes, in-flight work fails, the state reads
 * RESTARTING until the new session handshakes.
 *
 * Interrupt plumbing, peer rules: the distributor is shared
 * with the service kernel, which initialises it as its own.
 * This unit therefore never calls the platform layer's
 * controller init (a full distributor reset - legitimate
 * when the flat side owns the controller alone, destructive
 * here) and never touches an interrupt line it does not
 * own: it writes only its two doorbell lines' priority,
 * target, trigger mode and enable bits, and its own CPU
 * interface.  Because the service kernel's own distributor
 * init runs again when the service restarts itself, arming
 * is redone on every machine_start, and the pump below also
 * polls the completion ring - a doorbell is latency, never
 * correctness.
 */
#include "tinycvirt-svc-int.h"
#include "tinycsvc-peer.h"

extern void *memset(void *dst, int c, unsigned long n);

/* how long the peer may stay silent, once it has been heard
 * from, before the pump reports it gone; and how long after
 * arming the first heartbeat is waited for.  Both generous:
 * the peer boots a whole kernel, and on the emulated seat
 * that takes minutes of wall time. */
#define PEER_DEATH_NS   (120ull * 1000000000ull)
#define PEER_GRACE_NS   (900ull * 1000000000ull)

static const struct tinycplat_peer_desc *peer_desc;
static volatile struct tinycsvc_ledger *peer_ledger;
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

/* the wake line's handler: the expiry only has to end
 * the halt; the pump re-checks its conditions itself.
 * The virtual timer's output is level-shaped - once the
 * comparator has expired it stays asserted until it is
 * re-armed or masked - so the handler masks it at the
 * source on the way out.  The pump arms it afresh
 * before every halt, so masking here loses no wake the
 * pump waits for; a wake that lands outside a wait
 * (above all the first expiry that may already be
 * pending when this side first unmasks interrupts, the
 * comparator having been left armed by an earlier
 * life of this CPU) would otherwise re-take the CPU
 * the instant the dispatcher returns, forever, and the
 * thread that unmasked would never run again
 * (measured: the flat CPU pinned in the interrupt
 * dispatcher reading GICC_IAR, the handshake's first
 * completion never consumed). */
static int peer_wake_handler(int irq, struct tinycplat_regs *f,
                             void *ctx)
{
    (void)irq; (void)f; (void)ctx;
    __peer_cntv_mask();
    return 0;
}

/* set one SPI edge-triggered (the doorbells are pulses the
 * other side pends through ISPENDR; edge mode latches them) */
static void peer_edge(unsigned intid)
{
    unsigned reg = 0xC00 + 4 * (intid / 16);
    unsigned sh = 2 * (intid % 16);
    uint32_t v = tinycplat_gicd_read(reg);
    v = (v & ~(3u << sh)) | (2u << sh);
    tinycplat_gicd_write(reg, v);
}

/* the distributor half of arming one of this side's own
 * lines - a separate step because the pump re-asserts it
 * (see tinycvirt_svc_machine_pump) */
static void peer_assert_line(unsigned intid)
{
    peer_edge(intid);
    tinycplat_gic_set_priority((int)intid, 0xA0);
    tinycplat_gic_set_target((int)intid, 1);   /* the flat CPU */
    tinycplat_gic_enable_intid((int)intid, 1);
}

static void peer_arm_line(unsigned intid, tinycplat_irq_handler fn)
{
    tinycplat_irq_register((int)intid, fn, 0);
    peer_assert_line(intid);
}

/* the peer's liveness, from its worker's heartbeat and its
 * state word in the ledger.  A peer that announced a
 * self-restart is down from the moment it says so. */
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
    /* pend the doorbell toward whichever CPU the service
     * targeted its line at: ISPENDR sets the pending bit,
     * the distributor delivers per its target register */
    tinycplat_gicd_write(0x200 + 4 * (id / 32), 1u << (id % 32));
    peer_bells_out++;
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    /* the nested seat counts VM exits serviced by its
     * internal handler; here there are no exits - the count
     * is the doorbell and resource interrupts this side has
     * taken from the peer, the same "the framework's own
     * machinery moved" meaning. */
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
    /* The service kernel initialises the shared
     * distributor once during its own boot (its irqchip
     * driver configures every SPI before its own drivers
     * arm theirs).  If that one-time pass landed after
     * this side armed, this side's two lines were reset
     * with the rest.  They are this side's own lines, so
     * re-asserting them here - before the wait, on every
     * pump - is within the one-line-one-programmer rule
     * and makes the doorbells independent of the two
     * boots' relative timing; no other line is ever
     * written. */
    peer_assert_line(peer_desc->bell_to_flat_irq);
    peer_assert_line(peer_desc->rsrc_to_flat_irq);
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
    /* one pump slice: long enough that the client's slice
     * budget (300 per request) tolerates a slow service -
     * a filesystem mount on the emulated seat takes
     * seconds - short enough that the state query stays
     * responsive while it drives the handshake */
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
            /* wait for the doorbell, with this side's own
             * wake source armed: the virtual timer is a
             * comparator and an interrupt line of its own,
             * disjoint from the physical timer the program
             * may run its tick on, so the wait is bounded
             * by construction - a lost doorbell costs at
             * most one slice, whether or not the program
             * keeps a tick, and the arming never disturbs
             * the program's timer state */
            {
                uint64_t f = tinycplat_cntfrq();
                if (f)
                    __peer_cntv_arm((uint32_t)(f / 40));
            }
            tinycplat_cpu_halt();
        }
        __peer_cntv_mask();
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
        /* the handoff is the user's boot files' contract:
         * say what is missing and how it gets there, in
         * those terms (details on the console; the return
         * code stays the machine-readable form) */
        tinycplat_puts("tinycsvc peer: the boot handoff "
            "carries no partition descriptor, so this "
            "program was not booted in a partitioned seat. "
            "Boot it with the UEFI stub and a peerplan.bin "
            "beside it (build-peer-image.sh writes the "
            "plan), or use the nested service seat.\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }
    d = (const struct tinycplat_peer_desc *)
        (unsigned long)bi->peer_desc;
    if (d->magic != TINYCPLAT_PEER_DESC_MAGIC
        || d->version != TINYCPLAT_PEER_DESC_VERSION) {
        tinycplat_puts("tinycsvc peer: the boot handoff's "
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

    /* this side's interrupt machinery, surgically: vectors
     * and the CPU interface are this CPU's own; the
     * distributor is shared and is only ever written per
     * line, for the two lines this side owns. */
    if (!(tinycplat_state.flags & TINYCPLAT_F_VECTORS))
        tinycplat_vectors_install();
    tinycplat_gicc_write(0x004, 0xFF);   /* PMR: pass all */
    tinycplat_gicc_write(0x000, 1);      /* CPU interface on */
    peer_arm_line(d->bell_to_flat_irq, peer_bell_handler);
    peer_arm_line(d->rsrc_to_flat_irq, peer_rsrc_handler);
    if (!tinycplat_irq_lookup(TINYCPLAT_IRQ_TIMER, 0))
        tinycplat_irq_register(TINYCPLAT_IRQ_TIMER,
                               peer_tick_handler, 0);
    if (!tinycplat_irq_lookup(PEER_WAKE_IRQ, 0))
        tinycplat_irq_register(PEER_WAKE_IRQ,
                               peer_wake_handler, 0);
    /* the wake line is this CPU's own banked PPI: enabling
     * it here is this side's own bank, nobody else's line */
    tinycplat_gic_enable_intid(PEER_WAKE_IRQ, 1);
    if (!(tinycplat_state.flags & TINYCPLAT_F_TIMER))
        /* the pump's wake-up tick: a banked PPI line, this
         * CPU's own bank, not a shared distributor line */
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
    /* disarm only this side's own lines.  The peer is not
     * stopped, not signalled, not touched: detaching is a
     * local act, the way unbinding a driver is. */
    if (peer_desc) {
        tinycplat_gic_enable_intid(
            (int)peer_desc->bell_to_flat_irq, 0);
        tinycplat_gic_enable_intid(
            (int)peer_desc->rsrc_to_flat_irq, 0);
        tinycplat_irq_unregister(
            (int)peer_desc->bell_to_flat_irq);
        tinycplat_irq_unregister(
            (int)peer_desc->rsrc_to_flat_irq);
    }
    peer_armed = 0;
}
