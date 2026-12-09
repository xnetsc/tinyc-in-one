/*
 * tinycplat-ev.c - event objects, cooperative flows and the per-CPU
 * scheduler (tinycplat-ev.h).  Architecture-neutral core: the
 * per-architecture files supply the CPU index, the doorbell, the
 * sleep step and the context switch.  See tinycplat-ev.h for the
 * contract; the notes below record mechanism facts of THIS file.
 *
 * [E1] Every context switch happens with the local CPU's interrupts
 * masked.  Public entry points that can switch (wait, yield, step,
 * sched_run) normalize the mask on entry and restore the caller's
 * state on exit, so each flow observes its own mask state preserved
 * across switches even though the mask bit itself is per-CPU.
 *
 * [E2] Lock order is event lock, then scheduler lock, never the
 * reverse.  Normal-flow lock holders always hold with interrupts
 * masked, so an interrupt handler on the same CPU can never spin on
 * a lock its interrupted flow holds; a holder on another CPU is
 * independent and releases.  set() from a handler therefore cannot
 * deadlock on either lock.
 *
 * [E3] set() resolves waiters under the event lock but rings
 * doorbells after dropping it: the doorbell is a hint to recheck,
 * the authoritative state is the flow's wait_result, already final
 * when the bell is sent.
 */
#include "tinycplat.h"
#include "tinycplat-ev.h"
#include "tinycplat-heap.h" /* layer-2 flow stacks: malloc/free */

/* The freestanding header set has no <string.h> (the same
 * rule tinycvirt-internal.h states); the layer zeroes with
 * its own loop. */
static void __ev_zero(void *dst, unsigned long n)
{
    unsigned char *p = (unsigned char *)dst;
    while (n--)
        *p++ = 0;
}

/* ---- glue provided by the per-architecture files ---- */
void __tinycplat_ev_lock(volatile unsigned *lock);
void __tinycplat_ev_unlock(volatile unsigned *lock);
void __tinycplat_ev_switch(unsigned long *from_sp, unsigned long *to_sp);
void __tinycplat_ev_flow_setup(struct tinycplat_flow *f);
void __tinycplat_ev_fp_save(struct tinycplat_flow *f);
void __tinycplat_ev_fp_restore(struct tinycplat_flow *f);
void __tinycplat_ev_sleep_step(void);
int  __tinycplat_ev_masked(void);
void __tinycplat_ev_bell_send(int cpu);


#define EV_MAX_CPU 16
#define EV_PENDING 1   /* wait_result while a wait is unresolved */

struct __ev_cpu {
    struct tinycplat_sched *sched;
    struct tinycplat_flow *current;
    struct tinycplat_flow bare;   /* identity of a scheduler-less flow */
    int bare_live;
};

static struct __ev_cpu __ev_cpus[EV_MAX_CPU];

struct tinycplat_ev_state tinycplat_ev_state;

void __tinycplat_ev_flow_finish(void);   /* below; arch trampolines call it */
static int __ev_cpu_of_bare(struct tinycplat_flow *f);   /* below */

/* ---------------- small helpers ---------------- */

static int __ev_cpu(void)
{
    int c = tinycplat_ev_cpu_index();
    if (c < 0 || c >= EV_MAX_CPU)
        c = 0;
    return c;
}

static struct tinycplat_flow *__ev_current(void)
{
    struct __ev_cpu *c = &__ev_cpus[__ev_cpu()];

    if (c->current)
        return c->current;
    if (!c->bare_live) {
        __ev_zero(&c->bare, sizeof(c->bare));
        c->bare.state = TINYCPLAT_FLOW_RUNNING;
        c->bare_live = 1;
    }
    return &c->bare;
}

struct tinycplat_flow *tinycplat_flow_current(void)
{
    struct __ev_cpu *c = &__ev_cpus[__ev_cpu()];
    return c->current ? c->current : (c->bare_live ? &c->bare : NULL);
}

struct tinycplat_sched *tinycplat_sched_current(void)
{
    return __ev_cpus[__ev_cpu()].sched;
}

