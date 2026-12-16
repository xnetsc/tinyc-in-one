/* default_libs_coro_negative.c - the negative battery for
 * the bundled coroutine library: the one use of the
 * ucontext surface the bundled implementations refuse.
 *
 * A context captured by getcontext denotes the live call
 * chain that captured it.  Using that capture as a
 * setjmp-style re-entry point - setcontext or swapcontext
 * to the context of the chain that is already running - is
 * the documented unsupported use (see the ucontext.h
 * headers): the call must fail with the surface's named
 * error, never jump.  Each case below performs one such
 * call and must not return; the runner
 * (tests/windows/run_windows_default_libs.sh) checks that
 * the process dies with the named error in its output.
 * The case is selected by argv[1].
 *
 * This program is run on the windows target, whose bundled
 * implementation carries the refusal in its switch path;
 * the positive battery (tests/default_libs_coro.c) covers
 * the supported makecontext plus swapcontext pattern.
 */
#include <stdio.h>
#include <stdlib.h>
#include <ucontext.h>

static ucontext_t g, o;

int main(int argc, char **argv)
{
    int which = argc > 1 ? atoi(argv[1]) : 1;
    if (which == 1) {
        getcontext(&g);
        printf("about to setcontext to the running chain's capture\n");
        fflush(stdout);
        setcontext(&g);
        printf("FAIL: setcontext returned\n");
        return 1;
    }
    if (which == 2) {
        getcontext(&g);
        printf("about to swapcontext to the running chain's capture\n");
        fflush(stdout);
        swapcontext(&o, &g);
        printf("FAIL: swapcontext returned\n");
        return 1;
    }
    printf("FAIL: unknown case\n");
    return 1;
}
