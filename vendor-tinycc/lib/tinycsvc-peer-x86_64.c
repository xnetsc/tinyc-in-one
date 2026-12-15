/* tinycsvc-peer-x86_64.c - the flat side's resource
 * surface for the peer seat (tinycsvc-peer.h): CPU
 * migration and frame-pool lending between the flat
 * program and the co-resident service Linux.
 *
 * Both operations are ledger handovers, never orders: a
 * CPU changes sides by being offlined by its owner, marked
 * FREE in the ledger, and onlined by its new owner - the
 * service onlines through its own hotplug path at its
 * worker's hand, the flat side through an INIT/SIPI into
 * the small worker loop below.  A frame-pool block changes
 * sides by its owner byte in the ledger, claimed under the
 * ledger lock; the consumer on each side is its own
 * business (the service worker maps claimed blocks as its
 * arena through its channel device; here the caller gets
 * addresses).
 *
 * The migrated CPU runs tinycsvc_peer_cpu_main: it counts
 * into the ledger so the handover's evidence - work never
 * stops being counted, it only changes which side counts
 * it - is a pair of numbers either side can read.
 *
 * The startup climb is the one piece of this seat that is
 * not C: a CPU an INIT/SIPI starts begins in real mode,
 * and the instructions that climb out of it are encoded in
 * the mode being left.  The climb is a single page image,
 * shared with the entry stub (which starts the service
 * kernel's boot CPU from the twin page): the writer copies
 * the image into the reserved trampoline page, fills its
 * data block (entry, stack, arguments, CR3), and sends the
 * SIPI for that page.  The image's source is
 * tests/tinycplat/stubs/peer-trampoline-x86_64.S; the
 * bytes below are its assembled form, regenerated as
 * that file describes.
 */
#include "tinycplat.h"
#include "tinycsvc-peer.h"

extern void __peer_lock(volatile uint32_t *p);
extern void __peer_unlock(volatile uint32_t *p);

/* what flat_start hands the migrated CPU: the descriptor
 * table this side runs with, so the receiving CPU adopts
 * the same tables before it touches the shared vector
 * table (whose gates name the installing CPU's code
 * segment - see tinycsvc_peer_cpu_main). */
struct peer_cpu_handoff {
    struct tinycplat_dtr gdtr;
    uint64_t cs;
    uint64_t ss;
};

extern uint16_t peer_read_cs(void);
extern uint16_t peer_read_ss(void);
extern void peer_cpu_adopt_gdt(const struct tinycplat_dtr *d,
                               uint64_t cs, uint64_t ss);

/* defined below; the startup page's data block names it */
void tinycsvc_peer_cpu_main(uint64_t idx,
                            const struct peer_cpu_handoff *ho);

static struct peer_cpu_handoff peer_handoff;

extern void *memset(void *dst, int c, unsigned long n);
extern void *memcpy(void *dst, const void *src,
                    unsigned long n);

/* the flat side's own handover waits (its worker CPU
 * starting and stopping) keep this elapsed bound: that
 * worker's first ledger act is the word waited on, so
 * no progress fact precedes it.  The waits on the
 * service worker use the progress wait further down,
 * bounded by the liveness model the svc pump on this
 * seat uses (tinycvirt-svc-peer-x86_64.c): once the
 * worker has been heard from, this much heartbeat
 * silence is a dead peer; before its first beat, this
 * much grace. */
#define PEER_WAIT_NS (600ull * 1000000000ull)
#define PEER_DEATH_NS   (120ull * 1000000000ull)
#define PEER_GRACE_NS   (900ull * 1000000000ull)

/* the trampoline page this side starts migrated CPUs
 * from: reserved by the entry stub at boot (its twin at
 * 0x70000 starts the service boot CPU) and struck from the
 * service kernel's memory map, so it is never another
 * owner's memory.  Its layout is the shared image's:
 * code at 0, GDT at +0x200, the writer's far pointer at
 * +0x2E0, GDT descriptor at +0x2F0, data block at +0xF00. */
