#pragma once

/**
 * @file ucontext.h
 * @brief Historical alternative to `<sys/ucontext.h>`.
 *
 * New code should use `<sys/ucontext.h>` directly.
 */

#include <sys/cdefs.h>
#include <sys/ucontext.h>

__BEGIN_DECLS

/*
 * The four context-switching functions.  Bionic itself does not
 * provide them (the NDK headers declare none and the system libc
 * exports none), so tinyc's bundled coroutine library
 * (libtinycoro, also linked in through libtcc1) implements them;
 * the declarations live here so a program including <ucontext.h>
 * sees the same surface as on the glibc and darwin targets.
 * getcontext records the running context so a later swapcontext
 * can switch back to it; using it as a setjmp-style re-entry
 * point (setcontext to the context of the chain that is already
 * running) is not supported and fails with a named error.  The
 * supported pattern is makecontext plus swapcontext, with
 * uc_link naming the context to enter when a prepared function
 * returns.
 */
int getcontext(ucontext_t* __ucp);
int setcontext(const ucontext_t* __ucp);
int swapcontext(ucontext_t* __oucp, const ucontext_t* __ucp);
void makecontext(ucontext_t* __ucp, void (*__func)(void), int __argc, ...);

__END_DECLS
