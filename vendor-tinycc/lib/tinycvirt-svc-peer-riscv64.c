/* tinycvirt-svc-peer-riscv64.c - the service machine,
 * peer seat, riscv64: the framework-internal half of the
 * service component when the service Linux is not a guest.
 *
 * This seat exists in two boot shapes, drawn by two
 * different boot chains, and this unit carries both behind
 * the one machine face of tinycvirt-svc-int.h:
 *
 *   - the stub seat: an entry stub partitioned the machine
 *     and started the service Linux on its own harts beside
 *     this program; the boot handoff (tinycplat_bootinfo)
 *     carries the partition descriptor.  The client selects
 *     this seat the nested seat's way, by handing the
 *     enable call a service image (whose header the machine
 *     checks before it trusts the descriptor).
 *
 *   - the agent seat: a boot agent partitioned the machine,
 *     a TSM (Salus) hosts this program as its guest, and the
 *     service kernel runs on its own harts; the program
 *     entered through the CoVE entry stub, which left the
 *     boot hart and the machine tree in the CoVE entry
 *     globals.  The client selects this seat by handing
 *     the enable call NO image: the boot chain has already
 *     placed and started the service.
 *
 * machine_start dispatches on that one fact - an image
 * handed in selects the stub seat, no image selects the
 * agent seat - and each seat's start refuses the other
 * seat's evidence by name, exactly as the two units this
 * file merges did when they were separate.  Every other
 * machine entry point dispatches on the seat start
 * selected.  The channel protocol over the shared window
 * is the same in both seats; what differs is the doorbell
 * transport and the pump mechanics, which are each seat's
 * own below.
 */
#include "tinycvirt-svc-int.h"
#include "tinycsvc-peer.h"

extern void *memset(void *dst, int c, unsigned long n);

/* how long the peer may stay silent, once it has been
 * heard from, before the pump reports it gone; and how
 * long after arming the first heartbeat is waited for.
 * Both generous: the peer boots a whole kernel, and on
 * the emulated seat that takes minutes of wall time. */
#define PEER_DEATH_NS   (120ull * 1000000000ull)
#define PEER_GRACE_NS   (900ull * 1000000000ull)

static const struct tinycplat_peer_desc *peer_desc;
static volatile struct tinycsvc_ledger *peer_ledger;
static int peer_armed;

/* the CLINT: the platform layer's default base, the
 * address the whole seat is built against */
#define PEER_CLINT_BASE 0x02000000ul

static volatile uint32_t *peer_msip(unsigned hart)
{
    return (volatile uint32_t *)(unsigned long)
        (PEER_CLINT_BASE + 4ul * hart);
}

/* the pump's private wake source: this hart's CLINT
 * timer comparator, armed one-shot per wait - but only
 * while the program runs no tick of its own on it.  The
 * comparator is a single per-hart resource (unlike the
 * aarch64 seat, where the virtual timer the pump uses
 * there is a second comparator beside the program's
 * physical one): when the program's tick owns it, the
 * tick itself is the wake source, and the pump never
 * rewrites the comparator under it. */
#define PEER_WAKE_TICKS 250000ul   /* 25 ms at 10 MHz */

static uint64_t peer_arm_tick;       /* mtime at machine_start */
static uint64_t peer_hb_seen;        /* last heartbeat value */
static uint64_t peer_hb_tick;        /* mtime when it changed */
static int peer_hb_ever;             /* a heartbeat was seen */
static int peer_was_alive;           /* svc_state was ALIVE */
static uint64_t peer_bells_in;       /* svc -> flat doorbells
                                      * (channel and resource
                                      * bells share the one
                                      * MSIP line on this
                                      * seat: the count is
                                      * their sum, taken by
                                      * the one handler) */
static uint64_t peer_bells_out;      /* flat -> svc doorbells */

static uint64_t peer_now_ns(void)
{
    /* the CLINT ticks at 10 MHz on this machine */
    return tinycplat_clint_mtime() * 100ull;
}

/* ---------------------------------------------------------- */
/* doorbell handlers (this side's own lines)                  */
/* ---------------------------------------------------------- */

