/* tinycplat-wq.h - queue surface of the platform library for
 * cpu-only (flat) targets: fixed-size entry rings whose push
 * side is safe to call from an interrupt handler, a work queue
 * built on them, and the drain side that runs the posted work
 * later, in process context.
 *
 * What this surface is - and is not.  It provides INTERFACES,
 * not a structure: a handler may enqueue an entry here and let
 * a later context process it, or it may do its work inline and
 * never touch a queue; that choice is the program's policy and
 * the library neither requires nor assumes either.  The event
 * loop at the bottom is a layer-2 convenience for programs
 * that want one; the rings and the drain calls are the
 * mechanism, and they are complete without it.
 *
 * Layering, as everywhere in the platform library:
 *
 *   Layer 1 is the rings themselves (caller-provided storage,
 *   one operation per call, all state in the public queue
 *   object) and the work queue's post / run-one / drain calls.
 *
 *   Layer 2 is the heap-backed create calls and the priority
 *   event loop, built on layer 1 only, sharing the same public
 *   objects - no shadow state.
 *
 * ---------------------------------------------------------------
 * Mechanism facts.  These are statements about how the machine
 * and this library behave, not rules imposed on the program;
 * they are collected here because the shape of this surface
 * follows from them.
 *
 * F1 (handler context).  A handler entered through the
 * platform glue runs on the interrupted core with maskable
 * interrupts masked, and the glue does not re-enable them
 * inside the handler.  An event that is signalled by another
 * interrupt is therefore delivered only after the running
 * handler returns.
 *
 * F2 (device state lifetime).  Device FIFO contents, status
 * registers and descriptor contents an interrupt reports are
 * guaranteed at the moment of the interrupt; a later event
 * may consume or overwrite them.  Anything later processing
 * needs from such a source has to be read while the handler
 * still runs - which is possible because the callback
 * parameter surface (tinycplat.h) carries the interrupt
 * number, the full register frame and the caller's context
 * pointer, and because the layer-1 device reads (MMIO, port
 * IO, serial registers, counter reads) and the push calls
 * below are all plain bounded operations a handler can call.
 * The copy itself - into the caller's own storage, in
 * whatever shape the caller chooses - is the caller's code;
 * the platform copies nothing on the caller's behalf.
 *
 * F3 (service completion shape).  A request posted to the
 * service Linux completes through a separate interrupt, and
 * its latency is set by the service process's own
 * scheduling, so it has no bound.  Together with F1 this
 * means a handler that waits for such a completion waits for
 * an interrupt that cannot be delivered until the handler
 * returns: the wait does not end.  Posting the request -
 * filling a descriptor and pushing it, with the doorbell
 * register write - is a bounded sequence and is callable in a
 * handler; initiating the call itself belongs to the context
 * that can afford the wait.
 *
 * F4 (push cost).  tinycplat_ring_push() and
 * tinycplat_workq_post() are O(1) with a fixed instruction
 * bound: they copy one fixed-size entry, update two indices
 * and return.  They allocate nothing and never wait.  A full
 * queue is reported, never waited on; what "full" does is
 * fixed per queue mode (see the modes below).
 *
 * F5 (one core).  A queue's producer and consumer are
 * mechanisms of one core - the core that takes the interrupt.
 * The indices are plain volatile words and the MPSC critical
 * section masks interrupts on the local core; that is the
 * whole synchronisation, and it is sufficient exactly
 * because both sides run on that core.  Crossing cores needs
 * synchronisation of the caller's own, installed through
 * tinycplat_wq_set_lock() - the same posture the heap face
 * takes.
 *
 * ---------------------------------------------------------------
 * Practice notes.  Unlike the facts above, these are
 * recommendations, recorded because they are the common
 * experience behind this surface's existence.  Nothing in the
 * library enforces them.
 *
 * P1.  Work that takes long is usually better enqueued and
 * processed later than done inside a handler: while a handler
 * runs, F1 applies to every other interrupt source on the
 * core.  How long is too long is the program's call.
 *
 * P2.  The split that tends to work is: in the handler, only
 * what F2 makes perishable plus the push; everything else at
 * drain time.  Programs with short handlers often do the
 * whole job inline instead, and that is equally supported.
 */
#ifndef TINYCPLAT_WQ_H
#define TINYCPLAT_WQ_H

#include <stddef.h>
#include <stdint.h>

#include "tinycplat.h"

/* Named negative results of this surface's calls. */
#define TINYCPLAT_WQ_EINVAL (-1) /* bad argument                    */
#define TINYCPLAT_WQ_EFULL  (-2) /* queue full (see mode semantics) */
#define TINYCPLAT_WQ_EEMPTY (-3) /* pop on an empty queue           */
#define TINYCPLAT_WQ_ENOMEM (-4) /* create: the heap has no block   */
#define TINYCPLAT_WQ_ESTATE (-5) /* loop table full / bad loop use  */

