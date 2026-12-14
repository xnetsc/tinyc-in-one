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
 * side.  The client above it (tinycvirt-svc.c), the wire
 * protocol and the readiness state machine are the service
 * component's one set, shared by every seat.
 *
 * What this unit never does is as much the point as what
 * it does: it holds no handle on the service Linux.  There
 * is no start (the stub started it, before this program
 * ran), no stop, no reset - machine_stop below disarms only
 * this side's own interrupt lines.  The service's life is
 * its own; when it restarts itself, this side sees the
 * channel session change, in-flight work fail, the state
 * read RESTARTING until the new session handshakes.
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
    /* there are no VM exits on this seat - the count is
     * the doorbell and resource interrupts this side has
     * taken from the peer, "the framework's own machinery
     * moved". */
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

/* ---------------------------------------------------------- */
/* the inherited translation tables                           */
/*                                                            */
/* The flat program runs on the firmware's translation        */
/* tables, inherited at the stub's handoff - and the pages    */
/* those tables live in sit inside the peer kernel's own      */
/* memory (measured: the root at 0x47fff000, inside the       */
/* service's [0x40000000, 0x50000000)).  The peer's ordinary  */
/* operation left them alone in the tested flows, but its     */
/* hibernation restore path allocates pages for its own       */
/* resume machinery anywhere in that memory - the restore    */
/* of a snapshot overwrote the root page with kernel code,    */
/* and the flat CPU looped on an instruction translation      */
/* fault at its own vector entry (ESR_EL1 0x86000015,         */
/* FAR_EL1 = ELR_EL1 = the vector), its reads of the          */
/* channel pages meanwhile returning the pre-restore          */
/* contents through the half-broken tree.  Before the         */
/* machine starts, the whole table tree is copied into        */
/* this side's own memory (the pool below is the payload's    */
/* own, in the flat partition) and the base register is       */
/* switched to the copy: from then on the peer's memory is    */
/* the peer's business alone.                                 */
/* ---------------------------------------------------------- */

extern uint64_t __peer_ttbr0_read(void);
extern uint64_t __peer_tcr_read(void);
extern void __peer_ttbr0_write(uint64_t);

#define PT_POOL_PAGES 64
static uint64_t pt_pool[PT_POOL_PAGES][512]
    __attribute__((aligned(4096)));
static unsigned pt_pool_used;
static int pt_relocated;

static uint64_t *pt_pool_page(void)
{
    if (pt_pool_used >= PT_POOL_PAGES)
        return 0;
    return pt_pool[pt_pool_used++];
}

static uint64_t *pt_copy_table(uint64_t *src, int level)
{
    uint64_t *dst = pt_pool_page();
    int i;

    if (!dst)
        return 0;
    for (i = 0; i < 512; i++) {
        uint64_t e = src[i];
        dst[i] = e;
        if (level < 3 && (e & 3) == 3) {
            uint64_t child_pa =
                e & 0x0000FFFFFFFFF000ull;
            uint64_t *child = pt_copy_table(
                (uint64_t *)(unsigned long)child_pa,
                level + 1);
            if (!child)
                return 0;
            dst[i] = (e & ~0x0000FFFFFFFFF000ull)
                   | (uint64_t)(unsigned long)child;
        }
    }
    return dst;
}

static uint64_t pt_walk(uint64_t *root, int start_level,
                        uint64_t va)
{
    uint64_t *tab = root;
    int level = start_level;
    for (;;) {
        unsigned idx;
        uint64_t e;
        if (level == 0)
            idx = (unsigned)((va >> 39) & 0x1FF);
        else if (level == 1)
            idx = (unsigned)((va >> 30) & 0x1FF);
        else if (level == 2)
            idx = (unsigned)((va >> 21) & 0x1FF);
        else
            idx = (unsigned)((va >> 12) & 0x1FF);
        e = tab[idx];
        if (level == 3 || (e & 3) != 3)
            return e;
        tab = (uint64_t *)(unsigned long)
            (e & 0x0000FFFFFFFFF000ull);
        level++;
    }
}

static int pt_relocate(void)
{
    uint64_t ttbr = __peer_ttbr0_read();
    uint64_t tcr = __peer_tcr_read();
    unsigned t0sz = (unsigned)(tcr & 0x3f);
    uint64_t *root;
    int start_level;

    if (pt_relocated)
        return 0;
    /* the walk covers the firmware's form on this seat:
     * 4 KiB granule (TG0 = 0); the root is the level the
     * VA size implies - level 0 above 39 bits of VA,
     * level 1 at or below it (T0SZ 16..27).  Anything
     * else is named, not guessed at. */
    if (((tcr >> 14) & 3) != 0 || t0sz < 16 || t0sz > 27) {
        tinycplat_puts("tinycsvc peer: the inherited "
            "translation tables have a shape this seat "
            "does not relocate (granule or VA size "
            "outside the covered form); machine start "
            "fails rather than run the service on "
            "tables inside the peer's memory.\n");
        return -1;
    }
    start_level = (64 - (int)t0sz <= 39) ? 1 : 0;
    root = pt_copy_table(
        (uint64_t *)(unsigned long)
            (ttbr & 0x0000FFFFFFFFF000ull),
        start_level);
    if (!root) {
        tinycplat_puts("tinycsvc peer: the inherited "
            "translation tables need more pages than "
            "the relocation pool holds; machine start "
            "fails.\n");
        return -1;
    }
    {
        /* the copy must translate this function's own
         * address exactly as the original does: the
         * switch is one instruction away from running
         * on it */
        uint64_t va = (uint64_t)(unsigned long)
            __peer_ttbr0_write;
        uint64_t old_e = pt_walk(
            (uint64_t *)(unsigned long)
                (ttbr & 0x0000FFFFFFFFF000ull),
            start_level, va);
        uint64_t new_e = pt_walk(root, start_level, va);
        if ((old_e & 0x0000FFFFFFFFF000ull)
            != (new_e & 0x0000FFFFFFFFF000ull)
            || (old_e & 3) != (new_e & 3)) {
            tinycplat_puts("tinycsvc peer: the "
                "relocated translation tables do not "
                "translate the switch's own address "
                "the way the inherited ones did; "
                "machine start fails.\n");
            return -1;
        }
    }
    __peer_ttbr0_write(
        (ttbr & ~0x0000FFFFFFFFF000ull)
        | (uint64_t)(unsigned long)root);
    tinycplat_tlb_flush_all();
    pt_relocated = 1;
    return 0;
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
            "plan).\n");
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

    /* the translation tables this program runs on are
     * inherited from the firmware and live in the peer's
     * memory: move them into this side's own memory
     * before the service is engaged (see the section
     * above) */
    if (pt_relocate() != 0)
        return TINYCVIRT_SVC_E_UNSUPPORTED;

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
