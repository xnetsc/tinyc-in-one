/* Queue surface of the platform library (tinycplat-wq.h):
 * fixed-size entry rings with an interrupt-safe push side,
 * the work queue built on them, and the optional priority
 * event loop.
 *
 * One portable C translation unit for all three
 * architectures; the only platform faces it consumes are the
 * layer-1 interrupt controls of tinycplat.h (the default
 * MPSC critical section) and, for the create calls, the heap
 * of tinycplat-heap.h.
 *
 * The push path, in both modes, is a bounded straight-line
 * sequence: one capacity comparison, one fixed-size copy, one
 * index store.  It calls nothing that allocates and nothing
 * that waits.  In SPSC mode it takes no section at all - head
 * has one writer (the consumer), tail has one writer (the
 * producer), and both sides run on one core (header fact F5),
 * so the volatile indices are the whole synchronisation.  In
 * MPSC mode the whole push (and the whole pop) runs inside
 * the critical section: interrupt save/restore on this core
 * by default, the caller's hooks when installed.
 */

#include "tinycplat-wq.h"
#include "tinycplat-heap.h"

struct tinycplat_wq_state tinycplat_wq_state;

struct tinycplat_wq_state *tinycplat_wq_get_state(void)
{
    return &tinycplat_wq_state;
}

/* ---------------------------------------------------------------- */
/* small helpers                                                     */

static void wq_copy(unsigned char *dst, const unsigned char *src,
                    unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++)
        dst[i] = src[i];
}

/* Compiler ordering point between writing an entry's bytes
 * and publishing it by advancing the tail (and the mirror on
 * the consumer side).  TCC emits code in order and the two
 * sides of a queue share one core, so a compiler barrier is
 * the whole requirement here. */
#define WQ_BARRIER() __asm__ volatile ("" ::: "memory")

/* The MPSC critical section.  Returns a token for exit: the
 * saved interrupt state (>= 0) for the built-in section, or
 * -1 when caller hooks ran.  Nesting cannot occur on one
 * core - a section held by process context masks the
 * interrupts that could re-enter it, and a section taken in
 * a handler is released before the handler returns - so a
 * plain save/restore is sufficient; callers who install
 * hooks take over nesting semantics with them. */
static int wq_cs_enter(void)
{
    int was;
    if (tinycplat_wq_state.lock_fn) {
        tinycplat_wq_state.lock_fn(tinycplat_wq_state.lock_ctx);
        return -1;
    }
    was = tinycplat_irq_is_enabled();
    tinycplat_irq_disable();
    return was;
}

static void wq_cs_exit(int token)
{
    if (token < 0) {
        tinycplat_wq_state.unlock_fn(tinycplat_wq_state.lock_ctx);
        return;
    }
    if (token)
        tinycplat_irq_enable();
}

int tinycplat_wq_set_lock(void (*lock_fn)(void *ctx),
                          void (*unlock_fn)(void *ctx), void *ctx)
{
    if ((lock_fn == 0) != (unlock_fn == 0))
        return TINYCPLAT_WQ_EINVAL;
    tinycplat_wq_state.lock_fn = lock_fn;
    tinycplat_wq_state.unlock_fn = unlock_fn;
    tinycplat_wq_state.lock_ctx = ctx;
    return 0;
}

/* ---------------------------------------------------------------- */
/* the ring                                                          */

static int wq_is_pow2(unsigned v)
{
    return v != 0 && (v & (v - 1)) == 0;
}

int tinycplat_ring_init(struct tinycplat_ring *q, void *storage,
                        unsigned capacity, unsigned entry_size,
                        int mode)
{
    if (!q || !storage || entry_size == 0 || !wq_is_pow2(capacity))
        return TINYCPLAT_WQ_EINVAL;
    if (mode != TINYCPLAT_WQ_SPSC && mode != TINYCPLAT_WQ_MPSC)
        return TINYCPLAT_WQ_EINVAL;
    q->head = 0;
    q->tail = 0;
    q->capacity = capacity;
    q->entry_size = entry_size;
    q->mode = mode;
    q->storage = (unsigned char *)storage;
    q->created = 0;
    q->pushed = 0;
    q->popped = 0;
    q->dropped = 0;
    q->refused = 0;
    return 0;
}

int tinycplat_ring_create(struct tinycplat_ring *q,
                          unsigned capacity, unsigned entry_size,
                          int mode)
{
    void *storage;
    int rc;
    if (!q || entry_size == 0 || !wq_is_pow2(capacity))
        return TINYCPLAT_WQ_EINVAL;
    if (mode != TINYCPLAT_WQ_SPSC && mode != TINYCPLAT_WQ_MPSC)
        return TINYCPLAT_WQ_EINVAL;
    storage = malloc((size_t)capacity * entry_size);
    if (!storage)
        return TINYCPLAT_WQ_ENOMEM;
    rc = tinycplat_ring_init(q, storage, capacity, entry_size, mode);
    if (rc != 0) {
        free(storage);
        return rc;
    }
    q->created = 1;
    return 0;
}

void tinycplat_ring_destroy(struct tinycplat_ring *q)
{
    if (!q)
        return;
    if (q->created && q->storage)
        free(q->storage);
    q->storage = 0;
    q->created = 0;
    q->capacity = 0;
}

