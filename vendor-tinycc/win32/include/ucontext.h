/* ucontext.h - POSIX user-level context switching for the
 * win32 target.
 *
 * The four functions (getcontext, setcontext, makecontext,
 * swapcontext) are implemented by libs-config/coro/
 * ucontext_windows.c over the Windows fiber primitives - the
 * platform's own coroutine facility - and ship inside
 * libtcc1.a, which every program links: a program using
 * <ucontext.h> needs no extra link flag and no runtime
 * library beyond the Windows system DLLs.  The same
 * implementation is also in the bundled libtinycoro.a.
 *
 * The context a makecontext prepares runs on a fiber the
 * system allocates with the size uc_stack.ss_size asks for;
 * the uc_stack.ss_sp storage itself is not used (a fiber
 * carries its own stack), so each coroutine still runs on
 * its own stack of the requested size.  uc_sigmask exists
 * for layout compatibility; Windows has no per-context
 * signal mask, so it is carried but never applied.
 *
 * getcontext records the currently running context so a
 * later swapcontext can switch back to it.  Using a context
 * captured by getcontext as a setjmp-style re-entry point
 * (setcontext to the context of the chain that is already
 * running) is not supported: that call fails with a named
 * error instead of pretending to jump.  The supported
 * pattern is the fiber one: makecontext plus swapcontext,
 * with uc_link naming the context to enter when a prepared
 * function returns. */
#ifndef _UCONTEXT_H
#define _UCONTEXT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *ss_sp;
    size_t ss_size;
    int ss_flags;
} stack_t;

/* The signal-mask field's storage: the platform has no
 * sigset_t; 16 words keep the field's size in the range the
 * other platforms use, and the implementation never reads
 * it. */
typedef struct {
    unsigned long __bits[16];
} tinyc_sigset_t;

typedef struct ucontext {
    struct ucontext *uc_link;
    stack_t uc_stack;
    tinyc_sigset_t uc_sigmask;
    /* Implementation state (not program-visible): the fiber
     * serving this context, and the makecontext record. */
    void *_fiber;
    void (*_func)(void);
    int _argc;
    int _args[8];
    int _started;
    int _chain;
} ucontext_t;

int getcontext(ucontext_t *ucp);
int setcontext(const ucontext_t *ucp);
int swapcontext(ucontext_t *oucp, const ucontext_t *ucp);
void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...);

#ifdef __cplusplus
}
#endif

#endif /* _UCONTEXT_H */
