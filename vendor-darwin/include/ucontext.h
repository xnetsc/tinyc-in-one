/* ucontext.h - user context routines, Darwin.
 *
 * Written for this package from the XSI ucontext requirements:
 * the structure lives in <sys/ucontext.h>, and this header
 * declares the four context routines: on x86_64 the
 * platform's own (long deprecated on the platform, still
 * exported by libSystem), on arm64 the package's bundled
 * implementation in libtcc1.a (libs-config/coro/
 * ucontext_darwin_arm64.c).
 */

#ifndef _TINYC_DARWIN_UCONTEXT_H
#define _TINYC_DARWIN_UCONTEXT_H

#include <sys/ucontext.h>

int getcontext(ucontext_t *ucp);
void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...);
int setcontext(const ucontext_t *ucp);
int swapcontext(ucontext_t *oucp, const ucontext_t *ucp);

#endif /* _TINYC_DARWIN_UCONTEXT_H */