#define PEER_TRAMP_PA    0x9000ull
#define PEER_TRAMP_DATA  0xF00u
#define PEER_TRAMP_FAR   0x2E0u
#define PEER_TRAMP_GDTD  0x2F0u

static const uint8_t peer_trampoline_page[0x230] = {
    0xfa,0x8c,0xc8,0x8e,0xd8,0x89,0xc3,0x0f,0x01,0x16,0xf0,0x02,
    0x0f,0x20,0xc0,0x66,0x83,0xc8,0x01,0x66,0x25,0xff,0xff,0xff,
    0x9f,0x0f,0x22,0xc0,0x66,0xff,0x2e,0xe0,0x02,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x66,0xb8,0x10,0x00,0x8e,0xd8,0x8e,0xc0,
    0x8e,0xd0,0x0f,0xb7,0xdb,0xc1,0xe3,0x04,0x8d,0xa3,0x00,0x0f,
    0x00,0x00,0xb8,0x20,0x06,0x00,0x00,0x0f,0x22,0xe0,0x8b,0x83,
    0x20,0x0f,0x00,0x00,0x0f,0x22,0xd8,0xb9,0x80,0x00,0x00,0xc0,
    0x0f,0x32,0x0d,0x00,0x01,0x00,0x00,0x0f,0x30,0x0f,0x20,0xc0,
    0x0d,0x01,0x00,0x00,0x80,0x0f,0x22,0xc0,0x6a,0x18,0x8d,0x83,
    0xc0,0x00,0x00,0x00,0x50,0xcb,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x66,0xb8,0x20,0x00,0x8e,0xd8,0x8e,0xc0,0x8e,0xd0,0x48,0x8b,
    0xa3,0x08,0x0f,0x00,0x00,0x48,0x8b,0xbb,0x10,0x0f,0x00,0x00,
    0x48,0x8b,0xb3,0x18,0x0f,0x00,0x00,0x48,0x8b,0x83,0x00,0x0f,
    0x00,0x00,0xff,0xe0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0xff,0xff,0x00,0x00,0x00,0x9a,0xcf,0x00,
    0xff,0xff,0x00,0x00,0x00,0x92,0xcf,0x00,0xff,0xff,0x00,0x00,
    0x00,0x9a,0xaf,0x00,0xff,0xff,0x00,0x00,0x00,0x92,0xcf,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};

static uint8_t peer_stacks[TINYCSVC_LEDGER_MAX_CPUS][16384]
    __attribute__((aligned(16)));

/* ---------------------------------------------------------- */
/* time: the TSC, calibrated once against PIT channel 2     */
/* (the platform layer's own calibration window, borrowed   */
/* before anything of the program's runs on it)             */
/* ---------------------------------------------------------- */

static uint64_t peer_tsc_hz;

