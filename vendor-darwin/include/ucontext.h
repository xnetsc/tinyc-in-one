/* ucontext.h - user context routines, Darwin.
 *
 * Written for this package from the XSI ucontext requirements:
 * the structure lives in <sys/ucontext.h>, and this header
 * declares the four context routines.  On both darwin
 * targets the routines are the package's bundled
 * implementation in libtcc1.a (libs-config/coro/
 * ucontext_darwin.c): the platform's own routines keep the
 * machine context in storage trailing the public fields of
 * ucontext_t, which an ordinarily compiled program does not
 * have, so they cannot serve as this surface here.
 */

#ifndef _TINYC_DARWIN_UCONTEXT_H
#define _TINYC_DARWIN_UCONTEXT_H

#include <sys/ucontext.h>

int getcontext(ucontext_t *ucp);
void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...);
int setcontext(const ucontext_t *ucp);
int swapcontext(ucontext_t *oucp, const ucontext_t *ucp);

#endif /* _TINYC_DARWIN_UCONTEXT_H */