/* Switch from one flow to another on this CPU (E1: caller masked). */
static void __ev_ctx_switch(struct tinycplat_flow *from,
                            struct tinycplat_flow *to)
{
    struct __ev_cpu *c = &__ev_cpus[__ev_cpu()];

    if (from == to)
        return;
    c->current = to;
    to->switches++;
    tinycplat_ev_state.switches++;
    if (from->sched)
        from->sched->switches++;
    __tinycplat_ev_fp_save(from);
    __tinycplat_ev_switch(&from->sp, &to->sp);
    /* Resumed here when some flow switches back to 'from'; the flow
     * now running is whatever c->current names. */
    __tinycplat_ev_fp_restore(c->current);
}

/* Ready-queue push.  Caller holds sched->lock, or is the scheduler
 * itself on the owning CPU with interrupts masked and no remote
 * pusher can be mid-push (they take the lock).  We always take the
 * lock for uniformity; it is uncontended on the owning CPU. */
static void __ev_rq_push(struct tinycplat_sched *s, struct tinycplat_flow *f)
{
    __tinycplat_ev_lock(&s->lock);
    f->rq_next = NULL;
    if (s->rq_tail)
        s->rq_tail->rq_next = f;
    else
        s->rq_head = f;
    s->rq_tail = f;
    __tinycplat_ev_unlock(&s->lock);
}

static struct tinycplat_flow *__ev_rq_pop(struct tinycplat_sched *s)
{
    struct tinycplat_flow *f;

    __tinycplat_ev_lock(&s->lock);
    f = s->rq_head;
    if (f) {
        s->rq_head = f->rq_next;
        if (!s->rq_head)
            s->rq_tail = NULL;
        f->rq_next = NULL;
    }
    __tinycplat_ev_unlock(&s->lock);
    return f;
}

/* Unlink f from ev's waiter list.  Caller holds ev->lock. */
static void __ev_unlink(struct tinycplat_ev *ev, struct tinycplat_flow *f)
{
    struct tinycplat_flow **pp = &ev->waiters;

    while (*pp && *pp != f)
        pp = &(*pp)->wait_next;
    if (*pp)
        *pp = f->wait_next;
    f->wait_next = NULL;
}

/* Recompute one CPU's bit in ev->waiter_cpus.  Caller holds ev->lock. */
static void __ev_fix_cpu_bit(struct tinycplat_ev *ev, int cpu)
{
    struct tinycplat_flow *w;
    int any = 0;

    for (w = ev->waiters; w; w = w->wait_next) {
        struct tinycplat_sched *s = w->sched;
        int wc = s ? s->cpu : __ev_cpu_of_bare(w);
        if (wc == cpu)
            any = 1;
    }
    if (any)
        ev->waiter_cpus |= (1ul << cpu);
    else
        ev->waiter_cpus &= ~(1ul << cpu);
}

/* Resolve a WAITING flow: unlink bookkeeping is the caller's job
 * (ev->lock held); here the outcome is recorded and the flow made
 * ready.  Returns the flow's home CPU index. */
static int __ev_resolve(struct tinycplat_flow *f, int result)
{
    struct tinycplat_sched *s = f->sched;

    f->waiting_on = NULL;
    f->deadline = 0;
    f->wait_result = result;
    if (result == TINYCPLAT_EV_OK)
        tinycplat_ev_state.wakes++;
    else if (result == TINYCPLAT_EV_ETIMEDOUT)
        tinycplat_ev_state.timeouts++;
    if (!s) {
        f->state = TINYCPLAT_FLOW_READY;   /* bare flow: its loop rechecks */
        return __ev_cpu_of_bare(f);
    }
    f->state = TINYCPLAT_FLOW_READY;
    if (f != &s->main)
        __ev_rq_push(s, f);
    return s->cpu;
}

/* The home CPU of a scheduler-less (bare) flow: it is one of the
 * per-CPU bare identities. */
static int __ev_cpu_of_bare(struct tinycplat_flow *f)
{
    int i;

    for (i = 0; i < EV_MAX_CPU; i++)
        if (&__ev_cpus[i].bare == f)
            return i;
    return __ev_cpu();
}

