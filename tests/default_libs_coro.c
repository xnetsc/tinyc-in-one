/* default_libs_coro.c - the bundled coroutine library
 * battery program: the ucontext surface (getcontext,
 * setcontext, makecontext, swapcontext) that libtinycoro
 * carries and the target C libraries provide.
 *
 * One source for every target, and only the four functions:
 * no platform conditionals anywhere.  The native battery
 * (tests/test_default_libs.sh) compiles it with no library
 * flag at all: on the linux-gnu and darwin targets the four
 * functions are the system C library's own, and on the
 * android and windows targets the bundled implementation
 * rides in libtcc1.a, which every program links.  The
 * wasm32 guest of this same source lives in
 * packages/browser/test-wasm-libs/guests/coro_ucontext.c and
 * links -ltinycoro, that target's ordinary library spelling.
 *
 * The exercised pattern is the fiber one the surface
 * supports: makecontext plus swapcontext, with uc_link
 * naming the context to enter when a prepared function
 * returns.  getcontext is exercised for its return value
 * and capture only; using a capture as a setjmp-style
 * re-entry point is the documented unsupported use (see
 * the ucontext.h headers), so no leg here depends on it.
 *
 * Checks, in order:
 *   - getcontext returns 0, twice on the same object;
 *   - three peer coroutines switch A -> B -> C -> A for
 *     three rounds, each verifying a stack canary of its
 *     own across every suspension (stacks do not trample);
 *   - a uc_link chain X -> Y -> Z -> main, with X entered
 *     through a makecontext argument;
 *   - one coroutine recursing 200 deep on its own stack,
 *     suspended at the bottom and resumed, proving the
 *     stack a context was given is the stack it runs on.
 * The transcript of emissions is compared whole at the end,
 * so the output is the same on every target.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

static int failures = 0;

static void check(int cond, const char *name)
{
    printf("%s %s\n", cond ? "ok" : "FAIL", name);
    if (!cond) failures++;
}

static char transcript[256];
static size_t tlen = 0;

static void emit(char c)
{
    if (tlen + 1 < sizeof(transcript)) {
        transcript[tlen++] = c;
        transcript[tlen] = '\0';
    }
}

/* ---------------- peer switching ---------------- */

static ucontext_t peer_ctx[3];
static ucontext_t peer_main;
static char peer_stack[3][65536];

static void peer_fn(int id)
{
    int round;
    for (round = 0; round < 3; round++) {
        /* A canary pattern in this coroutine's own stack
         * frame area: filled before the switch away and
         * verified after the resume.  A neighbouring stack
         * writing here, or a resume onto the wrong stack,
         * breaks the pattern. */
        unsigned char buf[512];
        int i, good = 1;
        for (i = 0; i < 512; i++)
            buf[i] = (unsigned char)(id * 37 + round * 11 + i);
        emit((char)('A' + id));
        if (round == 2 && id == 2)
            swapcontext(&peer_ctx[id], &peer_main);
        else
            swapcontext(&peer_ctx[id], &peer_ctx[(id + 1) % 3]);
        for (i = 0; i < 512; i++)
            if (buf[i] != (unsigned char)(id * 37 + round * 11 + i))
                good = 0;
        check(good, "peer canary");
    }
}

/* ---------------- uc_link chain ---------------- */

static ucontext_t link_main, link_x, link_y, link_z;
static char link_stack[3][32768];

static void link_z_fn(void)
{
    emit('z');
}

static void link_y_fn(void)
{
    emit('y');
}

static void link_x_fn(int arg)
{
    emit((char)('0' + arg));
    emit('x');
}

/* ---------------- deep stack ---------------- */

static ucontext_t deep_ctx, deep_main;
static char deep_stack[65536];
static long deep_sum = 0;

static long descend(int n)
{
    if (n == 0) {
        /* Suspend at the bottom of the recursion and let
         * main resume us: the 200 frames above this one are
         * live on this context's own stack throughout. */
        swapcontext(&deep_ctx, &deep_main);
        return 0;
    }
    return n + descend(n - 1);
}

static void deep_fn(void)
{
    deep_sum = descend(200);
    emit('D');
}

int main(void)
{
    ucontext_t scratch;
    int i;

    check(getcontext(&scratch) == 0, "getcontext returns 0");
    check(getcontext(&scratch) == 0, "getcontext again returns 0");

    /* Peers: A -> B -> C -> A, three rounds. */
    for (i = 0; i < 3; i++) {
        getcontext(&peer_ctx[i]);
        peer_ctx[i].uc_stack.ss_sp = peer_stack[i];
        peer_ctx[i].uc_stack.ss_size = sizeof(peer_stack[i]);
        peer_ctx[i].uc_link = NULL;
        makecontext(&peer_ctx[i], (void (*)(void))peer_fn, 1, i);
    }
    swapcontext(&peer_main, &peer_ctx[0]);
    check(strcmp(transcript, "ABCABCABC") == 0, "peer transcript");

    /* The uc_link chain: X (with argument 7) returns into Y,
     * Y into Z, Z into main. */
    getcontext(&link_x);
    link_x.uc_stack.ss_sp = link_stack[0];
    link_x.uc_stack.ss_size = sizeof(link_stack[0]);
    link_x.uc_link = &link_y;
    makecontext(&link_x, (void (*)(void))link_x_fn, 1, 7);
    getcontext(&link_y);
    link_y.uc_stack.ss_sp = link_stack[1];
    link_y.uc_stack.ss_size = sizeof(link_stack[1]);
    link_y.uc_link = &link_z;
    makecontext(&link_y, (void (*)(void))link_y_fn, 0);
    getcontext(&link_z);
    link_z.uc_stack.ss_sp = link_stack[2];
    link_z.uc_stack.ss_size = sizeof(link_stack[2]);
    link_z.uc_link = &link_main;
    makecontext(&link_z, (void (*)(void))link_z_fn, 0);
    swapcontext(&link_main, &link_x);
    check(strcmp(transcript, "ABCABCABC7xyz") == 0, "link transcript");

    /* Deep recursion on the context's own stack, suspended
     * at the bottom. */
    getcontext(&deep_ctx);
    deep_ctx.uc_stack.ss_sp = deep_stack;
    deep_ctx.uc_stack.ss_size = sizeof(deep_stack);
    deep_ctx.uc_link = &deep_main;
    makecontext(&deep_ctx, (void (*)(void))deep_fn, 0);
    swapcontext(&deep_main, &deep_ctx);
    /* The coroutine is parked at the bottom of descend();
     * switch back so it can unwind and finish into
     * deep_main through its uc_link. */
    swapcontext(&deep_main, &deep_ctx);
    check(deep_sum == 20100, "deep sum");
    check(strcmp(transcript, "ABCABCABC7xyzD") == 0, "full transcript");

    printf("done: %d failures\n", failures);
    return failures;
}
