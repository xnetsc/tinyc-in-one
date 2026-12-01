/* test-g-refusal.c - libtcc API host for the -g regression.
 *
 * The wasm writer has no debug section model, so -g is refused by
 * name at option time (patch 34 in patches/apply-patches.py).  The
 * refusal must be complete: it resets do_debug and the error count,
 * so the very state that was refused can compile immediately after,
 * and later states in the same process are unaffected.  Before the
 * fix, the same option-after-output-type order left the debug state
 * uncreated (tccelf_new only creates it when -g precedes the first
 * tcc_set_output_type) and the first -g compile dereferenced NULL
 * state in tcc_debug_start - a trap that wedged the whole compiler
 * module instance in the browser package.
 *
 * Scenarios (output type is always set BEFORE the options - the
 * order that used to break):
 *   g        set_options("-g") refuses; the SAME state then
 *            compiles a plain program and outputs it (g-plain.wasm,
 *            checked by run-g-refusal.mjs).
 *   g1/g2/   the other -g forms refuse too.
 *   gdwarf/
 *   gstabs
 *   g0       -g0 requests no debug info: accepted, compiles, outputs.
 *   plain    a fresh state after all the refusals compiles fine.
 *
 * Build (same flags as tests/test-two-states.c):
 *   gcc -o tests/test-g-refusal tests/test-g-refusal.c \
 *       tests/wasm32-libtcc.o -Ibuild-src -lm -ldl -lpthread
 */
#include <stdio.h>
#include <string.h>
#include "libtcc.h"

static int failures;

static void check(const char *name, int cond)
{
    printf("%s: %s\n", cond ? "PASS" : "FAIL", name);
    if (!cond)
        failures++;
}

/* state with the output type set first, then the given options.
   Returns the set_options result; on success also compiles src. */
static TCCState *state_with_opts(const char *opts, int *orc, int *crc)
{
    TCCState *s = tcc_new();
    if (!s) { printf("FAIL: tcc_new\n"); failures++; return NULL; }
    tcc_set_output_type(s, TCC_OUTPUT_MEMORY);
    *orc = tcc_set_options(s, opts);
    *crc = -99;
    if (*orc == 0)
        *crc = tcc_compile_string(s, "int probe_main() { return 42; }\n");
    return s;
}

static void output_and_delete(TCCState *s, const char *path, const char *name)
{
    char buf[128];
    tcc_set_output_type(s, TCC_OUTPUT_EXE);
    snprintf(buf, sizeof buf, "%s output", name);
    check(buf, tcc_output_file(s, path) == 0);
    tcc_delete(s);
}

int main(void)
{
    int orc, crc;
    TCCState *s;

    /* -g refuses by name; the same state must stay fully usable */
    s = state_with_opts("-g -nostdlib", &orc, &crc);
    check("-g refused at set_options", orc == -1);
    if (s) {
        crc = tcc_compile_string(s, "int probe_main() { return 42; }\n");
        check("same state compiles after the -g refusal", crc == 0);
        output_and_delete(s, "tests/g-plain.wasm", "same state");
    }

    /* every other -g form refuses too */
    {
        static const char *const forms[] = {
            "-g1 -nostdlib", "-g2 -nostdlib", "-g3 -nostdlib",
            "-gdwarf -nostdlib", "-gdwarf5 -nostdlib",
            "-gstabs -nostdlib",
        };
        unsigned i;
        for (i = 0; i < sizeof forms / sizeof *forms; i++) {
            char buf[128];
            snprintf(buf, sizeof buf, "%s refused", forms[i]);
            s = state_with_opts(forms[i], &orc, &crc);
            check(buf, orc == -1);
            if (s)
                tcc_delete(s);
        }
    }

    /* -g0 requests no debug info: accepted and works */
    s = state_with_opts("-g0 -nostdlib", &orc, &crc);
    check("-g0 accepted", orc == 0);
    check("-g0 compiles", crc == 0);
    if (s)
        output_and_delete(s, "tests/g-g0.wasm", "-g0");

    /* a fresh state after all the refusals compiles fine */
    s = state_with_opts("-nostdlib", &orc, &crc);
    check("plain state after refusals compiles", orc == 0 && crc == 0);
    if (s)
        output_and_delete(s, "tests/g-after.wasm", "plain");

    printf(failures ? "test-g-refusal: %d failure(s)\n"
                    : "test-g-refusal: all checks passed\n", failures);
    return failures != 0;
}