/* the one incoming line: the service pends both its
 * channel doorbell and its resource bell by writing this
 * hart's MSIP.  The handler clears the level at the
 * source and counts the arrival; which of the two it was
 * is not in the signal, and does not need to be - the
 * pump re-reads both rings unconditionally, and the
 * resource dispatch runs in normal flow, never here. */
static int peer_bell_handler(int irq, struct tinycplat_regs *f,
                             void *ctx)
{
    (void)irq; (void)f; (void)ctx;
    if (peer_desc)
        *peer_msip((unsigned)peer_desc->own_cpu_id) = 0;
    peer_bells_in++;
    return 0;
}

/* the wake line's handler: the expiry only has to end
 * the halt - but it must also silence the comparator
 * before returning.  The machine timer line is level
 * logic: MTIP stays up while mtimecmp <= mtime, so a
 * handler that only returns hands the hart straight
 * back into the same trap (measured: the flat hart
 * livelocked in the trap entry, mcause the timer line,
 * mepc the instruction after the pump's wfi, and the
 * handshake never advanced).  The pump's waits are
 * one-shot by construction - it re-arms the comparator
 * on every wait - so disarming here is the whole of the
 * handler's work; the pump re-checks its conditions
 * itself. */
static int peer_wake_handler(int irq, struct tinycplat_regs *f,
                             void *ctx)
{
    (void)irq; (void)f; (void)ctx;
    tinycplat_clint_set_mtimecmp(~0ull);
    return 0;
}

/* the peer's liveness, from its worker's heartbeat and
 * its state word in the ledger.  A peer that announced a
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

volatile uint8_t *tinycvirt_svc_machine_window_ss(void)
{
    if (!peer_desc)
        return 0;
    return (volatile uint8_t *)(unsigned long)peer_desc->window_pa;
}

void tinycvirt_svc_machine_doorbell_ss(void)
{
    if (!peer_desc)
        return;
    /* pend the doorbell toward the service's boot hart:
     * its MSIP is the interprocessor line, and the stub
     * forwards it to the supervisor as an SSIP - the
     * service kernel's own IPI path takes it from there */
    *peer_msip((unsigned)peer_desc->svc_boot_cpu_id) = 1;
    peer_bells_out++;
}

void tinycvirt_svc_machine_stats_ss(uint64_t *exits,
                                 uint64_t *doorbells)
{
    /* the nested seat counts VM exits serviced by its
     * internal handler; here there are no exits - the
     * count is the doorbell interrupts this side has
     * taken from the peer, the same "the framework's own
     * machinery moved" meaning.  Channel and resource
     * bells share the one MSIP line on this seat, so the
     * count is their sum by construction. */
    *exits = peer_bells_in;
    *doorbells = peer_bells_out;
}

int tinycvirt_svc_machine_alive_ss(void)
{
    return peer_alive_now();
}

int tinycvirt_svc_machine_pump_ss(unsigned long budget_exits)
{
    volatile struct tinycsvc_hdr *h;
    uint32_t cmp_head0;
    uint64_t bells0, deadline;
    int own_wake;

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
    /* the wake comparator is this pump's only while the
     * program runs no tick of its own on it (see the
     * note at PEER_WAKE_TICKS) */
    own_wake = !(tinycplat_state.flags & TINYCPLAT_F_TIMER);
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
             * wake source armed when it is this side's to
             * arm: the wait is bounded by construction -
             * a lost doorbell costs at most one slice -
             * and the arming never disturbs the program's
             * timer state */
            if (own_wake)
                tinycplat_clint_set_mtimecmp(
                    tinycplat_clint_mtime() + PEER_WAKE_TICKS);
            tinycplat_cpu_halt();
        }
        if (own_wake)
            /* silence the comparator again: an expiry
             * left pending would trap in a loop */
            tinycplat_clint_set_mtimecmp(~0ull);
        return rc;
    }
}