/* Expire due deadlines among sched's flows (main included).
 * Called from scheduling points on the owning CPU, masked. */
static void __ev_scan_deadlines(struct tinycplat_sched *s)
{
    unsigned long now = tinycplat_state.tick_count;
    struct tinycplat_flow *list[2];
    int li;

    list[0] = &s->main;
    list[1] = s->all_head;
    for (li = 0; li < 2; li++) {
        struct tinycplat_flow *f;
        for (f = list[li]; f; f = (li == 0) ? NULL : f->all_next) {
            struct tinycplat_ev *ev;
            if (f->state != TINYCPLAT_FLOW_WAITING || !f->deadline)
                continue;
            if ((long)(now - f->deadline) < 0)
                continue;
            ev = f->waiting_on;
            if (!ev)
                continue;
            __tinycplat_ev_lock(&ev->lock);
            if (f->state == TINYCPLAT_FLOW_WAITING &&
                f->waiting_on == ev) {
                int cpu = s->cpu;
                __ev_unlink(ev, f);
                __ev_resolve(f, TINYCPLAT_EV_ETIMEDOUT);
                __ev_fix_cpu_bit(ev, cpu);
            }
            __tinycplat_ev_unlock(&ev->lock);
        }
    }
}

/* ---------------- event objects ---------------- */

void tinycplat_ev_init(struct tinycplat_ev *ev, int mode)
{
    __ev_zero(ev, sizeof(*ev));
    ev->mode = mode;
}

static int __ev_consumable(struct tinycplat_ev *ev)
{
    return ev->state != 0;
}

static void __ev_consume(struct tinycplat_ev *ev)
{
    if (ev->mode == TINYCPLAT_EV_AUTO && ev->state)
        ev->state--;
    /* MANUAL: observing the latch consumes nothing. */
}

int tinycplat_ev_poll(struct tinycplat_ev *ev)
{
    int r;

    __tinycplat_ev_lock(&ev->lock);
    r = __ev_consumable(ev) ? 1 : 0;
    __tinycplat_ev_unlock(&ev->lock);
    return r;
}

void tinycplat_ev_clear(struct tinycplat_ev *ev)
{
    __tinycplat_ev_lock(&ev->lock);
    ev->state = 0;
    __tinycplat_ev_unlock(&ev->lock);
}

void tinycplat_ev_set(struct tinycplat_ev *ev)
{
    int was_enabled = tinycplat_irq_is_enabled();
    unsigned long bells = 0;
    int me = __ev_cpu();

    tinycplat_irq_disable();
    __tinycplat_ev_lock(&ev->lock);
    tinycplat_ev_state.sets++;
    if (ev->mode == TINYCPLAT_EV_MANUAL) {
        ev->state = 1;
        while (ev->waiters) {
            struct tinycplat_flow *f = ev->waiters;
            int cpu;
            __ev_unlink(ev, f);
            cpu = __ev_resolve(f, TINYCPLAT_EV_OK);
            if (cpu >= 0 && cpu != me)
                bells |= (1ul << cpu);
        }
        ev->waiter_cpus = 0;
    } else {
        ev->state++;
        if (ev->waiters) {
            struct tinycplat_flow *f = ev->waiters;
            int cpu;
            __ev_unlink(ev, f);
            ev->state--;             /* the wake spends the credit */
            cpu = __ev_resolve(f, TINYCPLAT_EV_OK);
            if (cpu >= 0 && cpu != me)
                bells |= (1ul << cpu);
            __ev_fix_cpu_bit(ev, cpu);
        }
    }
    __tinycplat_ev_unlock(&ev->lock);
    /* E3: bells after the state is final. */
    while (bells) {
        int cpu = 0;
        while (!(bells & 1ul)) {
            bells >>= 1;
            cpu++;
        }
        bells >>= 1;
        __tinycplat_ev_bell_send(cpu);
        tinycplat_ev_state.doorbells_sent++;
    }
    if (was_enabled)
        tinycplat_irq_enable();
}

