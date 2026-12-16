/* ucontext.h - POSIX user-level context switching for the
 * wasm32-wasi target.
 *
 * The four functions (getcontext, setcontext, makecontext,
 * swapcontext) are implemented by the bundled coroutine
 * library (libtinycoro.a in the target sysroot): thin C
 * wrappers over JavaScript imports, with the actual context
 * machinery in the runtime's JS side.  On this target a
 * context switch suspends the whole wasm call chain with
 * JSPI (WebAssembly.promising) and resumes it later; the C
 * stack lives in linear memory, and the runtime saves and
 * restores the stack pointer on every switch, so the
 * uc_stack a program supplies is the stack the prepared
 * context really runs on.
 *
 * The supported pattern is the fiber one: makecontext plus
 * swapcontext, with uc_link naming the context to enter
 * when a prepared function returns.  getcontext records the
 * running context so a later swapcontext can switch back to
 * it.  Two uses are not supported and fail with a named
 * error instead of pretending to work:
 *
 *   - using a getcontext capture as a setjmp-style re-entry
 *     point: switching to a context of the chain that is
 *     already running, or resuming a captured context after
 *     its chain has been entered through another context
 *     (a suspended call chain is a live thing; it can be
 *     neither copied nor re-entered);
 *   - calling any of the switching functions in an engine
 *     without JSPI (WebAssembly.promising): the first such
 *     call fails with a named error; there is no fallback.
 *
 * The layout below is shared with the runtime's JS side:
 * uc_link and uc_stack come first, then the signal-mask
 * storage (carried, never applied - the host has no signal
 * masks), then the implementation fields.  The offsets are
 * part of the surface; do not reorder. */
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

/* Signal-mask storage: 16 words, carried for layout
 * compatibility; never applied on this target. */
typedef struct {
    unsigned int __bits[16];
} tinyc_sigset_t;

typedef struct ucontext {
    struct ucontext *uc_link;   /* 0 */
    stack_t uc_stack;           /* 4 */
    tinyc_sigset_t uc_sigmask;  /* 16 */
    /* Implementation fields (offsets shared with the JS
     * runtime; not program-visible state). */
    int __state;                /* 80: 0 empty, 1 armed, 2 finished, 3 stale */
    unsigned int __sp;          /* 84: saved stack pointer */
    int __chain;                /* 88: chain identity, assigned by the runtime */
    int __func;                 /* 92: table index of the makecontext function */
    int __argc;                 /* 96 */
    int __args[8];              /* 100..132 */
} ucontext_t;                   /* 132 */

int getcontext(ucontext_t *ucp);
int setcontext(const ucontext_t *ucp);
int swapcontext(ucontext_t *oucp, const ucontext_t *ucp);
void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...);

#ifdef __cplusplus
}
#endif

#endif /* _UCONTEXT_H */