int tinycvirt_svc_machine_start_ss(const void *image,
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
            "Boot it with the riscv64 peer stub and a "
            "peerplan-riscv64.bin beside it "
            "(build-peer-image-riscv64.sh writes the plan), "
            "or use the nested service seat.\n");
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
     * trap vector is this hart's own; the PLIC is the
     * service kernel's and is never written from here -
     * the only lines this side has are the CLINT's local
     * ones, enabled in this hart's own mie. */
    if (!(tinycplat_state.flags & TINYCPLAT_F_VECTORS))
        tinycplat_vectors_install();
    tinycplat_irq_register((int)d->bell_to_flat_irq,
                           peer_bell_handler, 0);
    tinycplat_irq_line_enable((int)d->bell_to_flat_irq, 1);
    if (!tinycplat_irq_lookup(TINYCPLAT_IRQ_TIMER, 0))
        tinycplat_irq_register(TINYCPLAT_IRQ_TIMER,
                               peer_wake_handler, 0);
    /* the wake line is this hart's own comparator line:
     * enabling it here is this hart's own mie, nobody
     * else's state */
    tinycplat_irq_line_enable(TINYCPLAT_IRQ_TIMER, 1);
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

void tinycvirt_svc_machine_stop_ss(void)
{
    if (!peer_armed)
        return;
    /* disarm only this side's own lines.  The peer is not
     * stopped, not signalled, not touched: detaching is a
     * local act, the way unbinding a driver is. */
    if (peer_desc) {
        tinycplat_irq_line_enable(
            (int)peer_desc->bell_to_flat_irq, 0);
        tinycplat_irq_unregister(
            (int)peer_desc->bell_to_flat_irq);
    }
    peer_armed = 0;

}

/* ---------------------------------------------------------- */
/* The agent seat (round 186's unit, merged at integration)    */
/* ---------------------------------------------------------- */

#include "tinycvirt.h"
#include "tinycvirt-svc.h"
#include "tinycvirt-svc-int.h"
#include "tinycsvc-proto.h"

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* the boot registers, kept by the CoVE entry stub */
extern unsigned long tinycvirt_cove_boot_a0 __attribute__((weak));
extern unsigned long tinycvirt_cove_boot_a1 __attribute__((weak));

/* seat constants (host-physical == guest-physical in the
 * host VM: the flat program addresses its RAM directly) */
#define SVC_PEER_WINDOW_GPA 0x88000000ul /* the channel window */
#define SVC_PEER_LEDGER_GPA 0x88200000ul /* the shared ledger */
#define SVC_PEER_LEDGER_SIZE 0x10000ul   /* 64 KiB */
/* the doorbell id the service side pends in this hart's
 * guest interrupt file when it answers; assigned by the
 * seat (the file's ids are the seat's to give out), high
 * in the file's range where nothing else on this machine
 * claims one; the component's binding carries the same
 * number as its BELL_ID */
#define SVC_PEER_DOORBELL_ID 200ul

#define EID_DBCN 0x4442434Eul    /* "DBCN" */

static int svc_up;
static uint64_t svc_n_rings;     /* service -> flat doorbells
                                    observed at stopei */
static uint64_t svc_n_doorbells; /* flat -> service doorbells */

/* ------------------------------------------------------------ */
/* Host console (SBI DBCN), for seat refusals only: the       */
/* detail a refusal owes the program that hit it              */
/* ------------------------------------------------------------ */

struct svc_peer_sbi_ret { long error, value; };

static struct svc_peer_sbi_ret svc_peer_sbi(unsigned long eid,
                                            unsigned long fid,
                                            unsigned long a0,
                                            unsigned long a1,
                                            unsigned long a2)
{
    register unsigned long r_a0 __asm__("a0") = a0;
    register unsigned long r_a1 __asm__("a1") = a1;
    register unsigned long r_a2 __asm__("a2") = a2;
    register unsigned long r_a6 __asm__("a6") = fid;
    register unsigned long r_a7 __asm__("a7") = eid;
    __asm__ volatile("ecall"
                     : "+r"(r_a0), "+r"(r_a1)
                     : "r"(r_a2), "r"(r_a6), "r"(r_a7)
                     : "memory");
    {
        struct svc_peer_sbi_ret r = { (long)r_a0, (long)r_a1 };
        return r;
    }
}

