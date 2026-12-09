/* tinycplat-ev test: event objects (wait/set), cooperative
 * flows and cross-CPU doorbells (tinycplat-ev.h), on two CPUs.
 *
 *   Phase A (single flow, no scheduler): wait woken by set()
 *   from the timer interrupt handler; set-before-wait is not
 *   lost (MANUAL latch and AUTO credit); AUTO credits are
 *   consumed one per wait; a timed wait returns
 *   TINYCPLAT_EV_ETIMEDOUT on schedule; a set/wait entry race
 *   driven by the tick never hangs or times out; wait() from
 *   inside the interrupt handler is refused with
 *   TINYCPLAT_EV_ECTX.
 *
 *   Phase B (flows on one CPU): two flows ping-pong through
 *   two AUTO events under the scheduler (wait blocks the flow,
 *   not the CPU), a layer-2 pooled flow runs, and a flow's
 *   timed wait expires while another flow keeps being
 *   scheduled.
 *
 *   Phase C (two CPUs): a flow on CPU 1 waits; CPU 0's normal
 *   flow sets the event and the doorbell wakes CPU 1; the
 *   reply comes back the same way; a second wake of CPU 1's
 *   flow is set() from CPU 0's interrupt handler.  Doorbells
 *   sent and taken are counted in tinycplat_ev_state.
 *
 * Bring-up of the second CPU is harness work and differs per
 * architecture: aarch64 and riscv64 park CPU 1 in their boot
 * stubs (stubs/aarch64-ws-stub.S, stubs/riscv64-ws-stub.S)
 * and release it through a mailbox; x86_64 copies the AP
 * trampoline (ws-x86-tramp.S, embedded via ws_tramp.h) to
 * 0x6000 and starts the AP with INIT/SIPI.
 *
 * Prints WS-OK and returns 0 when every phase holds.
 */
#include "tinycplat.h"
#include "tinycplat-ev.h"
#include "tinycplat-heap.h"

#define FAIL(n) return (n)

/* ---------------- phase A: single flow ---------------- */

static struct tinycplat_ev ev_irq;     /* MANUAL, set from tick */
static struct tinycplat_ev ev_manual;  /* MANUAL latch checks */
static struct tinycplat_ev ev_auto;    /* AUTO credit checks */
static struct tinycplat_ev ev_never;   /* never set: timeouts */
static struct tinycplat_ev ev_race;    /* AUTO, tick-driven race */
static struct tinycplat_ev ev_neg;     /* negative: wait in IRQ */
static struct tinycplat_ev ev_x, ev_y, ev_z;   /* phase C (below) */

static volatile int neg_done;
static volatile long neg_rc;
static volatile int race_armed;
static volatile unsigned long race_target;
static volatile int z_arm;

static int on_tick(int irq, struct tinycplat_regs *frame, void *ctx)
{
    unsigned long n = tinycplat_state.tick_count;
    (void)irq; (void)frame; (void)ctx;
    if (n == 5 && !neg_done) {
        neg_rc = tinycplat_ev_wait(&ev_neg, 10);
        neg_done = 1;
    }
    if (n == 40)
        tinycplat_ev_set(&ev_irq);
    if (race_armed && n >= race_target) {
        race_armed = 0;
        tinycplat_ev_set(&ev_race);
    }
    if (z_arm) {
        z_arm = 0;
        tinycplat_ev_set(&ev_z);
    }
    return 0;
}

/* ---------------- phase B: flows on one CPU ---------------- */

static struct tinycplat_sched sched0;
static struct tinycplat_ev ev_ping, ev_pong;
static volatile unsigned prod_n, cons_n, pool_n, spin_n;
static volatile long to_rc;
static unsigned char stack_prod[32768];
static unsigned char stack_cons[32768];
static unsigned char stack_to[32768];
static unsigned char stack_spin[32768];

static void fn_prod(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 50; i++) {
        if (tinycplat_ev_wait(&ev_ping, TINYCPLAT_EV_FOREVER) != 0)
            return;
        prod_n++;
        tinycplat_ev_set(&ev_pong);
    }
}

static void fn_cons(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 50; i++) {
        tinycplat_ev_set(&ev_ping);
        if (tinycplat_ev_wait(&ev_pong, TINYCPLAT_EV_FOREVER) != 0)
            return;
        cons_n++;
    }
}

static void fn_pool(void *arg)
{
    (void)arg;
    pool_n++;
}

static void fn_to(void *arg)
{
    (void)arg;
    to_rc = tinycplat_ev_wait(&ev_never, 150);
}

