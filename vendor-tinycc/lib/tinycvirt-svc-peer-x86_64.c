/* tinycvirt-svc-peer-x86_64.c - the service machine, peer
 * seat, x86_64: the framework-internal half of the service
 * component when the service Linux is not a guest.
 *
 * The entry stub partitioned the machine and started the
 * service Linux on its own CPUs beside this program (see
 * tinycsvc-peer.h).  There is no VM here, no vCPU, no exit
 * to service: this unit is only the channel transport.  It
 * claims the shared window at the physical address the
 * partition descriptor names, rings the service by sending
 * an inter-processor interrupt to the service CPU, and
 * takes the service's doorbell as an IPI on this side.  The
 * client above it (tinycvirt-svc.c) and the wire protocol
 * are the nested seat's, unchanged; the readiness state
 * machine the client runs is the same one, word for word.
 *
 * What this unit never does is as much the point as what
 * it does: it holds no handle on the service Linux.  There
 * is no start (the stub started it, before this program
 * ran), no stop, no reset - machine_stop below only
 * unregisters this side's own interrupt handlers.  The
 * service's life is its own; when it restarts itself, this
 * side sees exactly what the nested seat's client sees:
 * the channel session changes, in-flight work fails, the
 * state reads RESTARTING until the new session handshakes.
 *
 * Interrupt plumbing, peer rules: the IOAPIC is shared
 * with the service kernel, which programs it as its own.
 * This unit therefore never calls the platform layer's
 * controller init (its PIC reset is this machine's legacy
 * state to disturb, and the IOAPIC is not this side's to
 * program at all here) and never writes an interrupt
 * controller register outside its own CPU's local APIC:
 * the doorbell toward the service is an IPI, and the
 * vector and destination for it are read - never written -
 * from the IOAPIC entry the service kernel itself
 * programmed for the doorbell pin when it took the
 * interrupt.  A doorbell is latency, never correctness:
 * the pump below polls the completion ring, and the
 * service daemon's first read finds queued work whether
 * or not a bell arrived before its interrupt was armed.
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

/* this side's private vectors, above the ISA range and
 * clear of the ones the library already owns: the local
 * APIC timer's tick is 240, and 241 is the wait/set
 * surface's IPI vector.  The two service doorbells are
 * named by the partition plan (the descriptor carries
 * them); the pump's wake source is this unit's own, at
 * 242. */
#define PEER_WAKE_VECTOR 242

static const struct tinycplat_peer_desc *peer_desc;
static volatile struct tinycsvc_ledger *peer_ledger;
static int peer_armed;

static uint64_t peer_arm_tick;       /* TSC at machine_start */
static uint64_t peer_hb_seen;        /* last heartbeat value */
static uint64_t peer_hb_tick;        /* TSC when it changed */
static int peer_hb_ever;             /* a heartbeat was seen */
static int peer_was_alive;           /* svc_state was ALIVE */
static uint64_t peer_bells_in;       /* svc -> flat doorbells */
static uint64_t peer_rsrc_in;        /* svc -> flat resource bells */
static uint64_t peer_bells_out;      /* flat -> svc doorbells */

/* ---------------------------------------------------------- */
/* time and the local APIC                                    */
/* ---------------------------------------------------------- */

static uint64_t peer_tsc_hz;
static uint32_t peer_lapic_hz;   /* timer ticks/sec, div 16 */

static void peer_calibrate_tsc(void)
{
    uint8_t gate;
    uint64_t t0, t1;

    if (peer_tsc_hz)
        return;
    /* a 10 ms PIT channel-2 window (the platform layer's
     * own calibration window, borrowed before anything of
     * the program's runs on it) */
    gate = tinycplat_inb(0x61);
    tinycplat_outb(0x61, (uint8_t)((gate & 0xFD) | 0x01));
    tinycplat_outb(0x43, 0xB0); /* ch2, lobyte/hibyte, mode 0 */
    tinycplat_outb(0x42, (1193182u / 100) & 0xFF);
    tinycplat_outb(0x42, (1193182u / 100) >> 8);
    t0 = tinycplat_rdtsc();
    while (!(tinycplat_inb(0x61) & 0x20))
        ;
    t1 = tinycplat_rdtsc();
    peer_tsc_hz = (t1 - t0) * 100;
    if (!peer_tsc_hz)
        peer_tsc_hz = 1;
}

/* the APIC timer's rate, measured only when the pump is
 * about to arm its wake one-shot - which is only when the
 * program's own tick is not the APIC timer, so the
 * registers this calibration touches are this unit's to
 * use at that point */
static void peer_calibrate_lapic(void)
{
    uint8_t gate;
    uint32_t c0;

    if (peer_lapic_hz)
        return;
    tinycplat_lapic_write(0x3E0, 0x3);        /* timer /16 */
    tinycplat_lapic_write(0x320, PEER_WAKE_VECTOR);
    gate = tinycplat_inb(0x61);
    tinycplat_outb(0x61, (uint8_t)((gate & 0xFD) | 0x01));
    tinycplat_outb(0x43, 0xB0);
    tinycplat_outb(0x42, (1193182u / 100) & 0xFF);
    tinycplat_outb(0x42, (1193182u / 100) >> 8);
    tinycplat_lapic_write(0x380, 0xFFFFFFFFu);
    while (!(tinycplat_inb(0x61) & 0x20))
        ;
    c0 = 0xFFFFFFFFu - tinycplat_lapic_read(0x390);
    tinycplat_lapic_write(0x320,
                          tinycplat_lapic_read(0x320) | (1u << 16));
    peer_lapic_hz = c0 * 100;
    if (!peer_lapic_hz)
        peer_lapic_hz = 1;
}