/* Queue modes, fixed at init.  The mode fixes the producer
 * shape and, with it, the full-queue behaviour (fact F4):
 *
 *   TINYCPLAT_WQ_SPSC - one producer, one consumer.  The
 *     producer is typically an interrupt handler, which has
 *     no way to react to a refusal, so a push on a full queue
 *     DROPS the entry: push returns TINYCPLAT_WQ_EFULL and
 *     the queue's dropped counter advances.  Nothing is
 *     overwritten; the oldest data survives.
 *
 *   TINYCPLAT_WQ_MPSC - several producers, one consumer.
 *     Producers are serialised by a short critical section
 *     (interrupt save/restore on this core, or the caller's
 *     hooks).  A push on a full queue is REFUSED: push
 *     returns TINYCPLAT_WQ_EFULL and the refused counter
 *     advances; the caller - which by construction has a
 *     context that can react - decides what the refusal
 *     means (retry later, shed load, count and move on).
 *     That return is the backpressure signal; push still
 *     never waits.
 */
#define TINYCPLAT_WQ_SPSC 0
#define TINYCPLAT_WQ_MPSC 1

/* ------------------------------------------------------------------ */
/* Layer 1: the entry ring                                             */
/* ------------------------------------------------------------------ */

/* A ring of fixed-size entries.  All state is in this object;
 * the storage is capacity * entry_size bytes, owned by the
 * caller (init) or by the heap (create, marked in `created`).
 * capacity must be a power of two.  head is written only by
 * the consumer, tail only by producer(s); both are monotonic
 * counters, the slot of index i is i & (capacity - 1). */
struct tinycplat_ring {
    volatile unsigned head;
    volatile unsigned tail;
    unsigned capacity;
    unsigned entry_size;
    int mode;                   /* TINYCPLAT_WQ_SPSC / _MPSC   */
    unsigned char *storage;
    int created;                /* storage came from create()  */
    /* accounting, readable at any time */
    volatile unsigned long pushed;   /* entries accepted        */
    volatile unsigned long popped;   /* entries consumed        */
    volatile unsigned long dropped;  /* SPSC: pushes lost, full */
    volatile unsigned long refused;  /* MPSC: pushes refused    */
};

/* Initialise a ring over caller-provided storage.  Returns 0
 * or TINYCPLAT_WQ_EINVAL (NULL pointers, entry_size 0,
 * capacity not a power of two, unknown mode). */
int tinycplat_ring_init(struct tinycplat_ring *q, void *storage,
                        unsigned capacity, unsigned entry_size,
                        int mode);

/* Initialise a ring over storage allocated from the heap
 * (tinycplat-heap.h).  Setup calls: they allocate, so they
 * belong to program setup in process context - the heap
 * face's own contract applies to them, as it does to any
 * malloc.  Returns 0, TINYCPLAT_WQ_EINVAL or
 * TINYCPLAT_WQ_ENOMEM (no heap region, or no block fits). */
int tinycplat_ring_create(struct tinycplat_ring *q,
                          unsigned capacity, unsigned entry_size,
                          int mode);
void tinycplat_ring_destroy(struct tinycplat_ring *q);

/* Copy one entry into the ring.  Callable from an interrupt
 * handler: bounded, no allocation, never waits (fact F4).
 * Returns 0, or TINYCPLAT_WQ_EFULL with the mode's semantics
 * (drop + dropped counter in SPSC, refusal + refused counter
 * in MPSC). */
int tinycplat_ring_push(struct tinycplat_ring *q, const void *entry);

/* Copy the oldest entry out.  The consumer side; process
 * context.  Returns 0 or TINYCPLAT_WQ_EEMPTY. */
int tinycplat_ring_pop(struct tinycplat_ring *q, void *entry_out);

/* Entries currently queued.  A snapshot; in SPSC mode it is
 * callable anywhere, in MPSC mode it is exact only when no
 * producer is mid-push. */
unsigned tinycplat_ring_count(const struct tinycplat_ring *q);

/* ------------------------------------------------------------------ */
/* Lock hooks for the MPSC critical section                            */
/* ------------------------------------------------------------------ */

struct tinycplat_wq_state {
    /* both NULL = the built-in section (interrupt
     * save/restore on this core) */
    void (*lock_fn)(void *ctx);
    void (*unlock_fn)(void *ctx);
    void *lock_ctx;
};