/* The scheduler pump: run workers / idle until stop(ctx) fires.
 * Runs on sched's main flow, entered masked, leaves masked.
 * wait_stop_only != 0: exit only via stop (the main flow itself is
 * the waiter).  Otherwise also exit when no live workers remain. */
struct __ev_pump_ctx {
    struct tinycplat_flow *flow;
};

static int __ev_wait_done(void *ctx)
{
    struct __ev_pump_ctx *p = (struct __ev_pump_ctx *)ctx;
    return p->flow->wait_result != EV_PENDING;
}

static void __ev_idle_step(struct tinycplat_sched *s)
{
    __ev_scan_deadlines(s);
    if (s->rq_head)
        return;
    s->idle_rounds++;
    __tinycplat_ev_sleep_step();
    tinycplat_irq_enable();   /* take the interrupt that pended */
    tinycplat_irq_disable();
    __ev_scan_deadlines(s);
}

static int __ev_pump(struct tinycplat_sched *s, int (*stop)(void *),
                     void *ctx, int wait_stop_only)
{
    int outer = s->in_loop;

    s->in_loop = 1;
    for (;;) {
        struct tinycplat_flow *f;

        if (stop && stop(ctx))
            break;
        if (!wait_stop_only && !s->all_head)
            break;
        __ev_scan_deadlines(s);
        f = __ev_rq_pop(s);
        if (f) {
            f->state = TINYCPLAT_FLOW_RUNNING;
            __ev_ctx_switch(&s->main, f);
            continue;
        }
        __ev_idle_step(s);
    }
    s->in_loop = outer;
    return 0;
}

int tinycplat_ev_wait(struct tinycplat_ev *ev, unsigned timeout_ms)
{
    struct tinycplat_flow *f;
    struct tinycplat_sched *s;
    unsigned long deadline = 0;
    int result;

    if (__tinycplat_ev_masked())
        return TINYCPLAT_EV_ECTX;
    if (timeout_ms != TINYCPLAT_EV_FOREVER &&
        !(tinycplat_state.flags & TINYCPLAT_F_TIMER))
        return TINYCPLAT_EV_EINVAL;

    if (timeout_ms != TINYCPLAT_EV_FOREVER && timeout_ms != 0) {
        unsigned long ticks =
            ((unsigned long)timeout_ms * tinycplat_state.timer_hz + 999) /
            1000;
        if (!ticks)
            ticks = 1;
        deadline = tinycplat_state.tick_count + ticks;
    }

    f = __ev_current();
    s = f->sched;

    tinycplat_irq_disable();
    __tinycplat_ev_lock(&ev->lock);
    if (__ev_consumable(ev)) {
        __ev_consume(ev);
        __tinycplat_ev_unlock(&ev->lock);
        tinycplat_irq_enable();
        return TINYCPLAT_EV_OK;
    }
    if (timeout_ms == 0) {
        __tinycplat_ev_unlock(&ev->lock);
        tinycplat_irq_enable();
        return TINYCPLAT_EV_ETIMEDOUT;
    }
    /* Register as a waiter, then block according to who we are. */
    f->wait_next = NULL;
    {
        struct tinycplat_flow **pp = &ev->waiters;
        while (*pp)
            pp = &(*pp)->wait_next;
        *pp = f;
    }
    ev->waiter_cpus |= (1ul << (s ? s->cpu : __ev_cpu()));
    f->state = TINYCPLAT_FLOW_WAITING;
    f->waiting_on = ev;
    f->wait_result = EV_PENDING;
    f->deadline = deadline;
    __tinycplat_ev_unlock(&ev->lock);

    if (s && f != &s->main) {
        /* Worker flow: switch to the scheduler; we resume here when
         * set()/timeout resolved us and the scheduler picks us. */
        __ev_ctx_switch(f, &s->main);
        result = f->wait_result;
        tinycplat_irq_enable();
        return result;
    }
    if (s) {
        /* The scheduler's own main flow: pump until our wait
         * resolves (a set from a worker, a handler, another CPU, or
         * our own deadline). */
        struct __ev_pump_ctx pc;
        if (s->in_loop) {
            __tinycplat_ev_lock(&ev->lock);
            __ev_unlink(ev, f);
            __ev_fix_cpu_bit(ev, s->cpu);
            __tinycplat_ev_unlock(&ev->lock);
            f->state = TINYCPLAT_FLOW_RUNNING;
            f->waiting_on = NULL;
            f->deadline = 0;
            tinycplat_irq_enable();
            return TINYCPLAT_EV_ESTATE;
        }
        pc.flow = f;
        __ev_pump(s, __ev_wait_done, &pc, 1);
        result = f->wait_result;
        f->state = TINYCPLAT_FLOW_RUNNING;
        tinycplat_irq_enable();
        return result;
    }
    /* No scheduler on this CPU: the flow IS the CPU.  Sleep in the
     * library loop; the deadline is checked here (no scheduler
     * exists to scan it). */
    for (;;) {
        if (f->wait_result != EV_PENDING)
            break;
        if (deadline &&
            (long)(tinycplat_state.tick_count - deadline) >= 0) {
            __tinycplat_ev_lock(&ev->lock);
            if (f->wait_result == EV_PENDING) {
                __ev_unlink(ev, f);
                __ev_fix_cpu_bit(ev, __ev_cpu());
                f->wait_result = TINYCPLAT_EV_ETIMEDOUT;
                tinycplat_ev_state.timeouts++;
                f->waiting_on = NULL;
                f->deadline = 0;
            }
            __tinycplat_ev_unlock(&ev->lock);
            break;
        }
        __tinycplat_ev_sleep_step();
        tinycplat_irq_enable();
        tinycplat_irq_disable();
    }
    result = f->wait_result;
    f->state = TINYCPLAT_FLOW_RUNNING;
    tinycplat_irq_enable();
    return result;
}