static void fn_spin(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 300; i++) {
        spin_n++;
        tinycplat_flow_yield();
    }
}

/* ---------------- phase C: two CPUs ---------------- */

static struct tinycplat_sched sched1;
static struct tinycplat_flow w_flow;
static volatile int w_stage;
static volatile long w_rc1, w_rc2;
static volatile int cpu1_done;
static unsigned char stack_w[65536];

static void fn_w(void *arg)
{
    (void)arg;
    w_stage = 1;
    w_rc1 = tinycplat_ev_wait(&ev_x, TINYCPLAT_EV_FOREVER);
    w_stage = 2;
    tinycplat_ev_set(&ev_y);
    w_rc2 = tinycplat_ev_wait(&ev_z, TINYCPLAT_EV_FOREVER);
    w_stage = 3;
}

static void cpu1_main(void)
{
    if (tinycplat_flow_init(&w_flow, &sched1, fn_w, 0,
                            stack_w, sizeof stack_w) != 0) {
        cpu1_done = -1;
        for (;;)
            tinycplat_cpu_halt();
    }
    tinycplat_sched_run(&sched1, 0, 0);
    cpu1_done = 1;
    for (;;)
        tinycplat_cpu_halt();
}

/* ---------------- per-architecture CPU-1 bring-up ---------------- */

#if defined(__x86_64__)
#include "ws_tramp.h"
static struct tinycplat_dtr shared_idtr;
static volatile int ap_alive;
static unsigned char stack_ap[65536];

static void ap_entry(void)
{
    tinycplat_lidt(&shared_idtr);
    tinycplat_sched_init(&sched1);
    tinycplat_irq_enable();
    ap_alive = 1;
    cpu1_main();
}

static int start_cpu1(void)
{
    unsigned long t0;
    unsigned i;

    for (i = 0; i < ws_tramp_len; i++)
        ((volatile unsigned char *)0x6000)[i] = ws_tramp[i];
    *(volatile unsigned long *)0x5F00 = tinycplat_read_cr3();
    *(volatile unsigned long *)0x5F08 =
        (unsigned long)(stack_ap + sizeof stack_ap);
    *(volatile unsigned long *)0x5F10 = (unsigned long)ap_entry;
    tinycplat_sidt(&shared_idtr);
    /* INIT, then SIPI twice (vector 0x06 -> 0x6000) */
    tinycplat_lapic_write(0x310, 1u << 24);
    tinycplat_lapic_write(0x300, 0x4500);
    t0 = tinycplat_state.tick_count;
    while (tinycplat_state.tick_count - t0 < 2)
        tinycplat_cpu_relax();
    for (i = 0; i < 2; i++) {
        tinycplat_lapic_write(0x310, 1u << 24);
        tinycplat_lapic_write(0x300, 0x4600 | 0x06);
        t0 = tinycplat_state.tick_count;
        while (tinycplat_state.tick_count - t0 < 1)
            tinycplat_cpu_relax();
    }
    t0 = tinycplat_state.tick_count;
    while (!ap_alive) {
        if (tinycplat_state.tick_count - t0 > 500)
            return -1;
        tinycplat_cpu_relax();
    }
    return 0;
}
#elif defined(__aarch64__)
/* CPU 1 is started by the boot stub itself (its EL2 PSCI
 * call parks CPU 1 at EL2 on this mailbox; see
 * stubs/aarch64-ws-stub.S).  The payload only fills the
 * mailbox - the start itself needs EL2, which the payload,
 * running at EL1, does not have. */
#define A64_MAILBOX ((volatile unsigned long *)0x40070000ul)
static unsigned char stack_ap[65536];

static void ap_entry(void)
{
    tinycplat_vectors_install();
    tinycplat_sched_init(&sched1);
    tinycplat_irq_enable();
    cpu1_main();
}

static int start_cpu1(void)
{
    unsigned long t0;

    A64_MAILBOX[0] = (unsigned long)ap_entry;
    A64_MAILBOX[1] = (unsigned long)(stack_ap + sizeof stack_ap);
    A64_MAILBOX[2] = 1;                       /* go */
    t0 = tinycplat_state.tick_count;
    while (w_stage == 0 && cpu1_done == 0) {
        if (tinycplat_state.tick_count - t0 > 500)
            return -2;
        tinycplat_cpu_relax();
    }
    return 0;
}
#elif defined(__riscv) && __riscv_xlen == 64
extern char __tinycplat_rv_trap[];
void __tinycplat_mscratch_write(unsigned long v);
static unsigned char rv_frame1[8192] __attribute__((aligned(16)));
static unsigned char stack_ap[65536];
#define RV_MAILBOX ((volatile unsigned long *)0x803FF000)