extern struct tinycplat_wq_state tinycplat_wq_state;
struct tinycplat_wq_state *tinycplat_wq_get_state(void);

/* Replace the MPSC critical section (both hooks, or both
 * NULL to restore the built-in one).  The hooks wrap the
 * whole of an MPSC push and pop; install them before the
 * first concurrent use.  A cross-core spinlock is the
 * intended use (fact F5).  Returns 0 or
 * TINYCPLAT_WQ_EINVAL for a half-installed pair. */
int tinycplat_wq_set_lock(void (*lock_fn)(void *ctx),
                          void (*unlock_fn)(void *ctx), void *ctx);

/* ------------------------------------------------------------------ */
/* Layer 1: the work queue - a ring of callables                       */
/* ------------------------------------------------------------------ */

typedef void (*tinycplat_work_fn)(void *arg);

struct tinycplat_work {
    tinycplat_work_fn fn;
    void *arg;
};

/* A work queue is a ring whose entries are (fn, arg) pairs.
 * Posting is the push side, with the push contract above;
 * running is the drain side, in process context: run_one /
 * drain invoke the posted functions synchronously, in FIFO
 * order, on the caller's stack. */
struct tinycplat_workq {
    struct tinycplat_ring ring;
};

int tinycplat_workq_init(struct tinycplat_workq *w,
                         struct tinycplat_work *storage,
                         unsigned capacity, int mode);
int tinycplat_workq_create(struct tinycplat_workq *w,
                           unsigned capacity, int mode);
void tinycplat_workq_destroy(struct tinycplat_workq *w);

/* Post one work item.  Callable from an interrupt handler,
 * with the ring's push contract (fact F4, mode semantics). */
int tinycplat_workq_post(struct tinycplat_workq *w,
                         tinycplat_work_fn fn, void *arg);

/* Run the oldest queued item, if any.  Returns 1 when an
 * item ran, 0 when the queue was empty. */
int tinycplat_workq_run_one(struct tinycplat_workq *w);

/* Run queued items until the queue is empty or `limit`
 * items ran (limit 0 = no limit).  Returns how many ran.
 * Items posted while draining - including by the items
 * themselves - are ordinary queue content and are reached
 * in FIFO order like any other. */
unsigned tinycplat_workq_drain(struct tinycplat_workq *w,
                               unsigned limit);

/* ------------------------------------------------------------------ */
/* Layer 2 (optional): the priority event loop                         */
/* ------------------------------------------------------------------ */

/* One way to drain several work queues, for programs that
 * want it: the loop holds up to TINYCPLAT_WQ_LOOP_MAX queues
 * with priorities and runs their items strict-priority-first
 * (smaller priority value first; FIFO within one queue).
 * The loop is a convenience only - every queue in it remains
 * fully usable through layer 1 at the same time, and the
 * loop keeps no state the queues do not already have. */
#define TINYCPLAT_WQ_LOOP_MAX 8

struct tinycplat_wq_loop_entry {
    struct tinycplat_workq *wq;
    int priority;
};

struct tinycplat_wq_loop {
    struct tinycplat_wq_loop_entry entries[TINYCPLAT_WQ_LOOP_MAX];
    int count;
    unsigned long runs;         /* items run through this loop */
    unsigned long idle_rounds;  /* polls that found nothing    */
};

void tinycplat_wq_loop_init(struct tinycplat_wq_loop *loop);

/* Add a queue at a priority.  Returns 0 or
 * TINYCPLAT_WQ_ESTATE when the loop is full. */
int tinycplat_wq_loop_add(struct tinycplat_wq_loop *loop,
                          struct tinycplat_workq *wq, int priority);

/* Run items until every queue in the loop is empty,
 * highest priority first.  Returns how many items ran. */
unsigned tinycplat_wq_loop_poll(struct tinycplat_wq_loop *loop);

/* The loop's stop predicate: nonzero = leave the loop. */
typedef int (*tinycplat_wq_stop_fn)(void *ctx);

/* Poll, and whenever a poll finds nothing, idle one step
 * (tinycplat_cpu_relax) and poll again, until stop(ctx)
 * returns nonzero; then return 0.  The idle step is a hint,
 * not a sleep guarantee - the loop re-polls after it, so an
 * item posted by an interrupt that lands between the empty
 * poll and the idle step is seen at the next poll at the
 * latest; with the platform's periodic tick running, that is
 * never far away.  Programs that need a harder wake latency
 * compose layer 1 themselves (that is what it is for). */
int tinycplat_wq_loop_run(struct tinycplat_wq_loop *loop,
                          tinycplat_wq_stop_fn stop, void *ctx);

#endif /* TINYCPLAT_WQ_H */