static void peer_calibrate_tsc(void)
{
    uint8_t gate;
    uint64_t t0, t1;

    if (peer_tsc_hz)
        return;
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

static uint64_t peer_now_ns(void)
{
    uint64_t t;

    peer_calibrate_tsc();
    t = tinycplat_rdtsc();
    return (t / peer_tsc_hz) * 1000000000ull
         + (t % peer_tsc_hz) * 1000000000ull / peer_tsc_hz;
}

static void peer_spin_ns(uint64_t ns)
{
    uint64_t end = peer_now_ns() + ns;

    while (peer_now_ns() < end)
        __asm__ volatile("pause");
}

const struct tinycplat_peer_desc *tinycsvc_peer_desc(void)
{
    const struct tinycplat_bootinfo *bi = tinycplat_bootinfo();
    const struct tinycplat_peer_desc *d;

    if (!bi || !bi->peer_desc)
        return 0;
    d = (const struct tinycplat_peer_desc *)
        (unsigned long)bi->peer_desc;
    if (d->magic != TINYCPLAT_PEER_DESC_MAGIC
        || d->version != TINYCPLAT_PEER_DESC_VERSION)
        return 0;
    return d;
}

volatile struct tinycsvc_ledger *tinycsvc_peer_ledger(void)
{
    const struct tinycplat_peer_desc *d = tinycsvc_peer_desc();

    if (!d)
        return 0;
    return (volatile struct tinycsvc_ledger *)
        (unsigned long)d->ledger_pa;
}

/* The two-stage boot's decision section (the ledger's snap
 * words): read the wait's published facts under the ledger
 * lock, and give a decision.  The first stage polls the
 * ledger the way the service worker does, so giving the
 * decision needs no doorbell. */
int tinycsvc_peer_snap_read(uint32_t *state_out, uint32_t *seq_out,
                            int32_t *result_out,
                            struct tinycsvc_snap_info *info_out)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();

    if (!l)
        return -1;
    __peer_lock(&l->lock);
    *state_out = l->snap_state;
    *seq_out = l->snap_boot_seq;
    *result_out = l->snap_result;
    if (info_out) {
        info_out->present = l->snap_info.present;
        info_out->header_ok = l->snap_info.header_ok;
        info_out->last_result = l->snap_info.last_result;
        info_out->reserved0 = 0;
        info_out->time = l->snap_info.time;
        info_out->size = l->snap_info.size;
        __builtin_memcpy(info_out->image_id, (const void *)l->snap_info.image_id,
                         TINYCSVC_SNAP_ID_SIZE);
    }
    __peer_unlock(&l->lock);
    return 0;
}

void tinycsvc_peer_snap_decide(uint32_t seq, uint32_t decision)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();

    if (!l)
        return;
    __peer_lock(&l->lock);
    /* the result word clears as the decision lands: what it
     * holds afterwards is this decision's outcome, never a
     * previous wait's */
    l->snap_result = 0;
    l->snap_decision = decision;
    l->snap_decision_seq = seq;
    __peer_unlock(&l->lock);
}

/* wait until a ledger word equals a value; 0 or timeout.
 * This form serves the flat side's own worker handovers
 * (cpu_flat_start, cpu_flat_stop): the worker waited on
 * is this side's own CPU, started by this side's own
 * startup sequence.  The wait spins: on this
 * architecture a halt with interrupts masked would not
 * wake, and the waits here watch another processor
 * work, which is exactly the case a bounded spin is
 * for. */
static int peer_wait_u32(volatile uint32_t *p, uint32_t want)
{
    uint64_t deadline = peer_now_ns() + PEER_WAIT_NS;

    while (*p != want) {
        if (peer_now_ns() >= deadline)
            return TINYCSVC_PEER_E_TIMEOUT;
        __asm__ volatile("pause");
    }
    return 0;
}

/* wait until a ledger word equals a value, while the
 * service worker that owes the word is alive.  The
 * worker's command dispatch - the loop that acks the
 * cpu and mem commands and starts and stops the
 * counting children - is the same loop that advances
 * svc_heartbeat in this ledger, so the heartbeat is
 * this wait's progress fact: while it moves, the
 * worker is cycling and the wait continues, however
 * long the hotplug walk underneath takes on the
 * emulated seat.  The wait ends when the word lands,
 * when the worker announces its own restart (the life
 * that owed the word is over), or when the heartbeat
 * has stood still for the death bound above (the
 * grace bound before its first beat); the two failure
 * ends return the same TINYCSVC_PEER_E_TIMEOUT the
 * elapsed wait returned.  The elapsed count that used
 * to end these waits is gone: the clock that
 * denominated it overstates elapsed time under
 * emulation load, and a worker still walking its
 * hotplug path was being named lost (the round-265
 * D2 class). */
