/* tinycplat-ev.h - event objects (wait/set), cooperative flows and
 * the per-CPU scheduler for the freestanding tinyc platform library
 * (tinycplat.h).  Everything here is freestanding C: the caller links
 * tinycplat-ev.o, the per-architecture tinycplat-ev-<arch>.o and its
 * context-switch assembly; no heap and no libc are required.
 *
 * The problem this surface removes from caller code: the blocking /
 * wake-up machinery of a bare-metal program - the architecture halt
 * instruction (x86 HLT, arm/riscv WFI), the inter-processor doorbell
 * (LAPIC IPI / GIC SGI / CLINT MSIP) and the check-then-sleep race
 * between them (an event landing after the state check and before
 * the halt must not be lost).  Composing those three by hand at every
 * wait site is where flat programs deadlock.  Callers here see an
 * event object with two verbs - wait and set - and a flow scheduler
 * that decides what runs while a flow waits.
 *
 * FLOWS.  A flow is a cooperative execution stream with its own
 * stack.  Each CPU runs one scheduler (tinycplat_sched) and any
 * number of flows.  A flow keeps the CPU until it switches out
 * voluntarily: it returns (done), calls tinycplat_flow_yield(), or
 * blocks in tinycplat_ev_wait().  There is no preemption of ordinary
 * code; preemption exists only where the caller arms it (the vCPU
 * run budget below).  wait() blocks the CALLING FLOW, not the CPU:
 * while one flow waits, the scheduler runs the CPU's other ready
 * flows, and only when no flow on the CPU is ready does the CPU
 * itself halt.  A program with a single flow per CPU degenerates to
 * the plain shape: wait() is halt-the-CPU until set() or the timeout.
 *
 * EVENTS.  An event object (struct tinycplat_ev, caller-held storage)
 * is a latch, not a pulse: set() before wait() is never lost.  The
 * clear mode is chosen at init and fixes the multi-waiter rule:
 *
 *   TINYCPLAT_EV_MANUAL - the latch stays set until
 *   tinycplat_ev_clear().  set() wakes EVERY flow waiting on the
 *   object; wait() does not consume the latch, so any number of
 *   flows may pass on one set().  Use for state ("the verdict is
 *   ready", "shutdown requested").
 *
 *   TINYCPLAT_EV_AUTO - each set() posts one credit and wakes AT
 *   MOST ONE waiter; wait() consumes one credit (a stored credit
 *   when nobody waits, the wake itself when somebody does).  Use
 *   for work hand-off, where one posting is one unit of work and
 *   waking everyone would only re-block all but one of them.
 *
 * set() is callable from any context, interrupt handlers included:
 * it is bounded and never blocks.  Inside a handler it only marks
 * state and rings doorbells; the switch to a woken flow is realized
 * by the target CPU's scheduler in normal flow, never inside the
 * handler.  wait() is the opposite: normal flow only.  The library
 * tells the contexts apart by the interrupt mask - IRQ handlers on
 * this platform run with interrupts masked (tinycplat.h F1) - so
 * wait() entered with interrupts masked is refused with
 * TINYCPLAT_EV_ECTX, which also covers a normal flow that masked
 * interrupts itself: such a flow could not be woken by the doorbell
 * either, so sleeping there is the same bug.  Unmask first.
 *
 * TIMEOUTS.  wait() takes a timeout in milliseconds;
 * TINYCPLAT_EV_FOREVER is the explicit infinite wait.  A finite
 * timeout needs the platform timer armed (tinycplat_timer_arm());
 * without it wait() returns TINYCPLAT_EV_EINVAL rather than guessing
 * a duration - timeouts are measured by the timer interrupt, never
 * by counting loop iterations.  Deadlines are observed at scheduling
 * points: when the scheduler next runs on the waiting flow's CPU, or
 * when the CPU wakes from its halt.  A flow that never yields delays
 * every deadline on its CPU by the same amount; that is the price
 * of cooperation and it is stated here rather than hidden.
 *
 * CROSS-CPU.  A flow waits on the CPU it runs on; set() may come
 * from any CPU or context.  When a waiter lives on another CPU,
 * set() rings that CPU's doorbell interrupt after marking the flow
 * ready, so a halted target CPU wakes, takes the doorbell handler
 * (which only counts it) and lets its scheduler pick the flow up.
 * Same-CPU wakes need no doorbell: the marking is seen at the next
 * scheduling point, or the very interrupt that called set() is what
 * wakes the halted CPU.
 *
 * THE RACE, INSIDE.  The check-and-sleep race lives in exactly one
 * place, the scheduler's idle step (and the scheduler-less wait
 * loop): state is rechecked with interrupts masked, immediately
 * before the architecture sleep step (an enable-and-halt pair on
 * x86, a masked WFI on arm/riscv, where a pending interrupt wakes
 * the CPU even while delivery is masked).  Any interrupt landing
 * between the check and the sleep therefore still wakes the CPU,
 * and the loop rechecks after it.  Callers never write this idiom.
 *
 * VCPU BUDGETS.  A flow that runs a virtual CPU through
 * tinycvirt's run call holds its flow for as long as the guest runs,
 * which would starve the CPU's other flows.  The budget mechanism
 * lives in tinycvirt.h: every vCPU carries a run budget - a time
 * value whose default is TINYCVIRT_BUDGET_DEFAULT_MS (20 ms),
 * carried in the run options struct and overridable per vCPU
 * (per flow) - and run() returns TINYCVIRT_RUN_YIELDED when the
 * budget expires, evaluated at guest-exit points against the
 * CPU's own timer.  The flow's caller requeues the vCPU flow
 * (yield and re-enter run()); the scheduler then guarantees the
 * other flows their turns between guest slices.
 *
 * LAYERS, as everywhere in this library.  Layer 1 is the complete
 * primitive set: event objects with caller-held storage, flows on
 * caller-supplied stacks (tinycplat_flow_init), and the scheduler
 * primitives (tinycplat_sched_init / tinycplat_sched_step /
 * tinycplat_flow_yield) a caller can drive from its own main loop.
 * Layer 2 is convenience over the same state: flows on
 * library-allocated stacks (tinycplat_flow_create) and a ready-made
 * scheduling loop (tinycplat_sched_run).  Layer 2 is built only
 * from layer-1 calls and holds no state layer 1 cannot see; the two
 * mix freely on one scheduler.
 *
 * RELATION TO THE WORK QUEUE (tinycplat-wq.h).  The two surfaces are
 * complementary: the queue moves ITEMS between an interrupt context
 * and one consumer flow; events move SIGNALS between any contexts,
 * and the scheduler here is what lets more than one flow consume.
 * The queue's event loop still idles by relax-and-recheck; adopting
 * this scheduler's idle step for it is a recorded follow-up, not
 * part of this surface.
 *
 * Errors are negative: 0 is success (for wait: the event fired).
 */