int tinycplat_ring_push(struct tinycplat_ring *q, const void *entry)
{
    unsigned t, slot;
    int token = 0, guarded = 0;

    if (!q || !entry || !q->storage)
        return TINYCPLAT_WQ_EINVAL;
    if (q->mode == TINYCPLAT_WQ_MPSC) {
        token = wq_cs_enter();
        guarded = 1;
    }
    t = q->tail;
    if (t - q->head >= q->capacity) {
        if (q->mode == TINYCPLAT_WQ_SPSC)
            q->dropped++;
        else
            q->refused++;
        if (guarded)
            wq_cs_exit(token);
        return TINYCPLAT_WQ_EFULL;
    }
    slot = (t & (q->capacity - 1)) * q->entry_size;
    wq_copy(q->storage + slot, (const unsigned char *)entry,
            q->entry_size);
    WQ_BARRIER();
    q->tail = t + 1;
    q->pushed++;
    if (guarded)
        wq_cs_exit(token);
    return 0;
}

int tinycplat_ring_pop(struct tinycplat_ring *q, void *entry_out)
{
    unsigned h;
    int token = 0, guarded = 0;

    if (!q || !entry_out || !q->storage)
        return TINYCPLAT_WQ_EINVAL;
    if (q->mode == TINYCPLAT_WQ_MPSC) {
        token = wq_cs_enter();
        guarded = 1;
    }
    h = q->head;
    if (h == q->tail) {
        if (guarded)
            wq_cs_exit(token);
        return TINYCPLAT_WQ_EEMPTY;
    }
    wq_copy((unsigned char *)entry_out,
            q->storage + (h & (q->capacity - 1)) * q->entry_size,
            q->entry_size);
    WQ_BARRIER();
    q->head = h + 1;
    q->popped++;
    if (guarded)
        wq_cs_exit(token);
    return 0;
}

unsigned tinycplat_ring_count(const struct tinycplat_ring *q)
{
    if (!q)
        return 0;
    return q->tail - q->head;
}

/* ---------------------------------------------------------------- */
/* the work queue                                                    */

int tinycplat_workq_init(struct tinycplat_workq *w,
                         struct tinycplat_work *storage,
                         unsigned capacity, int mode)
{
    if (!w)
        return TINYCPLAT_WQ_EINVAL;
    return tinycplat_ring_init(&w->ring, storage, capacity,
                               (unsigned)sizeof(struct tinycplat_work),
                               mode);
}

int tinycplat_workq_create(struct tinycplat_workq *w,
                           unsigned capacity, int mode)
{
    if (!w)
        return TINYCPLAT_WQ_EINVAL;
    return tinycplat_ring_create(&w->ring, capacity,
                                 (unsigned)sizeof(struct tinycplat_work),
                                 mode);
}

void tinycplat_workq_destroy(struct tinycplat_workq *w)
{
    if (w)
        tinycplat_ring_destroy(&w->ring);
}

int tinycplat_workq_post(struct tinycplat_workq *w,
                         tinycplat_work_fn fn, void *arg)
{
    struct tinycplat_work item;
    if (!w || !fn)
        return TINYCPLAT_WQ_EINVAL;
    item.fn = fn;
    item.arg = arg;
    return tinycplat_ring_push(&w->ring, &item);
}

int tinycplat_workq_run_one(struct tinycplat_workq *w)
{
    struct tinycplat_work item;
    if (!w)
        return 0;
    if (tinycplat_ring_pop(&w->ring, &item) != 0)
        return 0;
    item.fn(item.arg);
    return 1;
}

unsigned tinycplat_workq_drain(struct tinycplat_workq *w,
                               unsigned limit)
{
    unsigned ran = 0;
    if (!w)
        return 0;
    while (limit == 0 || ran < limit) {
        if (!tinycplat_workq_run_one(w))
            break;
        ran++;
    }
    return ran;
}

/* ---------------------------------------------------------------- */
/* the event loop (layer 2, optional)                                */

void tinycplat_wq_loop_init(struct tinycplat_wq_loop *loop)
{
    int i;
    if (!loop)
        return;
    loop->count = 0;
    loop->runs = 0;
    loop->idle_rounds = 0;
    for (i = 0; i < TINYCPLAT_WQ_LOOP_MAX; i++) {
        loop->entries[i].wq = 0;
        loop->entries[i].priority = 0;
    }
}

int tinycplat_wq_loop_add(struct tinycplat_wq_loop *loop,
                          struct tinycplat_workq *wq, int priority)
{
    if (!loop || !wq)
        return TINYCPLAT_WQ_EINVAL;
    if (loop->count >= TINYCPLAT_WQ_LOOP_MAX)
        return TINYCPLAT_WQ_ESTATE;
    loop->entries[loop->count].wq = wq;
    loop->entries[loop->count].priority = priority;
    loop->count++;
    return 0;
}

unsigned tinycplat_wq_loop_poll(struct tinycplat_wq_loop *loop)
{
    unsigned ran = 0;
    int i, best, progress;

    if (!loop)
        return 0;
    for (;;) {
        /* one item from the highest-priority non-empty
         * queue, then rescan: strict priority per item */
        best = -1;
        for (i = 0; i < loop->count; i++) {
            if (tinycplat_ring_count(&loop->entries[i].wq->ring) == 0)
                continue;
            if (best < 0 ||
                loop->entries[i].priority < loop->entries[best].priority)
                best = i;
        }
        if (best < 0)
            break;
        progress = tinycplat_workq_run_one(loop->entries[best].wq);
        if (!progress)
            break;      /* cannot happen after the count check,
                           but never spin on a surprise */
        ran++;
        loop->runs++;
    }
    if (ran == 0)
        loop->idle_rounds++;
    return ran;
}

int tinycplat_wq_loop_run(struct tinycplat_wq_loop *loop,
                          tinycplat_wq_stop_fn stop, void *ctx)
{
    if (!loop || !stop)
        return TINYCPLAT_WQ_EINVAL;
    while (!stop(ctx)) {
        if (tinycplat_wq_loop_poll(loop) == 0)
            tinycplat_cpu_relax();
    }
    return 0;
}