static void svc_peer_puts(const char *s)
{
    unsigned long n = 0, a = (unsigned long)s;
    while (s[n])
        n++;
    svc_peer_sbi(EID_DBCN, 0, n, a & 0xFFFFFFFFul, a >> 32);
}

static void svc_peer_puthex(unsigned long v)
{
    char buf[19];
    int i;
    buf[0] = '0';
    buf[1] = 'x';
    for (i = 0; i < 16; i++) {
        int d = (int)((v >> (60 - 4 * i)) & 0xF);
        buf[2 + i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    }
    buf[18] = 0;
    svc_peer_puts(buf);
}

/* ------------------------------------------------------------ */
/* The device tree the TSM handed the flat program: the seat  */
/* check reads its memory node                                */
/* ------------------------------------------------------------ */

static unsigned int svc_peer_be32(const unsigned char *p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16)
         | ((unsigned int)p[2] << 8) | (unsigned int)p[3];
}

static int svc_peer_name_starts(const char *a, const char *prefix)
{
    while (*prefix) {
        if (*a++ != *prefix++)
            return 0;
    }
    return 1;
}

static int svc_peer_name_is(const char *a, const char *b)
{
    while (*b) {
        if (*a++ != *b++)
            return 0;
    }
    return *a == 0;
}

/* 1 when some memory node's span covers [addr, addr+len) */
static int svc_peer_mem_covers(unsigned long fdt,
                               unsigned long addr,
                               unsigned long len)
{
    const unsigned char *p = (const unsigned char *)fdt;
    const unsigned char *s;
    const char *strings;
    int addr_cells = 2, size_cells = 1;
    int depth = 0, in_memory = 0, covers = 0;

    if (!fdt || svc_peer_be32(p) != 0xd00dfeedu)
        return 0;
    s = p + svc_peer_be32(p + 8);
    strings = (const char *)(p + svc_peer_be32(p + 12));
    for (;;) {
        unsigned int tok = svc_peer_be32(s);
        s += 4;
        if (tok == 1) {
            const char *name = (const char *)s;
            unsigned long n = 0;
            while (name[n])
                n++;
            if (depth == 1 && svc_peer_name_starts(name, "memory"))
                in_memory = 1;
            s += (n + 4) & ~3ul;
            depth++;
        } else if (tok == 2) {
            depth--;
            if (depth == 1)
                in_memory = 0;
        } else if (tok == 3) {
            unsigned int n = svc_peer_be32(s);
            const char *pname = strings + svc_peer_be32(s + 4);
            s += 8;
            if (depth == 1
                && svc_peer_name_is(pname, "#address-cells"))
                addr_cells = (int)svc_peer_be32(s);
            else if (depth == 1
                     && svc_peer_name_is(pname, "#size-cells"))
                size_cells = (int)svc_peer_be32(s);
            else if (in_memory && svc_peer_name_is(pname, "reg")) {
                const unsigned char *q = s;
                unsigned long b = 0, z = 0;
                int i;
                for (i = 0; i < addr_cells; i++) {
                    b = (b << 32) | svc_peer_be32(q);
                    q += 4;
                }
                for (i = 0; i < size_cells; i++) {
                    z = (z << 32) | svc_peer_be32(q);
                    q += 4;
                }
                if (b <= addr && addr + len <= b + z)
                    covers = 1;
            }
            s += (n + 3) & ~3u;
        } else if (tok == 4) {
        } else if (tok == 9) {
            break;
        } else {
            return 0;
        }
    }
    return covers;
}

/* ------------------------------------------------------------ */
/* The doorbell observation: this hart's IMSIC guest file,    */
/* reached through the S-level CSR window the TSM's host     */
/* geometry assigns to the host VM                            */
/* ------------------------------------------------------------ */

static unsigned long svc_peer_rdtime(void)
{
    unsigned long t;
    __asm__ volatile("csrr %0, 0xc01" : "=r"(t)); /* time */
    return t;
}