#ifndef TINYCPLAT_EV_H
#define TINYCPLAT_EV_H

#include "tinycplat.h"

#define TINYCPLAT_EV_OK        0
#define TINYCPLAT_EV_ETIMEDOUT (-2)  /* wait: the timeout elapsed */
#define TINYCPLAT_EV_ECTX      (-3)  /* wait: interrupt context / masked */
#define TINYCPLAT_EV_EINVAL    (-22) /* bad argument or unarmed timer */
#define TINYCPLAT_EV_ENOSPC    (-28) /* layer-2 flow pool exhausted */
#define TINYCPLAT_EV_ESTATE    (-114)/* call not valid in this state */

#define TINYCPLAT_EV_MANUAL 0   /* latch until clear(); set wakes all */
#define TINYCPLAT_EV_AUTO   1   /* one credit per set; wakes at most one */

#define TINYCPLAT_EV_FOREVER 0xFFFFFFFFu  /* wait: no timeout */

/* Per-architecture doorbell interrupt number (read-only fact for
 * callers that want to observe it; the library installs its own
 * handler for it - see tinycplat_ev_bell_enable()). */
#if defined(__x86_64__)
#define TINYCPLAT_EV_BELL_IRQ 241        /* LAPIC IPI vector */
#elif defined(__aarch64__)
#define TINYCPLAT_EV_BELL_IRQ 1          /* GIC SGI 1 */
#elif defined(__riscv) && __riscv_xlen == 64
#define TINYCPLAT_EV_BELL_IRQ TINYCPLAT_IRQ_MSOFTWARE
#endif

struct tinycplat_flow;
struct tinycplat_ev;

/* ---------------- event objects (layer 1) ---------------- */

struct tinycplat_ev {
    volatile unsigned lock;      /* glue spinlock; do not touch */
    int mode;                    /* TINYCPLAT_EV_MANUAL / _AUTO */
    unsigned state;              /* MANUAL: latch; AUTO: credit count */
    struct tinycplat_flow *waiters;  /* flows blocked on this event */
    unsigned long waiter_cpus;   /* bitmask of CPUs holding waiters */
};