static uint64_t peer_now_ns(void)
{
    uint64_t t;

    peer_calibrate_tsc();
    t = tinycplat_rdtsc();
    return (t / peer_tsc_hz) * 1000000000ull
         + (t % peer_tsc_hz) * 1000000000ull / peer_tsc_hz;
}

/* this CPU's local APIC, software-enabled if nothing has
 * done it yet: the APIC is per-CPU state, this side's own
 * machinery, the analogue of the CPU interface enable on
 * the aarch64 seat */
static void peer_lapic_enable(void)
{
    if (tinycplat_state.arch[0])
        return;
    if (!tinycplat_state.ctrl_base2)
        tinycplat_state.ctrl_base2 = (unsigned long)
            (tinycplat_rdmsr(0x1B) & 0xFFFFF000u);
    tinycplat_lapic_write(0xF0,
                          tinycplat_lapic_read(0xF0) | 0x1FF);
    tinycplat_state.arch[0] = 1;
}

static void peer_ipi(unsigned dest_field, int logical,
                     uint32_t vector)
{
    unsigned i;

    tinycplat_lapic_write(0x310, dest_field << 24);
    tinycplat_lapic_write(0x300, vector | (logical ? (1u << 11) : 0)
                                 | (1u << 14));
    for (i = 0; i < 100000; i++)
        if (!(tinycplat_lapic_read(0x300) & (1u << 12)))
            break;
}

/* ---------------------------------------------------------- */
/* doorbell handlers (this side's two vectors)                */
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

/* the wake vector's handler is the same shape: the expiry
 * only has to end the halt; the pump re-checks its
 * conditions itself */
static int peer_wake_handler(int irq, struct tinycplat_regs *f,
                             void *ctx)
{
    (void)irq; (void)f; (void)ctx;
    return 0;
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
    uint32_t lo, hi, vector;
    unsigned gsi;

    if (!peer_desc)
        return;
    /* the doorbell pin is the service's: the entry its
     * kernel programmed when it took the interrupt names
     * the vector and the destination, and this side only
     * reads them.  Until the service has armed the pin
     * there is nothing to ring - the request waits in the
     * window, and the daemon's first read picks it up,
     * so an early ring is not a lost one. */
    gsi = peer_desc->bell_to_svc_irq;
    lo = tinycplat_ioapic_read(0xFEC00000ul, 0x10 + 2 * gsi);
    hi = tinycplat_ioapic_read(0xFEC00000ul, 0x10 + 2 * gsi + 1);
    vector = lo & 0xFF;
    if (!vector || (lo & (1u << 16)))
        return;
    peer_ipi(hi >> 24, (lo >> 11) & 1, vector);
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
    int wake_armed = 0;
    int rc = 0;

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
    /* one pump slice: long enough that the client's slice
     * budget (300 per request) tolerates a slow service -
     * a filesystem mount on the emulated seat takes
     * seconds - short enough that the state query stays
     * responsive while it drives the handshake */
    deadline = peer_now_ns() + 100ull * 1000000ull;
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
         * wake source armed: the local APIC timer in
         * one-shot at this unit's private vector, disjoint
         * from the tick vector the program runs its own
         * timer on, so the wait is bounded by
         * construction - a lost doorbell costs at most
         * one slice, whether or not the program keeps a
         * tick, and the arming never disturbs the
         * program's timer state.  When the program's tick
         * is the APIC timer itself its period already
         * bounds the wait, and the timer is left alone. */
        if (!(tinycplat_state.flags & TINYCPLAT_F_TIMER)
            || tinycplat_state.arch[2] != 1) {
            peer_calibrate_lapic();
            tinycplat_lapic_timer_set(PEER_WAKE_VECTOR, 0x3,
                                      peer_lapic_hz / 40, 0);
            wake_armed = 1;
        }
        tinycplat_cpu_halt();
    }
    if (wake_armed)
        tinycplat_lapic_write(0x320,
                              tinycplat_lapic_read(0x320)
                              | (1u << 16));
    return rc;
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
            "beside it (build-peer-image-x86_64.sh writes "
            "the plan), or use the nested service seat.\n");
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

    /* this side's interrupt machinery, surgically: the
     * vector table and the local APIC are this CPU's own;
     * the shared controllers (the IOAPIC, the legacy PIC)
     * are never written by this unit - it registers
     * handlers for its two doorbell vectors and its
     * private wake vector, and the platform dispatcher
     * completes every local-APIC vector itself. */
    if (!(tinycplat_state.flags & TINYCPLAT_F_VECTORS))
        tinycplat_vectors_install();
    peer_lapic_enable();
    tinycplat_irq_register((int)d->bell_to_flat_irq,
                           peer_bell_handler, 0);
    tinycplat_irq_register((int)d->rsrc_to_flat_irq,
                           peer_rsrc_handler, 0);
    if (!tinycplat_irq_lookup(PEER_WAKE_VECTOR, 0))
        tinycplat_irq_register(PEER_WAKE_VECTOR,
                               peer_wake_handler, 0);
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
    /* unregister only this side's own handlers.  The peer
     * is not stopped, not signalled, not touched: detaching
     * is a local act, the way unbinding a driver is. */
    if (peer_desc) {
        tinycplat_irq_unregister(
            (int)peer_desc->bell_to_flat_irq);
        tinycplat_irq_unregister(
            (int)peer_desc->rsrc_to_flat_irq);
    }
    peer_armed = 0;
}