static int peer_wait_svc_u32(volatile struct tinycsvc_ledger *l,
                             volatile uint32_t *p, uint32_t want)
{
    uint64_t hb = l->svc_heartbeat;
    uint64_t tick = peer_now_ns();

    while (*p != want) {
        uint64_t now = peer_now_ns();
        uint64_t cur = l->svc_heartbeat;

        if (l->svc_state == TINYCSVC_PEER_SVC_REBOOTING)
            return TINYCSVC_PEER_E_TIMEOUT;
        if (cur != hb) {
            hb = cur;
            tick = now;
        } else if (now - tick >= (hb ? PEER_DEATH_NS
                                     : PEER_GRACE_NS))
            return TINYCSVC_PEER_E_TIMEOUT;
        __asm__ volatile("pause");
    }
    return 0;
}

/* ---------------------------------------------------------- */
/* CPU migration                                              */
/* ---------------------------------------------------------- */

static int peer_cpu_cmd(unsigned idx, uint32_t cmd)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    uint32_t seq;
    int rc;

    if (!l || idx >= TINYCSVC_LEDGER_MAX_CPUS)
        return TINYCSVC_PEER_E_NOPEER;
    __peer_lock(&l->lock);
    seq = l->cpu_cmd_seq[idx] + 1;
    l->cpu_cmd[idx] = cmd;
    l->cpu_cmd_seq[idx] = seq;
    __peer_unlock(&l->lock);
    rc = peer_wait_svc_u32(l, &l->cpu_ack_seq[idx], seq);
    return rc;
}

int tinycsvc_peer_cpu_svc_online(unsigned idx)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    int rc;

    if (!l || idx >= TINYCSVC_LEDGER_MAX_CPUS)
        return TINYCSVC_PEER_E_NOPEER;
    if (l->cpu_owner[idx] == TINYCSVC_PEER_OWNER_FLAT)
        return TINYCSVC_PEER_E_STATE;
    if (l->cpu_owner[idx] == TINYCSVC_PEER_OWNER_SVC
        && l->cpu_started[idx])
        return 0;   /* already the service's, and counting */
    /* the service owns it but has it offline (its state
     * after boot, or after a restart): the request is what
     * brings the CPU up, so it is issued either way */
    rc = peer_cpu_cmd(idx, TINYCSVC_PEER_CPU_CMD_ONLINE_SVC);
    if (rc)
        return rc;
    if (l->cpu_owner[idx] != TINYCSVC_PEER_OWNER_SVC)
        return TINYCSVC_PEER_E_STATE;
    return peer_wait_svc_u32(l, &l->cpu_started[idx], 1);
}

int tinycsvc_peer_cpu_svc_offline(unsigned idx)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    int rc;

    if (!l || idx >= TINYCSVC_LEDGER_MAX_CPUS)
        return TINYCSVC_PEER_E_NOPEER;
    if (l->cpu_owner[idx] == TINYCSVC_PEER_OWNER_FREE)
        return 0;
    if (l->cpu_owner[idx] != TINYCSVC_PEER_OWNER_SVC)
        return TINYCSVC_PEER_E_STATE;
    rc = peer_cpu_cmd(idx, TINYCSVC_PEER_CPU_CMD_OFFLINE);
    if (rc)
        return rc;
    if (l->cpu_owner[idx] != TINYCSVC_PEER_OWNER_FREE)
        return TINYCSVC_PEER_E_STATE;
    /* the service's worker loop on that CPU is stopped by
     * the offline itself; the started word is its own to
     * clear, and it does so before it frees the CPU */
    return peer_wait_svc_u32(l, &l->cpu_started[idx], 0);
}

/* this side's local APIC, software-enabled if nothing has
 * done it yet: sending the INIT/SIPI below is the only
 * thing in this unit that needs it, and the enable is this
 * CPU's own state, nobody else's line */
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

static void peer_icr(unsigned apic, uint32_t lo)
{
    tinycplat_lapic_write(0x310, apic << 24);
    tinycplat_lapic_write(0x300, lo);
    while (tinycplat_lapic_read(0x300) & (1u << 12))
        __asm__ volatile("pause");
}

