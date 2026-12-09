/* Queue test: the queue surface of the platform library
 * (tinycplat-wq.h) - entry rings with an interrupt-safe push
 * side, the work queue, and the optional priority event loop.
 *
 *   A0  the create calls fail with ENOMEM before any heap
 *       exists (they are setup calls; the push side is not).
 *   A1  SPSC basics in process context: FIFO order, empty
 *       pop, argument validation.
 *   A2  SPSC full semantics: the ninth push on a capacity-8
 *       ring drops and counts; wrap-around keeps order.
 *   A2b MPSC full semantics: refusal + refused counter (the
 *       backpressure signal), dropped stays 0; the lock
 *       hooks are really taken; a half hook pair is EINVAL.
 *   A3  the timer interrupt produces into an SPSC ring at
 *       1000 Hz; the handler only pushes.  The consumer
 *       verifies entry integrity and monotone sequence, and
 *       at quiesce the counters reconcile exactly:
 *       attempts == popped + dropped.
 *   A4  the consumer burns five million iterations without
 *       popping: the tick count keeps advancing (interrupts
 *       are not lost while process context works long), the
 *       small ring drops and counts, counters reconcile.
 *   A5  MPSC under real concurrency: the timer handler and
 *       the main context produce into one ring; every entry
 *       arrives whole (mix word) and the counters reconcile:
 *       attempts == pushed + refused, popped == pushed.
 *   B   the capture precedent, end to end: the UART receive
 *       interrupt is on; the handler reads the perishable
 *       FIFO in the callback and pushes the bytes; the
 *       consumer must see the exact frame byte for byte.
 *       The frame is looped back by the UART itself where
 *       the model supports loopback; on aarch64 the harness
 *       sends it in through the receive FIFO instead (see
 *       wq_feed.py).
 *   C1  the event loop drains strict-priority-first.
 *   C1b the service-channel shape with direct posts: request
 *       work items are processed by the loop, each posts a
 *       completion item, the completion callback verifies.
 *   C2  the same shape with the timer handler as the
 *       posting producer.
 *   D   the heap-backed create calls work once a heap
 *       region exists, and the heap stays sound.
 *
 * Prints WQ-OK and returns 0 when every observation holds;
 * otherwise prints WQ-FAIL <code> and returns the code.
 */
#include "tinycplat.h"
#include "tinycplat-wq.h"
#include "tinycplat-heap.h"