/* 1 when the doorbell id is the guest file's top pending
 * interrupt.  The observation goes through stopei alone,
 * on measured grounds: in this seat (QEMU 10.0.0 TCG +
 * Salus) an access to sireg - read or write, at any
 * siselect in the eip/eie range - never returns (the
 * round-186 probes bracketed both accesses with prints;
 * siselect and stopei accesses on either side of them
 * complete), so the eip array cannot be read and the
 * file's eie word cannot be armed from here; stopei is
 * the one observation the seat leaves, and the pump's
 * completion-ring watch below does not depend on it.
 * Nothing is claimed: a claim is a sireg-class access,
 * and a pend that surfaces here simply keeps the pump
 * returning early while the caller drains the ring,
 * which is the outcome the bell exists to shorten. */
static int svc_peer_bell_take(void)
{
    unsigned long topei;

    __asm__ volatile("csrr %0, 0x15c" : "=r"(topei)); /* stopei */
    return (topei >> 16) == SVC_PEER_DOORBELL_ID;
}

/* ------------------------------------------------------------ */
/* The machine contract                                       */
/* ------------------------------------------------------------ */

static int tinycvirt_svc_machine_start_as(const void *image,
                                unsigned long image_size)
{
    (void)image_size;
    if (!&tinycvirt_cove_boot_a0 || !&tinycvirt_cove_boot_a1) {
        /* the CoVE entry globals are weak in this TU: a
         * program linked without the CoVE entry TU was not
         * booted through the agent seat's entry at all */
        svc_peer_puts("svc-peer: this seat is reached through "
                      "the CoVE entry (the boot agent's guest "
                      "loader); the program was not booted "
                      "that way\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }
    if (svc_up)
        return TINYCVIRT_OK;
    if (image) {
        /* the seat's service is placed and started by the
         * boot chain; an image handed here cannot be
         * honored and is refused by name, not ignored */
        svc_peer_puts("svc-peer: this seat's service is placed "
                      "by the boot chain; a service image handed "
                      "to the enable call cannot be used here - "
                      "enable with no image selected (NULL "
                      "options, or an options block whose image "
                      "is NULL) to use the boot handoff's "
                      "service\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }
    if (&tinycvirt_cove_boot_a0 && tinycvirt_cove_boot_a0 != 0) {
        svc_peer_puts("svc-peer: the flat program must enter "
                      "on hart 0 on this seat; it entered on "
                      "hart ");
        svc_peer_puthex(tinycvirt_cove_boot_a0);
        svc_peer_puts(" - the boot chain's partition assigns "
                      "hart 0 to the flat seat\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }
    if (!svc_peer_mem_covers(tinycvirt_cove_boot_a1,
                             SVC_PEER_WINDOW_GPA,
                             TINYCSVC_WINDOW_SIZE)
        || !svc_peer_mem_covers(tinycvirt_cove_boot_a1,
                                SVC_PEER_LEDGER_GPA,
                                SVC_PEER_LEDGER_SIZE)) {
        svc_peer_puts("svc-peer: the device tree handed to "
                      "the flat program advertises no memory "
                      "covering the channel window at ");
        svc_peer_puthex(SVC_PEER_WINDOW_GPA);
        svc_peer_puts(" and the ledger at ");
        svc_peer_puthex(SVC_PEER_LEDGER_GPA);
        svc_peer_puts(" - the boot chain must leave both "
                      "inside the flat partition's span\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }

    /* claim the channel: the window starts zeroed with its
     * header laid down, the ledger starts zeroed; the
     * component on the service side finds the window by its
     * header */
    memset((void *)SVC_PEER_WINDOW_GPA, 0, TINYCSVC_WINDOW_SIZE);
    memset((void *)SVC_PEER_LEDGER_GPA, 0, SVC_PEER_LEDGER_SIZE);
    {
        volatile struct tinycsvc_hdr *h =
            (volatile struct tinycsvc_hdr *)
            (unsigned long)SVC_PEER_WINDOW_GPA;
        h->magic = TINYCSVC_MAGIC;
        h->version = TINYCSVC_PROTO_VER;
        h->data_off = TINYCSVC_DATA_OFF;
        h->data_size = TINYCSVC_DATA_SIZE;
    }
    __asm__ volatile("fence rw,rw" ::: "memory");
    svc_n_rings = 0;
    svc_n_doorbells = 0;
    svc_up = 1;
    return TINYCVIRT_OK;
}

static void tinycvirt_svc_machine_stop_as(void)
{
    /* the framework lets go of the channel; the service is
     * a peer and its life is not ended from here */
    svc_up = 0;
}

static int tinycvirt_svc_machine_alive_as(void)
{
    return svc_up;
}

static int tinycvirt_svc_machine_pump_as(unsigned long budget_exits)
{
    unsigned long t0, span;

    if (!svc_up)
        return -1;
    if (svc_peer_bell_take()) {
        svc_n_rings++;
        return 0;
    }
    /* a bounded wait: the budget counts exits on the nested
     * seat; here it scales a time slice (10 MHz timebase),
     * long enough for a peer's answer, short enough for the
     * client's poll loop to stay responsive */
    span = budget_exits * 50ul;
    if (span > 250000ul)
        span = 250000ul;         /* at most ~25 ms a slice */
    t0 = svc_peer_rdtime();
    while (svc_peer_rdtime() - t0 < span) {
        if (svc_peer_bell_take()) {
            svc_n_rings++;
            return 0;
        }
    }
    return 0;
}

static void tinycvirt_svc_machine_doorbell_as(void)
{
    volatile uint64_t *ledger =
        (volatile uint64_t *)(unsigned long)SVC_PEER_LEDGER_GPA;

    __asm__ volatile("fence rw,rw" ::: "memory");
    ledger[0] = ledger[0] + 1;
    svc_n_doorbells++;
}

volatile uint8_t *tinycvirt_svc_machine_window_as(void)
{
    return (volatile uint8_t *)(unsigned long)SVC_PEER_WINDOW_GPA;
}

static void tinycvirt_svc_machine_stats_as(uint64_t *exits,
                                 uint64_t *doorbells)
{
    if (exits)
        *exits = svc_n_rings;
    if (doorbells)
        *doorbells = svc_n_doorbells;
}


/* ---------------------------------------------------------- */
/* The seat dispatch                                           */
/* ---------------------------------------------------------- */

#define SVC_SEAT_NONE 0
#define SVC_SEAT_STUB 1
#define SVC_SEAT_AGENT 2

static int svc_seat;

int tinycvirt_svc_machine_start(const void *image,
                                unsigned long image_size)
{
    int rc;
    if (image) {
        rc = tinycvirt_svc_machine_start_ss(image, image_size);
        if (rc == 0)
            svc_seat = SVC_SEAT_STUB;
        return rc;
    }
    rc = tinycvirt_svc_machine_start_as(image, image_size);
    if (rc == 0)
        svc_seat = SVC_SEAT_AGENT;
    return rc;
}

void tinycvirt_svc_machine_stop(void)
{
    if (svc_seat == SVC_SEAT_AGENT)
        tinycvirt_svc_machine_stop_as();
    else
        tinycvirt_svc_machine_stop_ss();
    svc_seat = SVC_SEAT_NONE;
}

int tinycvirt_svc_machine_alive(void)
{
    return svc_seat == SVC_SEAT_AGENT
        ? tinycvirt_svc_machine_alive_as()
        : tinycvirt_svc_machine_alive_ss();
}

int tinycvirt_svc_machine_pump(unsigned long budget_exits)
{
    return svc_seat == SVC_SEAT_AGENT
        ? tinycvirt_svc_machine_pump_as(budget_exits)
        : tinycvirt_svc_machine_pump_ss(budget_exits);
}

void tinycvirt_svc_machine_doorbell(void)
{
    if (svc_seat == SVC_SEAT_AGENT)
        tinycvirt_svc_machine_doorbell_as();
    else
        tinycvirt_svc_machine_doorbell_ss();
}

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    return svc_seat == SVC_SEAT_AGENT
        ? tinycvirt_svc_machine_window_as()
        : tinycvirt_svc_machine_window_ss();
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    if (svc_seat == SVC_SEAT_AGENT)
        tinycvirt_svc_machine_stats_as(exits, doorbells);
    else
        tinycvirt_svc_machine_stats_ss(exits, doorbells);
}
