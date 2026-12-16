/* ucontext_windows.c - the win32 target's ucontext surface
 * (see win32/include/ucontext.h), over the Windows fiber
 * primitives: ConvertThreadToFiber, CreateFiber,
 * SwitchToFiber, DeleteFiber, GetCurrentFiber.
 *
 * Compiled with the target TCC and shipped inside libtcc1.a
 * (and in libtinycoro.a), so a program using the four
 * functions links them with no extra flag.  Only the Win32
 * API the target's bundled headers and import definitions
 * carry is used.
 *
 * Model: every context denotes one execution chain.  A chain
 * has an identity number, kept in the context's _chain field
 * and in the running thread's current-chain record (a TLS
 * slot, one record per thread shared by every fiber the
 * thread runs, so it always names the chain actually
 * running: every entry into a chain passes through the
 * switch or the trampoline, which set the record to the
 * chain being entered; threads running their own coroutines
 * do not interfere).  getcontext and swapcontext's outgoing
 * context adopt the running chain's identity, makecontext
 * mints a fresh one.  setcontext or swapcontext to a context
 * of the chain that is already running is the setjmp-style
 * use of getcontext, which this implementation does not
 * support: it reports a named error and aborts, rather than
 * pretending to jump. */
#include <ucontext.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <windows.h>

struct coro_thread {
    int current_chain;    /* 0 until the first capture */
    void *current_fiber;  /* fiber of the running chain */
    void *thread_fiber;   /* this thread's own fiber, if made */
};

static DWORD coro_tls = 0xFFFFFFFF;   /* TLS_OUT_OF_INDEXES */
static volatile long coro_next_chain = 1;

/* Mint a fresh chain identity.  InterlockedIncrement is not
 * used: with the bundled win32 headers on x86_64 the name is
 * macro-mapped to a header inline (winnt.h) whose body adds
 * one to the counter but returns only the sign of the result,
 * so every mint handed back 1 and every chain compared
 * identical to every other.  The compare-exchange inline in
 * the same headers returns the previous value correctly, so
 * the mint is a compare-exchange loop over the counter. */
static int coro_mint_chain(void)
{
    long old;
    do {
        old = coro_next_chain;
    } while (InterlockedCompareExchange(&coro_next_chain,
                                        old + 1, old) != old);
    return (int)(old + 1);
}

static struct coro_thread *coro_state(void)
{
    struct coro_thread *st;
    if (coro_tls == 0xFFFFFFFF) {
        DWORD idx = TlsAlloc();
        if (idx == 0xFFFFFFFF) return NULL;
        coro_tls = idx;
    }
    st = (struct coro_thread *)TlsGetValue(coro_tls);
    if (st == NULL) {
        st = (struct coro_thread *)calloc(1, sizeof(*st));
        if (st == NULL) return NULL;
        if (!TlsSetValue(coro_tls, st)) {
            free(st);
            return NULL;
        }
    }
    return st;
}

static void coro_misuse(void)
{
    fprintf(stderr,
        "tinyc: ucontext: setcontext/swapcontext to the context "
        "of the chain that is already running is not supported "
        "(getcontext is not a setjmp-style re-entry point; use "
        "makecontext with swapcontext)\n");
    abort();
}

/* The fiber the running chain executes on.  On the thread's
 * own chain, convert the thread to a fiber exactly once. */
static void *coro_self_fiber(struct coro_thread *st)
{
    if (st->current_fiber != NULL)
        return st->current_fiber;
    if (st->thread_fiber == NULL) {
        void *f = ConvertThreadToFiber(NULL);
        if (f == NULL) return NULL;
        st->thread_fiber = f;
    }
    st->current_fiber = st->thread_fiber;
    return st->current_fiber;
}

static void __stdcall coro_trampoline(void *param);

int getcontext(ucontext_t *ucp)
{
    struct coro_thread *st;
    void *f;
    if (ucp == NULL) { errno = EINVAL; return -1; }
    st = coro_state();
    if (st == NULL) { errno = ENOMEM; return -1; }
    f = coro_self_fiber(st);
    if (f == NULL) { errno = ENOMEM; return -1; }
    if (st->current_chain == 0)
        st->current_chain = coro_mint_chain();
    ucp->_fiber = f;
    ucp->_started = 1;
    ucp->_chain = st->current_chain;
    return 0;
}

/* Switch to ucp's chain.  Returns when a later switch comes
 * back to the chain that called it (the swapcontext case;
 * after a setcontext this resume is the POSIX undefined case
 * and simply returns here as well). */