static int fail(int code)
{
    tinycplat_puts("WQ-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

/* ---------------------------------------------------------------- */
/* shared entry shape                                                  */

struct ent {
    uint32_t seq;
    uint32_t tag;
    uint64_t mix;
};

static uint64_t ent_mix(uint32_t seq, uint32_t tag)
{
    return ((uint64_t)seq * 0x9E3779B97F4A7C15ull) ^
           (uint64_t)(tag * 0x85EBCA6Bu);
}

static void ent_fill(struct ent *e, uint32_t seq, uint32_t tag)
{
    e->seq = seq;
    e->tag = tag;
    e->mix = ent_mix(seq, tag);
}

static int ent_ok(const struct ent *e)
{
    return e->mix == ent_mix(e->seq, e->tag);
}

/* ---------------------------------------------------------------- */
/* tick producer (modes switched by the phases)                        */

#define TICK_IDLE 0
#define TICK_RING 1     /* push struct ent into tick_ring (SPSC) */
#define TICK_WORK 2     /* post work items into tick_wq          */
#define TICK_MRING 3    /* push struct ent into tick_ring (MPSC) */

static volatile int tick_mode;
static struct tinycplat_ring *tick_ring;
static struct tinycplat_workq *tick_wq;
static volatile unsigned long produced;  /* TICK_RING/MRING attempts */
static volatile unsigned long post_seq;  /* TICK_WORK attempts       */

static void svc2_fn(void *arg);         /* defined with phase C2 */

static int on_tick(int irq, struct tinycplat_regs *frame, void *ctx)
{
    struct ent e;
    (void)irq; (void)frame; (void)ctx;
    if (tick_mode == TICK_RING || tick_mode == TICK_MRING) {
        if (tick_ring) {
            unsigned long s = ++produced;
            ent_fill(&e, (uint32_t)s, 0x71C0u);
            tinycplat_ring_push(tick_ring, &e);
        }
    } else if (tick_mode == TICK_WORK) {
        if (tick_wq) {
            unsigned long s = ++post_seq;
            tinycplat_workq_post(tick_wq, svc2_fn,
                                 (void *)(uintptr_t)s);
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- */
/* phase B: serial capture                                             */

#if defined(__x86_64__)
# define SER_IRQ 4
#elif defined(__aarch64__)
# define SER_IRQ 33
#elif defined(__riscv) && __riscv_xlen == 64
# define SER_IRQ 10
#endif

static struct tinycplat_ring byte_ring;
static unsigned char byte_store[64 * 4];
static volatile unsigned long ser_calls;

static int on_serial(int irq, struct tinycplat_regs *frame, void *ctx)
{
    uint32_t b;
    (void)irq; (void)frame; (void)ctx;
    ser_calls++;
#if defined(__aarch64__)
    while (!(tinycplat_serial_reg_read(0x18) & 0x10)) {  /* FR: !RXFE */
        b = tinycplat_serial_reg_read(0x00) & 0xFF;      /* DR */
        tinycplat_ring_push(&byte_ring, &b);
    }
#else
    while (tinycplat_serial_reg_read(5) & 1) {           /* LSR: DR */
        b = tinycplat_serial_reg_read(0);                /* RBR */
        tinycplat_ring_push(&byte_ring, &b);
    }
#endif
    return 0;
}

static void serial_capture_on(void)
{
#if defined(__aarch64__)
    tinycplat_serial_reg_write(0x38, 0x10);   /* IMSC: RXIM      */
    tinycplat_serial_reg_write(0x30, 0x301);  /* CR: on, TX, RX  */
#else
    tinycplat_serial_reg_write(1, 0x01);      /* IER: RX int     */
    tinycplat_serial_reg_write(4, 0x1B);      /* MCR: OUT2+loop  */
    /* FCR: FIFOs on and cleared, RX trigger 1 byte.  The
     * console setup leaves the trigger at 14 bytes; with a
     * higher trigger the receive interrupt would wait for
     * the UART character timeout instead of the data. */
    tinycplat_serial_reg_write(2, 0x07);
#endif
}

static void serial_capture_off(void)
{
#if defined(__aarch64__)
    tinycplat_serial_reg_write(0x38, 0);      /* IMSC: none      */
    tinycplat_serial_reg_write(0x30, 0x301);  /* CR: on, TX, RX  */
#else
    tinycplat_serial_reg_write(1, 0x00);      /* IER: none       */
    tinycplat_serial_reg_write(4, 0x0B);      /* MCR: no loop    */
    tinycplat_serial_reg_write(2, 0xC7);      /* FCR: console set */
#endif
}

/* ---------------------------------------------------------------- */
/* phase C helpers                                                     */

static char trace_buf[8];
static int trace_len;

static void trace_fn(void *arg)
{
    if (trace_len < 8)
        trace_buf[trace_len++] = (char)(uintptr_t)arg;
}

struct reqslot {
    int idx;
    int result;
    int done;
};

static struct reqslot slots[32];
static struct tinycplat_workq done_wq;
static volatile int completed_count;
static volatile int bad_result;

static void done_fn(void *arg)
{
    struct reqslot *s = (struct reqslot *)arg;
    if (s->result != s->idx * s->idx + 7)
        bad_result = 1;
    s->done = 1;
    completed_count++;
}

static void req_fn(void *arg)
{
    struct reqslot *s = (struct reqslot *)arg;
    s->result = s->idx * s->idx + 7;
    tinycplat_workq_post(&done_wq, done_fn, s);
}

static int stop_completed(void *ctx)
{
    return completed_count >= *(int *)ctx;
}

/* phase C2: the tick posts, svc2 computes, done2 completes */
#define C2_TARGET 50
static volatile unsigned c2_result[512];
static volatile char c2_done[512];
static volatile int c2_completed;
static volatile int c2_bad;
static struct tinycplat_workq c2_done_wq;
static unsigned long c2_spins;

static void done2_fn(void *arg)
{
    unsigned s = (unsigned)(uintptr_t)arg;
    if (s >= 512)
        return;
    if (c2_result[s] != s * s + 7)
        c2_bad = 1;
    c2_done[s] = 1;
    c2_completed++;
}

static void svc2_fn(void *arg)
{
    unsigned s = (unsigned)(uintptr_t)arg;
    if (s >= 512)
        return;
    c2_result[s] = s * s + 7;
    tinycplat_workq_post(&c2_done_wq, done2_fn, arg);
}

static int stop_c2(void *ctx)
{
    (void)ctx;
    if (c2_completed >= C2_TARGET)
        return 1;
    if (++c2_spins > 100000000ul)
        return 1;               /* the caller asserts the count */
    return 0;
}

/* lock hook counters for A2b */
static unsigned long hook_lock_calls, hook_unlock_calls;

static void hook_lock(void *ctx)
{
    (void)ctx;
    hook_lock_calls++;
}

static void hook_unlock(void *ctx)
{
    (void)ctx;
    hook_unlock_calls++;
}

/* ---------------------------------------------------------------- */

int main(void)
{
    struct tinycplat_ring r, mr;
    static unsigned char store_a[64 * 16];
    static unsigned char store_b[16 * 16];
    static unsigned char store_m[32 * 16];
    static struct tinycplat_work wstore[64];
    struct ent e;
    unsigned i;
    unsigned long popped_total;

    tinycplat_console_bringup(0);

    /* ---- A0: create before any heap -------------------------- */
    {
        struct tinycplat_ring tmp;
        struct tinycplat_workq tw;
        if (tinycplat_ring_create(&tmp, 8, 8, TINYCPLAT_WQ_SPSC) !=
            TINYCPLAT_WQ_ENOMEM)
            return fail(10);
        if (tinycplat_workq_create(&tw, 8, TINYCPLAT_WQ_SPSC) !=
            TINYCPLAT_WQ_ENOMEM)
            return fail(10);
    }

    /* ---- A1: SPSC basics ------------------------------------- */
    if (tinycplat_ring_init(&r, store_a, 64, sizeof(struct ent),
                            TINYCPLAT_WQ_SPSC) != 0)
        return fail(20);
    if (tinycplat_ring_init(&r, store_a, 48, sizeof(struct ent),
                            TINYCPLAT_WQ_SPSC) != TINYCPLAT_WQ_EINVAL)
        return fail(20);        /* capacity not a power of two */
    if (tinycplat_ring_init(&r, store_a, 64, sizeof(struct ent),
                            TINYCPLAT_WQ_SPSC) != 0)
        return fail(20);
    if (tinycplat_ring_pop(&r, &e) != TINYCPLAT_WQ_EEMPTY)
        return fail(21);
    for (i = 1; i <= 4; i++) {
        ent_fill(&e, i, 0xA1u);
        if (tinycplat_ring_push(&r, &e) != 0)
            return fail(22);
    }
    if (tinycplat_ring_count(&r) != 4)
        return fail(23);
    for (i = 1; i <= 4; i++) {
        if (tinycplat_ring_pop(&r, &e) != 0)
            return fail(24);
        if (e.seq != i || !ent_ok(&e))
            return fail(24);
    }
    if (r.pushed != 4 || r.popped != 4 || r.dropped != 0)
        return fail(25);

    /* ---- A2: SPSC full = drop + count; wrap keeps order ------ */
    if (tinycplat_ring_init(&r, store_a, 8, sizeof(struct ent),
                            TINYCPLAT_WQ_SPSC) != 0)
        return fail(30);
    for (i = 1; i <= 8; i++) {
        ent_fill(&e, i, 0xA2u);
        if (tinycplat_ring_push(&r, &e) != 0)
            return fail(30);
    }
    ent_fill(&e, 99, 0xA2u);
    if (tinycplat_ring_push(&r, &e) != TINYCPLAT_WQ_EFULL)
        return fail(31);
    if (r.dropped != 1 || r.refused != 0)
        return fail(31);
    for (i = 1; i <= 3; i++) {
        if (tinycplat_ring_pop(&r, &e) != 0 || e.seq != i)
            return fail(32);
    }
    for (i = 9; i <= 11; i++) {         /* wraps the slot mask */
        ent_fill(&e, i, 0xA2u);
        if (tinycplat_ring_push(&r, &e) != 0)
            return fail(33);
    }
    for (i = 4; i <= 11; i++) {
        if (tinycplat_ring_pop(&r, &e) != 0 || e.seq != i ||
            !ent_ok(&e))
            return fail(34);
    }
    if (tinycplat_ring_count(&r) != 0)
        return fail(35);

    /* ---- A2b: MPSC full = refusal; hooks really taken -------- */
    if (tinycplat_ring_init(&mr, store_m, 4, sizeof(struct ent),
                            TINYCPLAT_WQ_MPSC) != 0)
        return fail(36);
    for (i = 1; i <= 4; i++) {
        ent_fill(&e, i, 0xA3u);
        if (tinycplat_ring_push(&mr, &e) != 0)
            return fail(36);
    }
    ent_fill(&e, 99, 0xA3u);
    if (tinycplat_ring_push(&mr, &e) != TINYCPLAT_WQ_EFULL)
        return fail(37);
    if (mr.refused != 1 || mr.dropped != 0)
        return fail(37);
    if (tinycplat_wq_set_lock(hook_lock, 0, 0) != TINYCPLAT_WQ_EINVAL)
        return fail(38);
    hook_lock_calls = hook_unlock_calls = 0;
    if (tinycplat_wq_set_lock(hook_lock, hook_unlock, 0) != 0)
        return fail(38);
    if (tinycplat_ring_pop(&mr, &e) != 0 || e.seq != 1)
        return fail(39);
    ent_fill(&e, 5, 0xA3u);
    if (tinycplat_ring_push(&mr, &e) != 0)
        return fail(39);
    if (hook_lock_calls == 0 || hook_lock_calls != hook_unlock_calls)
        return fail(39);
    tinycplat_wq_set_lock(0, 0, 0);
    while (tinycplat_ring_pop(&mr, &e) == 0)
        ;

    /* ---- bring up the 1000 Hz tick ---------------------------- */
    {
        struct tinycplat_irq_options opts;
        opts.timer_hz = 1000;
        opts.controller = 0;
        opts.enable_on_finish = 1;
        opts.tick_fn = on_tick;
        opts.tick_ctx = 0;
        if (tinycplat_irq_bringup(&opts))
            return fail(40);
    }

    /* ---- A3: timer produces, consumer verifies + reconciles -- */
    if (tinycplat_ring_init(&r, store_a, 64, sizeof(struct ent),
                            TINYCPLAT_WQ_SPSC) != 0)
        return fail(50);
    produced = 0;
    popped_total = 0;
    {
        uint32_t last = 0;
        unsigned long guard = 0;
        tick_ring = &r;
        tick_mode = TICK_RING;
        while (popped_total < 300) {
            if (tinycplat_ring_pop(&r, &e) == 0) {
                if (e.seq <= last || !ent_ok(&e))
                    return fail(51);
                last = e.seq;
                popped_total++;
            } else {
                tinycplat_cpu_relax();
                if (++guard > 500000000ul)
                    return fail(52);
            }
        }
        tick_mode = TICK_IDLE;
        tick_ring = 0;
        tinycplat_cpu_relax();
        while (tinycplat_ring_pop(&r, &e) == 0) {
            if (e.seq <= last || !ent_ok(&e))
                return fail(53);
            last = e.seq;
            popped_total++;
        }
        if (produced != popped_total + r.dropped)
            return fail(54);
        if (r.pushed != popped_total || r.popped != popped_total)
            return fail(55);
    }

    /* ---- A4: long process-context work loses no interrupts --- */
    if (tinycplat_ring_init(&r, store_b, 16, sizeof(struct ent),
                            TINYCPLAT_WQ_SPSC) != 0)
        return fail(60);
    produced = 0;
    popped_total = 0;
    tick_ring = &r;
    tick_mode = TICK_RING;
    {
        volatile unsigned long burn;
        unsigned long p0, p1;
        /* let the producer get going, then burn without popping */
        for (burn = 0; burn < 200000ul; burn++)
            ;
        p0 = produced;
        for (burn = 0; burn < 5000000ul; burn++)
            ;
        p1 = produced;
        if (p1 - p0 < 10)
            return fail(61);    /* ticks stopped during the burn */
        tick_mode = TICK_IDLE;
        tick_ring = 0;
        tinycplat_cpu_relax();
        {
            uint32_t last = 0;
            while (tinycplat_ring_pop(&r, &e) == 0) {
                if (e.seq <= last || !ent_ok(&e))
                    return fail(62);
                last = e.seq;
                popped_total++;
            }
        }
        if (r.dropped == 0)
            return fail(63);    /* a 16-ring at 1000 Hz must drop */
        if (produced != popped_total + r.dropped)
            return fail(64);
    }

    /* ---- A5: MPSC, IRQ producer + main producer --------------- */
    if (tinycplat_ring_init(&mr, store_m, 32, sizeof(struct ent),
                            TINYCPLAT_WQ_MPSC) != 0)
        return fail(65);
    produced = 0;
    popped_total = 0;
    tick_ring = &mr;
    tick_mode = TICK_MRING;
    for (i = 1; i <= 200; i++) {
        ent_fill(&e, i, 0xA5u);
        tinycplat_ring_push(&mr, &e);   /* refusal is fine here */
        tinycplat_cpu_relax();
    }
    tick_mode = TICK_IDLE;
    tick_ring = 0;
    tinycplat_cpu_relax();
    while (tinycplat_ring_pop(&mr, &e) == 0) {
        if (!ent_ok(&e))
            return fail(66);    /* a torn entry crossed the CS */
        popped_total++;
    }
    if (mr.pushed != popped_total)
        return fail(67);
    if (mr.pushed + mr.refused != produced + 200)
        return fail(68);
    if (mr.dropped != 0)
        return fail(69);

    /* ---- B: serial capture in the callback -------------------- */
    if (tinycplat_ring_init(&byte_ring, byte_store, 64, 4,
                            TINYCPLAT_WQ_SPSC) != 0)
        return fail(70);
    ser_calls = 0;
    if (tinycplat_irq_register(SER_IRQ, on_serial, 0) != 0)
        return fail(70);
    serial_capture_on();
    tinycplat_irq_line_enable(SER_IRQ, 1);
    {
        static const char msg[] = "WQCAPTURE-0123456789-abcdef";
        const unsigned total = (unsigned)sizeof(msg) - 1;
        unsigned sent = 0, got = 0;
        unsigned long stall = 0;
        uint32_t b;
#if defined(__aarch64__)
        /* This environment's PL011 model does not loop the
         * transmitter back into the receiver, so the frame
         * arrives from the test harness instead: ">" says the
         * receiver is armed, and the bytes then come in
         * through the real receive FIFO and its interrupt --
         * the same capture path the loopback exercises on the
         * other architectures. */
        tinycplat_serial_putc('>');
        sent = total;
#endif
        while (got < total) {
            if (sent < total && got == sent) {
                /* the previous batch is fully consumed, so
                 * the device FIFO is empty: send the next */
                unsigned batch = total - sent;
                unsigned k;
                if (batch > 8)
                    batch = 8;
                for (k = 0; k < batch; k++)
                    tinycplat_serial_putc(msg[sent + k]);
                sent += batch;
                stall = 0;
                continue;
            }
            if (tinycplat_ring_pop(&byte_ring, &b) == 0) {
                if (b != (unsigned char)msg[got])
                    return fail(71);
                got++;
                stall = 0;
            } else {
                tinycplat_cpu_relax();
                if (++stall > 500000000ul)
                    return fail(72);
            }
        }
        if (got != total)
            return fail(73);
    }
    serial_capture_off();
    tinycplat_irq_line_enable(SER_IRQ, 0);
    tinycplat_irq_unregister(SER_IRQ);
    if (ser_calls == 0)
        return fail(74);        /* the interrupt never fired */
    if (byte_ring.dropped != 0)
        return fail(75);

    /* ---- C1: the loop drains strict-priority-first ------------ */
    {
        static struct tinycplat_work hi_store[8], lo_store[8];
        struct tinycplat_workq hi, lo;
        struct tinycplat_wq_loop loop;
        trace_len = 0;
        if (tinycplat_workq_init(&hi, hi_store, 8, TINYCPLAT_WQ_SPSC) != 0 ||
            tinycplat_workq_init(&lo, lo_store, 8, TINYCPLAT_WQ_SPSC) != 0)
            return fail(80);
        tinycplat_wq_loop_init(&loop);
        if (tinycplat_wq_loop_add(&loop, &lo, 1) != 0 ||
            tinycplat_wq_loop_add(&loop, &hi, 0) != 0)
            return fail(80);
        if (tinycplat_workq_post(&lo, trace_fn, (void *)(uintptr_t)'L') != 0)
            return fail(81);
        if (tinycplat_workq_post(&hi, trace_fn, (void *)(uintptr_t)'H') != 0)
            return fail(81);
        if (tinycplat_wq_loop_poll(&loop) != 2)
            return fail(82);
        if (trace_len != 2 || trace_buf[0] != 'H' || trace_buf[1] != 'L')
            return fail(83);
    }

    /* ---- C1b: channel shape, direct posts ---------------------- */
    {
        static struct tinycplat_work req_store[64], done_store[64];
        struct tinycplat_workq req_wq;
        struct tinycplat_wq_loop loop;
        int target = 32;
        completed_count = 0;
        bad_result = 0;
        if (tinycplat_workq_init(&req_wq, req_store, 64,
                                 TINYCPLAT_WQ_MPSC) != 0 ||
            tinycplat_workq_init(&done_wq, done_store, 64,
                                 TINYCPLAT_WQ_SPSC) != 0)
            return fail(90);
        tinycplat_wq_loop_init(&loop);
        tinycplat_wq_loop_add(&loop, &req_wq, 0);
        tinycplat_wq_loop_add(&loop, &done_wq, 1);
        for (i = 0; i < 32; i++) {
            slots[i].idx = (int)i;
            slots[i].result = 0;
            slots[i].done = 0;
            if (tinycplat_workq_post(&req_wq, req_fn, &slots[i]) != 0)
                return fail(91);
        }
        if (tinycplat_wq_loop_run(&loop, stop_completed, &target) != 0)
            return fail(92);
        if (completed_count != 32 || bad_result)
            return fail(93);
        for (i = 0; i < 32; i++)
            if (!slots[i].done)
                return fail(94);
    }

    /* ---- C2: channel shape, the tick posts ---------------------- */
    {
        static struct tinycplat_work req_store[64], done_store[64];
        struct tinycplat_workq req_wq;
        struct tinycplat_wq_loop loop;
        if (tinycplat_workq_init(&req_wq, req_store, 64,
                                 TINYCPLAT_WQ_SPSC) != 0 ||
            tinycplat_workq_init(&c2_done_wq, done_store, 64,
                                 TINYCPLAT_WQ_SPSC) != 0)
            return fail(100);
        tinycplat_wq_loop_init(&loop);
        tinycplat_wq_loop_add(&loop, &req_wq, 0);
        tinycplat_wq_loop_add(&loop, &c2_done_wq, 1);
        post_seq = 0;
        c2_completed = 0;
        c2_bad = 0;
        c2_spins = 0;
        tick_wq = &req_wq;
        tick_mode = TICK_WORK;
        if (tinycplat_wq_loop_run(&loop, stop_c2, 0) != 0)
            return fail(101);
        tick_mode = TICK_IDLE;
        tick_wq = 0;
        if (c2_completed < C2_TARGET || c2_bad)
            return fail(102);
    }
    tinycplat_timer_stop();

    /* ---- D: heap-backed create ---------------------------------- */
    {
        struct tinycplat_ring cr;
        struct tinycplat_workq cw;
        struct ent ce;
#if defined(__x86_64__)
        const uintptr_t base = 0x400000;
        const size_t size = 0x400000;
#elif defined(__aarch64__)
        const uintptr_t base = 0x42000000;
        const size_t size = 0x2000000;
#elif defined(__riscv) && __riscv_xlen == 64
        const uintptr_t base = 0x82000000;
        const size_t size = 0x2000000;
#endif
        if (tinycplat_heap_add_region((void *)base, size) != 0)
            return fail(110);
        if (tinycplat_ring_create(&cr, 32, sizeof(struct ent),
                                  TINYCPLAT_WQ_MPSC) != 0)
            return fail(111);
        ent_fill(&ce, 7, 0xD0u);
        if (tinycplat_ring_push(&cr, &ce) != 0)
            return fail(112);
        if (tinycplat_ring_pop(&cr, &e) != 0 || e.seq != 7 ||
            !ent_ok(&e))
            return fail(112);
        tinycplat_ring_destroy(&cr);
        if (tinycplat_workq_create(&cw, 16, TINYCPLAT_WQ_SPSC) != 0)
            return fail(113);
        trace_len = 0;
        if (tinycplat_workq_post(&cw, trace_fn,
                                 (void *)(uintptr_t)'D') != 0)
            return fail(114);
        if (tinycplat_workq_run_one(&cw) != 1 || trace_len != 1 ||
            trace_buf[0] != 'D')
            return fail(114);
        tinycplat_workq_destroy(&cw);
        if (tinycplat_heap_check() != 0)
            return fail(115);
    }
    (void)wstore;

    tinycplat_puts("WQ-OK\n");
    return 0;
}
