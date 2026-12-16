/* ucontext_wasm.c - the wasm32-wasi target's ucontext
 * surface (see wasm-backend/include/ucontext.h).
 *
 * The four functions are thin wrappers over JavaScript
 * imports supplied by the runtime; the context machinery
 * itself (the chain table, the stack-pointer exchange, the
 * JSPI suspension) lives in the runtime's JS side, in
 * packages/browser/runtime-shims.mjs.  tinyc_coro_swap and
 * tinyc_coro_switch are asynchronous imports: on the JSPI
 * path the runtime supplies them Suspending-wrapped, so a
 * call here observes an ordinary synchronous return.  On an
 * engine without JSPI the runtime supplies named-error
 * stubs instead, so the first switching call fails with a
 * named error rather than degrading silently.
 *
 * A switch call that is woken with the poison value means
 * the process is unwinding to an exit: some chain finished
 * with no uc_link to enter (or called exit), and every
 * parked chain is being woken in turn so the exit happens
 * in the chain that owns the process entry.  The wrapper
 * answers the poison by calling exit with the pending code,
 * which tinyc_coro_exit_code reports. */
#include <ucontext.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>

extern int tinyc_coro_bind(ucontext_t *ucp);
extern int tinyc_coro_swap(ucontext_t *oucp, const ucontext_t *ucp);
extern int tinyc_coro_switch(const ucontext_t *ucp);
extern int tinyc_coro_exit_code(void);

#define TINYC_CORO_POISON (-2147483647 - 1)

int getcontext(ucontext_t *ucp)
{
    return tinyc_coro_bind(ucp);
}

int setcontext(const ucontext_t *ucp)
{
    int rv = tinyc_coro_switch(ucp);
    if (rv == TINYC_CORO_POISON)
        exit(tinyc_coro_exit_code());
    return rv;
}

int swapcontext(ucontext_t *oucp, const ucontext_t *ucp)
{
    int rv = tinyc_coro_swap(oucp, ucp);
    if (rv == TINYC_CORO_POISON)
        exit(tinyc_coro_exit_code());
    return rv;
}

void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...)
{
    va_list ap;
    int i;
    uintptr_t top;

    if (ucp == NULL || func == NULL) return;
    if (argc < 0) argc = 0;
    if (argc > 8) argc = 8;
    /* A wasm32 function pointer is its indirect-table index,
     * which is what the JS side calls the function through. */
    ucp->__func = (int)(uintptr_t)func;
    ucp->__argc = argc;
    va_start(ap, argc);
    for (i = 0; i < argc; i++)
        ucp->__args[i] = va_arg(ap, int);
    va_end(ap);
    top = (uintptr_t)ucp->uc_stack.ss_sp + ucp->uc_stack.ss_size;
    ucp->__sp = (unsigned int)(top & ~(uintptr_t)15);
    ucp->__chain = 0;   /* the runtime mints the chain at first entry */
    ucp->__state = 1;
}