/* Initialize an event object in caller storage.  mode is
 * TINYCPLAT_EV_MANUAL or TINYCPLAT_EV_AUTO (see the header notes).
 * The object starts cleared, with no waiters. */
void tinycplat_ev_init(struct tinycplat_ev *ev, int mode);

/* Post the event.  Any context, interrupt handlers included;
 * bounded, never blocks.  MANUAL: sets the latch and wakes every
 * waiter.  AUTO: posts one credit and wakes at most one waiter.
 * Waiters on other CPUs are doorbelled.  A post with no waiters is
 * latched (MANUAL) or stored as credit (AUTO) for the next wait. */
void tinycplat_ev_set(struct tinycplat_ev *ev);

/* Block the calling flow until the event fires or the timeout
 * elapses.  Returns TINYCPLAT_EV_OK when the event fired (AUTO: one
 * credit consumed; MANUAL: latch observed, not consumed),
 * TINYCPLAT_EV_ETIMEDOUT on timeout, TINYCPLAT_EV_ECTX when entered
 * with interrupts masked (interrupt handlers included),
 * TINYCPLAT_EV_EINVAL for a finite timeout with no timer armed.
 * timeout_ms == 0 polls once without sleeping (AUTO: consumes a
 * stored credit if one exists; a would-block poll returns
 * TINYCPLAT_EV_ETIMEDOUT).  Normal flow only. */
int tinycplat_ev_wait(struct tinycplat_ev *ev, unsigned timeout_ms);

/* Observe the event without blocking and without consuming:
 * nonzero when a wait() would return at once (MANUAL: latch set;
 * AUTO: a credit is stored).  Any context. */
int tinycplat_ev_poll(struct tinycplat_ev *ev);

/* Reset a MANUAL event's latch.  Flows already woken stay woken;
 * flows still waiting stay waiting.  Any context.  (On an AUTO
 * event this discards stored credits; it cannot un-wake a flow.) */
void tinycplat_ev_clear(struct tinycplat_ev *ev);

/* ---------------- flows (layer 1) ---------------- */

typedef void (*tinycplat_flow_fn)(void *arg);

#define TINYCPLAT_FLOW_READY   0
#define TINYCPLAT_FLOW_RUNNING 1
#define TINYCPLAT_FLOW_WAITING 2
#define TINYCPLAT_FLOW_DONE    3

struct tinycplat_flow {
    /* Saved machine context (glue-private; do not touch).  sp is the
     * saved stack pointer; the remaining saved registers live on the
     * flow's own stack below it.  fp holds the floating-point
     * callee-saved registers on architectures that have them. */
    unsigned long sp;
    unsigned long fp[16];
    int state;                   /* TINYCPLAT_FLOW_* */
    struct tinycplat_sched *sched;   /* owning scheduler */
    struct tinycplat_flow *rq_next;  /* ready-queue link (glue) */
    struct tinycplat_flow *all_next; /* scheduler's flow list (glue) */
    struct tinycplat_flow *wait_next;/* event waiter link (glue) */
    struct tinycplat_ev *waiting_on; /* event while WAITING (glue) */
    unsigned long deadline;      /* tick deadline while WAITING, 0=none */
    int wait_result;             /* resolved wait outcome (glue) */
    tinycplat_flow_fn fn;
    void *arg;
    void *stack_base;            /* caller stack base (for accounting) */
    unsigned long stack_size;
    int stack_owned;             /* 1 when allocated by flow_create */
    unsigned long switches;      /* times this flow was switched in */
};

/* The scheduler of one CPU.  One per CPU that runs flows; the flow
 * that calls tinycplat_sched_init becomes the scheduler's main flow
 * (it is adopted, not created: its stack is the boot stack). */
struct tinycplat_sched {
    struct tinycplat_flow main;  /* the adopting flow */
    struct tinycplat_flow *rq_head, *rq_tail;
    struct tinycplat_flow *all_head;  /* live worker flows */
    int cpu;                     /* this scheduler's CPU index */
    int in_loop;                 /* a pump loop is active on main */
    volatile unsigned lock;      /* ready-queue lock; do not touch */
    unsigned long idle_rounds;   /* idle steps taken (accounting) */
    unsigned long switches;      /* context switches run (accounting) */
};