int tinycsvc_peer_cpu_flat_start(unsigned idx)
{
    const struct tinycplat_peer_desc *d = tinycsvc_peer_desc();
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    volatile uint8_t *page =
        (volatile uint8_t *)(unsigned long)PEER_TRAMP_PA;
    volatile uint64_t *data;
    unsigned i;

    if (!d || !l || idx >= TINYCSVC_LEDGER_MAX_CPUS)
        return TINYCSVC_PEER_E_NOPEER;
    __peer_lock(&l->lock);
    if (l->cpu_owner[idx] != TINYCSVC_PEER_OWNER_FREE) {
        __peer_unlock(&l->lock);
        return TINYCSVC_PEER_E_STATE;
    }
    l->cpu_owner[idx] = TINYCSVC_PEER_OWNER_FLAT;
    l->cpu_started[idx] = 0;
    __peer_unlock(&l->lock);

    /* lay the startup page and its data block: the entry
     * is the worker loop, the stack is this side's own,
     * the page tables are the ones this CPU already runs
     * (the loader's identity map covers the whole machine,
     * the ledger and this image included).  The CPU index
     * is the APIC id: on this seat's machine the two
     * numberings are the same (the plan's svc_boot_cpu_id
     * names the service's boot CPU the same way). */
    for (i = 0; i < 4096; i++)
        page[i] = 0;
    memcpy((void *)page, peer_trampoline_page,
           sizeof(peer_trampoline_page));
    *(volatile uint32_t *)(page + PEER_TRAMP_FAR) =
        (uint32_t)(PEER_TRAMP_PA + 0x40);
    *(volatile uint16_t *)(page + PEER_TRAMP_FAR + 4) = 0x08;
    *(volatile uint16_t *)(page + PEER_TRAMP_GDTD) = 0x2F;
    *(volatile uint32_t *)(page + PEER_TRAMP_GDTD + 2) =
        (uint32_t)(PEER_TRAMP_PA + 0x200);
    data = (volatile uint64_t *)(page + PEER_TRAMP_DATA);
    data[0] = (uint64_t)(unsigned long)
        tinycsvc_peer_cpu_main;
    data[1] = (uint64_t)(unsigned long)
        (peer_stacks[idx] + 16384);
    data[2] = idx;
    /* the handover names this side's descriptor tables:
     * the receiving CPU adopts them before it rebuilds
     * anything of its own (see the worker) */
    tinycplat_sgdt(&peer_handoff.gdtr);
    peer_handoff.cs = peer_read_cs();
    peer_handoff.ss = peer_read_ss();
    data[3] = (uint64_t)(unsigned long)&peer_handoff;
    data[4] = tinycplat_read_cr3();

    /* the architectural startup sequence: INIT (assert
     * and deassert), then the SIPI for the trampoline
     * page, twice per the specification's caution */
    peer_lapic_enable();
    peer_icr(idx, 0xC500);          /* INIT, level assert */
    peer_spin_ns(10000000ull);      /* 10 ms */
    peer_icr(idx, 0x8500);          /* INIT, deassert */
    peer_spin_ns(1000000ull);
    peer_icr(idx, 0x4600 | (PEER_TRAMP_PA >> 12));
    peer_spin_ns(1000000ull);
    peer_icr(idx, 0x4600 | (PEER_TRAMP_PA >> 12));
    return peer_wait_u32(&l->cpu_started[idx], 1);
}

int tinycsvc_peer_cpu_flat_stop(unsigned idx)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();

    if (!l || idx >= TINYCSVC_LEDGER_MAX_CPUS)
        return TINYCSVC_PEER_E_NOPEER;
    __peer_lock(&l->lock);
    if (l->cpu_owner[idx] != TINYCSVC_PEER_OWNER_FLAT) {
        __peer_unlock(&l->lock);
        return TINYCSVC_PEER_E_STATE;
    }
    /* freeing the word is the release: the worker loop
     * watches its own owner word, clears its started word
     * and parks itself for the next owner's INIT */
    l->cpu_owner[idx] = TINYCSVC_PEER_OWNER_FREE;
    __peer_unlock(&l->lock);
    return peer_wait_u32(&l->cpu_started[idx], 0);
}