/* ---------------- flows and the scheduler ---------------- */

struct tinycplat_sched *tinycplat_sched_init(struct tinycplat_sched *s)
{
    int cpu = __ev_cpu();

    __ev_zero(s, sizeof(*s));
    s->cpu = cpu;
    s->main.state = TINYCPLAT_FLOW_RUNNING;
    s->main.sched = s;
    __ev_cpus[cpu].sched = s;
    __ev_cpus[cpu].current = &s->main;
    tinycplat_ev_bell_enable();
    return s;
}

int tinycplat_flow_init(struct tinycplat_flow *f,
                        struct tinycplat_sched *sched,
                        tinycplat_flow_fn fn, void *arg,
                        void *stack_base, unsigned long stack_size)
{
    int was_enabled;

    if (!f || !sched || !fn || !stack_base || stack_size < 4096)
        return TINYCPLAT_EV_EINVAL;
    __ev_zero(f, sizeof(*f));
    f->fn = fn;
    f->arg = arg;
    f->stack_base = stack_base;
    f->stack_size = stack_size;
    f->sched = sched;
    f->state = TINYCPLAT_FLOW_READY;
    __tinycplat_ev_flow_setup(f);
    was_enabled = tinycplat_irq_is_enabled();
    tinycplat_irq_disable();
    f->all_next = sched->all_head;
    sched->all_head = f;
    __ev_rq_push(sched, f);
    if (was_enabled)
        tinycplat_irq_enable();
    return 0;
}

void tinycplat_flow_yield(void)
{
    struct tinycplat_flow *f = __ev_current();
    struct tinycplat_sched *s = f->sched;
    int was_enabled;

    if (!s || f == &s->main)
        return;
    was_enabled = tinycplat_irq_is_enabled();
    tinycplat_irq_disable();
    f->state = TINYCPLAT_FLOW_READY;
    __ev_rq_push(s, f);
    __ev_ctx_switch(f, &s->main);
    if (was_enabled)
        tinycplat_irq_enable();
}

int tinycplat_sched_step(struct tinycplat_sched *sched)
{
    struct tinycplat_flow *f;
    int was_enabled = tinycplat_irq_is_enabled();

    tinycplat_irq_disable();
    __ev_scan_deadlines(sched);
    f = __ev_rq_pop(sched);
    if (!f) {
        if (was_enabled)
            tinycplat_irq_enable();
        return 0;
    }
    f->state = TINYCPLAT_FLOW_RUNNING;
    __ev_ctx_switch(&sched->main, f);
    if (was_enabled)
        tinycplat_irq_enable();
    return 1;
}