static void ap_entry(void)
{
    __tinycplat_mscratch_write((unsigned long)rv_frame1);
    tinycplat_mtvec_write((unsigned long)__tinycplat_rv_trap);
    tinycplat_sched_init(&sched1);
    tinycplat_irq_enable();
    cpu1_main();
}

static int start_cpu1(void)
{
    unsigned long t0;

    RV_MAILBOX[0] = (unsigned long)ap_entry;
    RV_MAILBOX[1] = (unsigned long)(stack_ap + sizeof stack_ap);
    RV_MAILBOX[3] = 0;
    RV_MAILBOX[2] = 1;
    *(volatile uint32_t *)(0x2000000ul + 4) = 1;   /* MSIP hart 1 */
    t0 = tinycplat_state.tick_count;
    while (w_stage == 0 && cpu1_done == 0) {
        if (tinycplat_state.tick_count - t0 > 500)
            return -1;
        tinycplat_cpu_relax();
    }
    return 0;
}
#endif

/* ---------------- main ---------------- */

static int ws_main(void)
{
    struct tinycplat_irq_options opts;
    unsigned long t0, dt, guard;
    long rc;
    struct tinycplat_flow f_prod, f_cons, f_to, f_spin, *f_pool;

    tinycplat_console_bringup(0);
    tinycplat_ev_init(&ev_irq, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_manual, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_auto, TINYCPLAT_EV_AUTO);
    tinycplat_ev_init(&ev_never, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_race, TINYCPLAT_EV_AUTO);
    tinycplat_ev_init(&ev_neg, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_ping, TINYCPLAT_EV_AUTO);
    tinycplat_ev_init(&ev_pong, TINYCPLAT_EV_AUTO);
    tinycplat_ev_init(&ev_x, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_y, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_z, TINYCPLAT_EV_MANUAL);

    opts.timer_hz = 100;
    opts.controller = 0;
    opts.enable_on_finish = 1;
    opts.tick_fn = on_tick;
    opts.tick_ctx = 0;
    if (tinycplat_irq_bringup(&opts))
        FAIL(21);

    /* ---- phase A ---- */
    guard = 0;
    while (!neg_done) {
        if (++guard > 200000000ul)
            FAIL(22);
        tinycplat_cpu_relax();
    }
    if (neg_rc != TINYCPLAT_EV_ECTX)
        FAIL(23);

    t0 = tinycplat_state.tick_count;
    rc = tinycplat_ev_wait(&ev_irq, 5000);
    dt = tinycplat_state.tick_count - t0;
    if (rc != TINYCPLAT_EV_OK)
        FAIL(24);
    if (dt < 20 || dt > 150)
        FAIL(25);

    /* set before wait: no sleep, MANUAL latch not consumed */
    tinycplat_ev_set(&ev_manual);
    t0 = tinycplat_state.tick_count;
    rc = tinycplat_ev_wait(&ev_manual, 1000);
    if (rc != TINYCPLAT_EV_OK || tinycplat_state.tick_count - t0 > 1)
        FAIL(26);
    if (!tinycplat_ev_poll(&ev_manual))
        FAIL(27);
    rc = tinycplat_ev_wait(&ev_manual, 0);
    if (rc != TINYCPLAT_EV_OK)
        FAIL(28);
    tinycplat_ev_clear(&ev_manual);
    if (tinycplat_ev_poll(&ev_manual))
        FAIL(29);
    rc = tinycplat_ev_wait(&ev_manual, 0);
    if (rc != TINYCPLAT_EV_ETIMEDOUT)
        FAIL(30);

    /* AUTO: one credit, one pass */
    tinycplat_ev_set(&ev_auto);
    rc = tinycplat_ev_wait(&ev_auto, 1000);
    if (rc != TINYCPLAT_EV_OK)
        FAIL(31);
    rc = tinycplat_ev_wait(&ev_auto, 0);
    if (rc != TINYCPLAT_EV_ETIMEDOUT)
        FAIL(32);

    /* timeout on schedule */
    t0 = tinycplat_state.tick_count;
    rc = tinycplat_ev_wait(&ev_never, 250);
    dt = tinycplat_state.tick_count - t0;
    if (rc != TINYCPLAT_EV_ETIMEDOUT)
        FAIL(33);
    if (dt < 22 || dt > 60)
        FAIL(34);

    /* entry race: the tick sets the event 0..2 ticks out, over
     * and over; every wait must be satisfied by the latch or by
     * the wake, never by its (long) timeout */
    {
        int i;
        for (i = 0; i < 60; i++) {
            race_target = tinycplat_state.tick_count + (i % 3);
            race_armed = 1;
            rc = tinycplat_ev_wait(&ev_race, 2000);
            if (rc != TINYCPLAT_EV_OK)
                FAIL(35);
        }
    }
    tinycplat_puts("WS-A-OK\n");

    /* ---- phase B ---- */
    tinycplat_sched_init(&sched0);
    if (tinycplat_flow_init(&f_prod, &sched0, fn_prod, 0,
                            stack_prod, sizeof stack_prod))
        FAIL(36);
    if (tinycplat_flow_init(&f_cons, &sched0, fn_cons, 0,
                            stack_cons, sizeof stack_cons))
        FAIL(37);
    if (tinycplat_flow_init(&f_to, &sched0, fn_to, 0,
                            stack_to, sizeof stack_to))
        FAIL(38);
    if (tinycplat_flow_init(&f_spin, &sched0, fn_spin, 0,
                            stack_spin, sizeof stack_spin))
        FAIL(39);
    /* Layer-2 flow stacks come from the heap (round 163's
     * pool went to the round-150 heap at integration): this
     * payload builds its heap over a static region first, the
     * bring-up a flow_create consumer owes the library. */
    {
        static unsigned char ws_heap[256 * 1024];
        if (tinycplat_heap_add_region(ws_heap, sizeof ws_heap) != 0)
            FAIL(40);
    }
    f_pool = tinycplat_flow_create(&sched0, fn_pool, 0, 0);
    if (!f_pool)
        FAIL(40);
    tinycplat_sched_run(&sched0, 0, 0);
    if (prod_n != 50 || cons_n != 50)
        FAIL(41);
    if (pool_n != 1)
        FAIL(42);
    if (to_rc != TINYCPLAT_EV_ETIMEDOUT)
        FAIL(43);
    if (spin_n != 300)
        FAIL(44);
    if (tinycplat_flow_destroy(f_pool) != 0)
        FAIL(45);
    tinycplat_puts("WS-B-OK prod=");
    tinycplat_print_dec((long)prod_n);
    tinycplat_puts(" cons=");
    tinycplat_print_dec((long)cons_n);
    tinycplat_puts(" switches=");
    tinycplat_print_dec((long)tinycplat_ev_state.switches);
    tinycplat_puts("\n");

    /* ---- phase C ---- */
    if (start_cpu1() != 0)
        FAIL(46);
    guard = 0;
    while (w_stage < 1) {
        if (++guard > 200000000ul)
            FAIL(47);
        tinycplat_cpu_relax();
    }
    /* let the flow actually block before ringing it */
    t0 = tinycplat_state.tick_count;
    while (tinycplat_state.tick_count - t0 < 3)
        tinycplat_cpu_relax();
    {
        unsigned long sent0 = tinycplat_ev_state.doorbells_sent;
        unsigned long taken0 = tinycplat_ev_state.doorbells_taken;

        tinycplat_ev_set(&ev_x);
        rc = tinycplat_ev_wait(&ev_y, 5000);
        if (rc != TINYCPLAT_EV_OK)
            FAIL(48);
        if (w_rc1 != TINYCPLAT_EV_OK || w_stage < 2)
            FAIL(49);
        z_arm = 1;
        guard = 0;
        while (w_stage < 3) {
            if (++guard > 200000000ul)
                FAIL(50);
            tinycplat_cpu_relax();
        }
        guard = 0;
        while (!cpu1_done) {
            if (++guard > 200000000ul)
                FAIL(51);
            tinycplat_cpu_relax();
        }
        if (cpu1_done != 1 || w_rc2 != TINYCPLAT_EV_OK)
            FAIL(52);
        if (tinycplat_ev_state.doorbells_sent <= sent0 ||
            tinycplat_ev_state.doorbells_taken <= taken0)
            FAIL(53);
        tinycplat_puts("WS-C-OK bells-sent=");
        tinycplat_print_dec((long)tinycplat_ev_state.doorbells_sent);
        tinycplat_puts(" bells-taken=");
        tinycplat_print_dec((long)tinycplat_ev_state.doorbells_taken);
        tinycplat_puts("\n");
    }

    tinycplat_puts("WS-OK\n");
    return 0;
}

int main(void)
{
    return ws_main();
}