static int coro_switch_to(struct coro_thread *st, ucontext_t *ucp)
{
    if (ucp == NULL || ucp->_fiber == NULL || ucp->_started == 0) {
        errno = EINVAL;
        return -1;
    }
    if (ucp->_started == 2) {   /* the prepared function returned */
        errno = EINVAL;
        return -1;
    }
    if (st->current_chain != 0 && ucp->_chain == st->current_chain)
        coro_misuse();
    st->current_chain = ucp->_chain;
    st->current_fiber = ucp->_fiber;
    SwitchToFiber(ucp->_fiber);
    return 0;
}

int setcontext(const ucontext_t *ucp)
{
    struct coro_thread *st = coro_state();
    if (st == NULL) { errno = ENOMEM; return -1; }
    if (st->current_fiber == NULL && coro_self_fiber(st) == NULL) {
        errno = ENOMEM;
        return -1;
    }
    return coro_switch_to(st, (ucontext_t *)ucp);
}

int swapcontext(ucontext_t *oucp, const ucontext_t *ucp)
{
    struct coro_thread *st;
    void *f;
    if (oucp == NULL) { errno = EINVAL; return -1; }
    st = coro_state();
    if (st == NULL) { errno = ENOMEM; return -1; }
    f = coro_self_fiber(st);
    if (f == NULL) { errno = ENOMEM; return -1; }
    if (st->current_chain == 0)
        st->current_chain = coro_mint_chain();
    oucp->_fiber = f;
    oucp->_started = 1;
    oucp->_chain = st->current_chain;
    return coro_switch_to(st, (ucontext_t *)ucp);
}

void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...)
{
    struct coro_thread *st;
    va_list ap;
    int i;
    size_t stack_size;

    if (ucp == NULL || func == NULL) return;
    st = coro_state();
    if (st == NULL) return;
    /* Reuse of a context whose function already returned:
     * retire its fiber before minting the new one.  The
     * thread's own fiber is never deleted. */
    if (ucp->_fiber != NULL && ucp->_started == 2 &&
        ucp->_fiber != st->thread_fiber) {
        DeleteFiber(ucp->_fiber);
        ucp->_fiber = NULL;
    }
    ucp->_func = func;
    if (argc < 0) argc = 0;
    if (argc > 8) argc = 8;
    ucp->_argc = argc;
    va_start(ap, argc);
    for (i = 0; i < argc; i++)
        ucp->_args[i] = va_arg(ap, int);
    va_end(ap);
    ucp->_chain = coro_mint_chain();
    ucp->_started = 1;
    stack_size = ucp->uc_stack.ss_size;
    if (stack_size < 16384) stack_size = 16384;
    ucp->_fiber = CreateFiber(stack_size, coro_trampoline, ucp);
    if (ucp->_fiber == NULL)
        ucp->_started = 0;
}

static void __stdcall coro_trampoline(void *param)
{
    ucontext_t *ucp = (ucontext_t *)param;
    struct coro_thread *st = coro_state();
    void (*func)(void) = ucp->_func;
    int argc = ucp->_argc;
    int a[8];
    int i;
    for (i = 0; i < 8; i++) a[i] = ucp->_args[i];
    if (st != NULL) {
        st->current_chain = ucp->_chain;
        st->current_fiber = ucp->_fiber;
    }
    switch (argc) {
    case 0: func(); break;
    case 1: ((void (*)(int))func)(a[0]); break;
    case 2: ((void (*)(int, int))func)(a[0], a[1]); break;
    case 3: ((void (*)(int, int, int))func)(a[0], a[1], a[2]); break;
    case 4: ((void (*)(int, int, int, int))func)
                (a[0], a[1], a[2], a[3]); break;
    case 5: ((void (*)(int, int, int, int, int))func)
                (a[0], a[1], a[2], a[3], a[4]); break;
    case 6: ((void (*)(int, int, int, int, int, int))func)
                (a[0], a[1], a[2], a[3], a[4], a[5]); break;
    case 7: ((void (*)(int, int, int, int, int, int, int))func)
                (a[0], a[1], a[2], a[3], a[4], a[5], a[6]); break;
    default: ((void (*)(int, int, int, int, int, int, int, int))func)
                (a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]); break;
    }
    ucp->_started = 2;
    if (ucp->uc_link != NULL && st != NULL)
        coro_switch_to(st, ucp->uc_link);
    /* A finished context is never resumed (switching to one
     * is rejected), and with no uc_link the process ends:
     * either way this chain runs no further code. */
    exit(0);
}