/* Adopt the calling flow as the main flow of a new scheduler for
 * this CPU and return it.  Call once per CPU, from that CPU's boot
 * flow, before creating flows there.  Also enables this CPU's
 * doorbell reception. */
struct tinycplat_sched *tinycplat_sched_init(struct tinycplat_sched *s);

/* The scheduler of the calling CPU, or NULL when none was set up.
 * Any context (reading it is how set() finds a waiter's home). */
struct tinycplat_sched *tinycplat_sched_current(void);

/* The flow currently running on this CPU (the main flow when no
 * worker runs), or NULL outside any scheduler.  Normal flow only. */
struct tinycplat_flow *tinycplat_flow_current(void);

/* Prepare f (caller-held storage) as a worker flow of sched running
 * fn(arg) on the caller-supplied stack [stack_base, stack_base +
 * stack_size).  The flow starts READY.  The stack must outlive the
 * flow; 16-byte alignment of the top is arranged by the glue.
 * Returns 0 or TINYCPLAT_EV_EINVAL.  Layer 1: pair with
 * tinycplat_sched_step / tinycplat_sched_run to drive it. */
int tinycplat_flow_init(struct tinycplat_flow *f,
                        struct tinycplat_sched *sched,
                        tinycplat_flow_fn fn, void *arg,
                        void *stack_base, unsigned long stack_size);

/* Give up the CPU to the scheduler, which runs the next ready flow;
 * the calling flow resumes here when it is scheduled again.
 * Worker flows only; on the main flow this returns at once. */
void tinycplat_flow_yield(void);

/* Run one scheduling step on sched (call from its main flow):
 * expire any due wait deadlines, then run the next ready worker
 * until it yields, waits or returns.  Returns 1 when a worker ran,
 * 0 when no worker was ready.  This is the primitive layer-2's loop
 * and wait()'s own pumping are built from. */
int tinycplat_sched_step(struct tinycplat_sched *sched);

/* ---------------- convenience (layer 2) ---------------- */

/* Create a worker flow on a library-allocated stack of stack_size
 * bytes (0 selects the default, 64 KiB) and add it to sched.
 * Returns the flow (storage owned by the library pool; release with
 * tinycplat_flow_destroy once it is DONE) or NULL with the reason in
 * the accounting counters (pool exhausted). */
struct tinycplat_flow *tinycplat_flow_create(struct tinycplat_sched *sched,
                                             tinycplat_flow_fn fn, void *arg,
                                             unsigned long stack_size);

/* Release a flow created by tinycplat_flow_create.  The flow must
 * be DONE (it returned).  Returns 0 or TINYCPLAT_EV_ESTATE. */
int tinycplat_flow_destroy(struct tinycplat_flow *f);

/* Drive sched from its main flow: run workers until stop(ctx)
 * returns nonzero, or until every worker is DONE when stop is NULL.
 * While nothing is ready the CPU idles in the library's halt step
 * (see THE RACE, INSIDE above).  Returns 0. */
int tinycplat_sched_run(struct tinycplat_sched *sched,
                        int (*stop)(void *ctx), void *ctx);

/* ---------------- shared accounting ---------------- */

/* Library-wide counters, in the style of tinycplat_wq_state: read
 * them for evidence and debugging; the glue owns the storage.
 * doorbells_sent counts doorbell interrupts requested by set();
 * doorbells_taken counts them handled; wakes counts flows moved
 * from WAITING to ready by set() (timeouts are not wakes). */
struct tinycplat_ev_state {
    volatile unsigned long sets;
    volatile unsigned long wakes;
    volatile unsigned long timeouts;
    volatile unsigned long doorbells_sent;
    volatile unsigned long doorbells_taken;
    volatile unsigned long switches;
};

extern struct tinycplat_ev_state tinycplat_ev_state;

/* Index of the calling CPU (0-based, dense in the order the
 * architecture numbers its CPUs: x86 LAPIC id order as booted,
 * arm MPIDR affinity 0, riscv hart id).  Used by the glue and by
 * callers that keep per-CPU state; the same numbering the doorbell
 * targets. */
int tinycplat_ev_cpu_index(void);

/* Enable doorbell reception on the calling CPU (interrupt
 * controller side).  tinycplat_sched_init calls it; a CPU that
 * waits without a scheduler (bare waits) needs it too.  Idempotent.
 * Returns 0. */
int tinycplat_ev_bell_enable(void);

#endif /* TINYCPLAT_EV_H */