/* the worker loop a migrated CPU runs on the flat side:
 * count while the CPU is ours, then hand it back */
void tinycsvc_peer_cpu_main(uint64_t idx,
                            const struct peer_cpu_handoff *ho)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();

    if (!l || idx >= TINYCSVC_LEDGER_MAX_CPUS)
        goto park;
    /* the receiving side of a CPU handover rebuilds the
     * CPU's per-CPU state from its own tables: the startup
     * page already rebuilt the translation regime, and the
     * exception entry is this side's own vector table from
     * here on.  Interrupts stay masked and no line is ever
     * targeted at a migrated CPU, so there is nothing to
     * drain or reroute when it leaves.
     *
     * The tables are the SENDER's, adopted whole, before
     * the vector table is touched: this architecture's
     * interrupt gates name the installing CPU's code
     * segment, and the vector table is one array shared by
     * every CPU of this side.  Installing from the startup
     * page's private GDT - whose code segment sits at a
     * different selector - would rewrite every gate with a
     * segment the other CPUs' tables do not carry, and the
     * next delivery on any of them would fault on the gate
     * itself.  (The aarch64 worker runs the same source
     * shape; its table entries name code addresses only,
     * so the question does not arise there.) */
    if (ho)
        peer_cpu_adopt_gdt(&ho->gdtr, ho->cs, ho->ss);
    tinycplat_vectors_install();
    l->cpu_started[idx] = 1;
    while (l->cpu_owner[idx] == TINYCSVC_PEER_OWNER_FLAT)
        l->flat_work[idx]++;
    l->cpu_started[idx] = 0;
park:
    /* park for the next owner's INIT: interrupts masked,
     * halted.  An INIT restarts this CPU under whoever
     * sends it, which is the whole of the handover's
     * return path on this architecture. */
    tinycplat_irq_disable();
    for (;;)
        tinycplat_cpu_halt();
}

uint64_t tinycsvc_peer_cpu_work(unsigned idx, int svc_side)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();

    if (!l || idx >= TINYCSVC_LEDGER_MAX_CPUS)
        return 0;
    return svc_side ? l->svc_work[idx] : l->flat_work[idx];
}

/* ---------------------------------------------------------- */
/* frame-pool lending                                         */
/* ---------------------------------------------------------- */

int tinycsvc_peer_mem_claim(unsigned n, unsigned *blocks_out)
{
    const struct tinycplat_peer_desc *d = tinycsvc_peer_desc();
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    unsigned total, i, got = 0;

    if (!d || !l)
        return TINYCSVC_PEER_E_NOPEER;
    total = (unsigned)(d->pool_size / d->pool_block_size);
    if (total > TINYCSVC_LEDGER_MAX_BLOCKS)
        total = TINYCSVC_LEDGER_MAX_BLOCKS;
    __peer_lock(&l->lock);
    for (i = 0; i < total && got < n; i++)
        if (l->pool_owner[i] == TINYCSVC_PEER_OWNER_FREE)
            got++;
    if (got < n) {
        __peer_unlock(&l->lock);
        return TINYCSVC_PEER_E_NOMEM;
    }
    got = 0;
    for (i = 0; i < total && got < n; i++) {
        if (l->pool_owner[i] == TINYCSVC_PEER_OWNER_FREE) {
            l->pool_owner[i] = TINYCSVC_PEER_OWNER_FLAT;
            blocks_out[got++] = i;
        }
    }
    l->pool_held_flat += n;
    __peer_unlock(&l->lock);
    return 0;
}

int tinycsvc_peer_mem_release(const unsigned *blocks, unsigned n)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    unsigned i;

    if (!l)
        return TINYCSVC_PEER_E_NOPEER;
    __peer_lock(&l->lock);
    for (i = 0; i < n; i++) {
        if (blocks[i] >= TINYCSVC_LEDGER_MAX_BLOCKS
            || l->pool_owner[blocks[i]]
                   != TINYCSVC_PEER_OWNER_FLAT) {
            __peer_unlock(&l->lock);
            return TINYCSVC_PEER_E_STATE;
        }
    }
    for (i = 0; i < n; i++)
        l->pool_owner[blocks[i]] = TINYCSVC_PEER_OWNER_FREE;
    l->pool_held_flat -= n;
    __peer_unlock(&l->lock);
    return 0;
}

