/* tinycsvc-peer-riscv64.c - the flat side's resource
 * surface for the peer seat (tinycsvc-peer.h): CPU
 * migration and frame-pool lending between the flat
 * program and the co-resident service Linux.
 *
 * Both operations are ledger handovers, never orders: a
 * CPU changes sides by being offlined by its owner,
 * marked FREE in the ledger, and onlined by its new
 * owner - the service onlines through its own hotplug
 * path at its worker's hand (SBI HSM under it, served by
 * the entry stub), the flat side through the stub's
 * mailbox: the releasing act is filling the hart's slot
 * and pending its MSIP, and the parked hart's stub loop
 * releases it into the small worker loop below, in
 * M-mode, on the context the starting side filled in.
 * A frame-pool block changes sides by its owner byte in
 * the ledger, claimed under the ledger lock; the
 * consumer on each side is its own business (the service
 * worker maps claimed blocks as its arena through its
 * channel device; here the caller gets addresses).
 *
 * The migrated CPU runs tinycsvc_peer_cpu_main: it
 * counts into the ledger so the handover's evidence -
 * work never stops being counted, it only changes which
 * side counts it - is a pair of numbers either side can
 * read.  The logical CPU index the surface speaks is the
 * hart id itself on this seat: the plan's masks name
 * harts, the descriptor's own_cpu_id is a hart id, and
 * the mailbox is indexed by hart.
 */
#include "tinycplat.h"
#include "tinycsvc-peer.h"
#include "tinycsvc-peer-riscv64-stub.h"

extern int  __peer_cas32(volatile uint32_t *p, uint32_t old,
                         uint32_t newv);
extern void __peer_lock(volatile uint32_t *p);
extern void __peer_unlock(volatile uint32_t *p);
extern void __peer_cpu_entry(void);

extern void *memset(void *dst, int c, unsigned long n);

/* the flat side's own handover waits (its worker hart
 * starting and stopping) keep this elapsed bound: that
 * worker's first ledger act is the word waited on, so
 * no progress fact precedes it.  The waits on the
 * service worker use the progress wait further down,
 * bounded by the liveness model the svc pump on this
 * seat uses (tinycvirt-svc-peer-riscv64.c): once the
 * worker has been heard from, this much heartbeat
 * silence is a dead peer; before its first beat, this
 * much grace. */
#define PEER_WAIT_NS (600ull * 1000000000ull)
#define PEER_DEATH_NS   (120ull * 1000000000ull)
#define PEER_GRACE_NS   (900ull * 1000000000ull)

/* the CLINT: the platform layer's default base, the
 * address the whole seat is built against */
#define PEER_CLINT_BASE 0x02000000ul

struct peer_cpu_ctx {
    uint64_t stack_top;
    uint64_t idx;
};

static struct peer_cpu_ctx peer_ctxs[TINYCSVC_LEDGER_MAX_CPUS];
static uint8_t peer_stacks[TINYCSVC_LEDGER_MAX_CPUS][16384]
    __attribute__((aligned(16)));