int tinycplat_sched_run(struct tinycplat_sched *sched,
                        int (*stop)(void *ctx), void *ctx)
{
    int was_enabled = tinycplat_irq_is_enabled();

    tinycplat_irq_disable();
    __ev_pump(sched, stop, ctx, 0);
    if (was_enabled)
        tinycplat_irq_enable();
    return 0;
}

void __tinycplat_ev_flow_finish(void);

/* The one C entry every fresh flow starts in, called by the
 * architecture entry trampoline with (fn, arg).  A flow's fn is
 * ordinary code: it runs with interrupts ENABLED (wait()'s
 * context rule is written against exactly this), so the mask
 * the switch happened under (E1: masked) is dropped here, and
 * restored before the finish switch so finish also runs under
 * the E1 discipline. */
void __tinycplat_ev_flow_main(tinycplat_flow_fn fn, void *arg)
{
    tinycplat_irq_enable();
    fn(arg);
    tinycplat_irq_disable();
    __tinycplat_ev_flow_finish();
    for (;;)
        __tinycplat_ev_sleep_step();
}

/* Called when a flow's fn has returned (via
 * __tinycplat_ev_flow_main, interrupts masked); never returns
 * to the finished flow. */
void __tinycplat_ev_flow_finish(void)
{
    struct tinycplat_flow *f = __ev_current();
    struct tinycplat_sched *s = f->sched;
    struct tinycplat_flow **pp;

    f->state = TINYCPLAT_FLOW_DONE;
    if (s) {
        pp = &s->all_head;
        while (*pp && *pp != f)
            pp = &(*pp)->all_next;
        if (*pp)
            *pp = f->all_next;
        f->all_next = NULL;
        __ev_ctx_switch(f, &s->main);
    }
    for (;;)
        __tinycplat_ev_sleep_step();
}

/* ---------------- layer 2: created flows ---------------- */

/* The flow structs are a small fixed pool; the stacks are
 * heap allocations (tinycplat-heap.c's malloc), sized by the
 * caller - the static stack pool this layer first shipped
 * with capped every created flow at the pool's fixed stack
 * size and reserved the memory whether or not any flow ran.
 * A create with no heap region in place fails NULL, the same
 * surface as a create the heap cannot fit. */

#define EV_POOL_FLOWS 6
#define EV_POOL_STACK 65536

static struct tinycplat_flow __ev_pool[EV_POOL_FLOWS];
static volatile unsigned __ev_pool_used[EV_POOL_FLOWS];

struct tinycplat_flow *tinycplat_flow_create(struct tinycplat_sched *sched,
                                             tinycplat_flow_fn fn, void *arg,
                                             unsigned long stack_size)
{
    int i;

    for (i = 0; i < EV_POOL_FLOWS; i++) {
        if (!__ev_pool_used[i]) {
            struct tinycplat_flow *f = &__ev_pool[i];
            unsigned long sz = stack_size ? stack_size
                                          : EV_POOL_STACK;
            void *stack = malloc((size_t)sz);
            if (!stack)
                return NULL;
            if (tinycplat_flow_init(f, sched, fn, arg,
                                    stack, sz) != 0) {
                free(stack);
                return NULL;
            }
            __ev_pool_used[i] = 1;
            f->stack_owned = 1;
            return f;
        }
    }
    return NULL;
}

int tinycplat_flow_destroy(struct tinycplat_flow *f)
{
    int i;

    if (!f || !f->stack_owned || f->state != TINYCPLAT_FLOW_DONE)
        return TINYCPLAT_EV_ESTATE;
    for (i = 0; i < EV_POOL_FLOWS; i++)
        if (&__ev_pool[i] == f)
            __ev_pool_used[i] = 0;
    free(f->stack_base);
    f->stack_base = 0;
    f->stack_owned = 0;
    return 0;
}