static int peer_mem_cmd(uint32_t cmd, uint32_t blocks)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    uint32_t seq;
    int rc;

    if (!l)
        return TINYCSVC_PEER_E_NOPEER;
    __peer_lock(&l->lock);
    seq = l->mem_cmd_seq + 1;
    l->mem_cmd = cmd;
    l->mem_cmd_blocks = blocks;
    l->mem_cmd_seq = seq;
    __peer_unlock(&l->lock);
    rc = peer_wait_svc_u32(l, &l->mem_ack_seq, seq);
    if (rc)
        return rc;
    return (int)l->mem_result;
}

int tinycsvc_peer_mem_svc_claim(unsigned n)
{
    return peer_mem_cmd(TINYCSVC_PEER_MEM_CMD_CLAIM, n);
}

int tinycsvc_peer_mem_svc_release(void)
{
    return peer_mem_cmd(TINYCSVC_PEER_MEM_CMD_RELEASE, 0);
}

/* ---------------------------------------------------------- */
/* lifecycle observation                                      */
/* ---------------------------------------------------------- */

int tinycsvc_peer_request_reboot(void)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();

    if (!l)
        return TINYCSVC_PEER_E_NOPEER;
    __peer_lock(&l->lock);
    l->control |= TINYCSVC_PEER_CTL_REBOOT_REQ;
    __peer_unlock(&l->lock);
    return 0;
}

uint64_t tinycsvc_peer_svc_heartbeat(void)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();

    if (!l)
        return 0;
    return l->svc_heartbeat;
}

/* ---------------------------------------------------------- */
/* resource requests from the service side                    */
/* ---------------------------------------------------------- */

static tinycsvc_rsrc_handler peer_rsrc_handler;

void tinycsvc_peer_on_resource(tinycsvc_rsrc_handler h)
{
    peer_rsrc_handler = h;
}

/* The default action, and the whole of the default
 * handler: forward the request to the device the flat
 * side owns.  A console-write request is written to the
 * flat side's own serial console, byte for byte as the
 * service side sent it. */
int tinycsvc_peer_rsrc_forward(struct tinycsvc_rsrc_req *req)
{
    uint32_t i;

    switch (req->op) {
    case TINYCSVC_RSRC_OP_CONSOLE_WRITE:
        for (i = 0; i < req->len; i++)
            tinycplat_serial_putc(req->text[i]);
        return 0;
    default:
        return TINYCSVC_RSRC_E_OP;
    }
}

int tinycsvc_peer_rsrc_dispatch(void)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    int done = 0;

    if (!l)
        return 0;
    while (l->rsrc_tail != l->rsrc_head) {
        volatile struct tinycsvc_rsrc_slot *s =
            &l->rsrcq[l->rsrc_tail % TINYCSVC_RSRC_SLOTS];
        struct tinycsvc_rsrc_req req;
        int verdict;

        if (s->status != TINYCSVC_RSRC_ST_PENDING)
            break;      /* producer has not finished
                         * publishing this slot yet */
        req.op = s->op;
        req.len = s->len;
        req.seq = s->seq;
        req.text = (const char *)s->text;
        if (peer_rsrc_handler)
            verdict = peer_rsrc_handler(&req);
        else {
            verdict = tinycsvc_peer_rsrc_forward(&req);
            if (verdict == 0)
                l->rsrc_defaulted++;
        }
        __asm__ volatile ("" ::: "memory");
        s->status = verdict == 0 ? TINYCSVC_RSRC_OK : verdict;
        __asm__ volatile ("" ::: "memory");
        l->rsrc_tail++;
        l->rsrc_handled++;
        done++;
    }
    return done;
}