static uint64_t peer_now_ns(void)
{
    /* the CLINT ticks at 10 MHz on this machine */
    return tinycplat_clint_mtime() * 100ull;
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
 * The halt between polls needs a wake source of its own:
 * a ledger ack is a memory write on the other side, no
 * interrupt accompanies it, and this seat's doorbell line
 * is the channel's, not the ledger's.  The machine layer's
 * pump arms the CLINT comparator for its own waits; this
 * wait does the same, under the same condition - only
 * while the program runs no tick of its own on the
 * comparator - and silences it again on the way out.
 * (Measured without it: the flat hart slept in the halt
 * past a completed handover, the ledger showing the ack,
 * the owner and the counting worker all in place.) */
/* this form serves the flat side's own worker handovers
 * (cpu_flat_start, cpu_flat_stop): the worker waited on
 * is this side's own hart, released by this side's own
 * mailbox and MSIP. */
static int peer_wait_u32(volatile uint32_t *p, uint32_t want)
{
    uint64_t deadline = peer_now_ns() + PEER_WAIT_NS;
    int own_wake = !(tinycplat_state.flags & TINYCPLAT_F_TIMER);
    int rc = 0;

    while (*p != want) {
        if (peer_now_ns() >= deadline) {
            rc = TINYCSVC_PEER_E_TIMEOUT;
            break;
        }
        if (own_wake)
            tinycplat_clint_set_mtimecmp(
                tinycplat_clint_mtime() + 250000ull);
        tinycplat_cpu_halt();
    }
    if (own_wake)
        tinycplat_clint_set_mtimecmp(~0ull);
    return rc;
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
 * D2 class).  The halt below arms the CLINT
 * comparator under the same condition, and silences
 * it the same way, as the elapsed wait's does. */
static int peer_wait_svc_u32(volatile struct tinycsvc_ledger *l,
                             volatile uint32_t *p, uint32_t want)
{
    uint64_t hb = l->svc_heartbeat;
    uint64_t tick = peer_now_ns();
    int own_wake = !(tinycplat_state.flags & TINYCPLAT_F_TIMER);
    int rc = 0;

    while (*p != want) {
        uint64_t now = peer_now_ns();
        uint64_t cur = l->svc_heartbeat;

        if (l->svc_state == TINYCSVC_PEER_SVC_REBOOTING) {
            rc = TINYCSVC_PEER_E_TIMEOUT;
            break;
        }
        if (cur != hb) {
            hb = cur;
            tick = now;
        } else if (now - tick >= (hb ? PEER_DEATH_NS
                                     : PEER_GRACE_NS)) {
            rc = TINYCSVC_PEER_E_TIMEOUT;
            break;
        }
        if (own_wake)
            tinycplat_clint_set_mtimecmp(
                tinycplat_clint_mtime() + 250000ull);
        tinycplat_cpu_halt();
    }
    if (own_wake)
        tinycplat_clint_set_mtimecmp(~0ull);
    return rc;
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

int tinycsvc_peer_cpu_flat_start(unsigned idx)
{
    const struct tinycplat_peer_desc *d = tinycsvc_peer_desc();
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    volatile struct tinycsvc_peer_stub_slot *s;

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

    peer_ctxs[idx].stack_top =
        (uint64_t)(unsigned long)(peer_stacks[idx] + 16384);
    peer_ctxs[idx].idx = idx;
    /* the release: fill the hart's mailbox slot, then
     * pend its MSIP - the parked hart's stub loop wakes
     * on the MSIP, consumes the slot and enters the
     * worker trampoline in M-mode with the context as
     * its argument.  The logical index is the hart id
     * itself on this seat, so the slot is the index's
     * own. */
    s = tinycsvc_peer_stub_slot(idx);
    s->entry = (uint64_t)(unsigned long)__peer_cpu_entry;
    s->arg = (uint64_t)(unsigned long)&peer_ctxs[idx];
    s->mode = PEER_STUB_MODE_M;
    __asm__ volatile ("" ::: "memory");
    s->flag = 1;
    __asm__ volatile ("" ::: "memory");
    *(volatile uint32_t *)(unsigned long)
        (PEER_CLINT_BASE + 4ul * idx) = 1;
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
     * and hands the hart back through the park address */
    l->cpu_owner[idx] = TINYCSVC_PEER_OWNER_FREE;
    __peer_unlock(&l->lock);
    return peer_wait_u32(&l->cpu_started[idx], 0);
}

/* the worker loop a migrated CPU runs on the flat side:
 * count while the CPU is ours, then hand it back */
void tinycsvc_peer_cpu_main(uint64_t idx)
{
    volatile struct tinycsvc_ledger *l = tinycsvc_peer_ledger();
    volatile struct tinycsvc_peer_stub_slot *s;

    if (!l || idx >= TINYCSVC_LEDGER_MAX_CPUS)
        return;   /* no ledger to count into and no owner
                   * to hand back to: the trampoline's
                   * backstop parks the hart */
    /* the receiving side of a CPU handover rebuilds the
     * CPU's per-CPU state from its own tables: on this
     * seat there is nothing to rebuild - the stub's trap
     * vector stays installed (it is the hart's M-mode
     * firmware, not either side's), the worker runs with
     * interrupts masked for its whole tenure as the stub
     * released it, and no interrupt line is ever targeted
     * at a migrated hart, so there is nothing to drain
     * or reroute when it leaves. */
    l->cpu_started[idx] = 1;
    while (l->cpu_owner[idx] == TINYCSVC_PEER_OWNER_FLAT)
        l->flat_work[idx]++;
    l->cpu_started[idx] = 0;
    /* hand the hart back: the park address the stub
     * published in this hart's slot is the stub's own
     * re-entry; jumping to it rejoins the park loop */
    s = tinycsvc_peer_stub_slot((unsigned)idx);
    ((void (*)(void))(unsigned long)s->park_addr)();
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
