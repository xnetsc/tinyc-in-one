/* test-late-dylink.c - libtcc API host for the output-flavor
 * regression.  Replays the browser's TinycState.run sequence
 * (MEMORY output type at compile time, EXE at run time) against
 * minimal programs, in three modes; run-late-dylink.mjs checks
 * the outcomes.
 *
 * The output form is derived from the link's content, never
 * from a mode switch (round 21, user-settled): DLL (-shared)
 * is a side module; an executable is a dylink main module when
 * the link consumed an import library (a recorded needed unit)
 * or references a process-runtime entry point (the dlfcn and
 * pthread surfaces); anything else is a standalone raw module.
 *
 *   early     the standard sequence on a bare program: output
 *             must succeed as a standalone raw module.
 *   loader    the same sequence on a program that calls dlopen:
 *             output must succeed as a dylink main module.
 *   redecide  MEMORY at compile time, DLL at output time: the
 *             form may still be re-decided between main and
 *             side at output time (code generation only
 *             distinguishes loadable from standalone), so the
 *             output must succeed as a side module.
 *
 * Usage: test-late-dylink <mode> <outfile>
 *
 * Build (mirrors the wasm32-libtcc object flags in build.log):
 *   gcc -o tests/wasm32-libtcc.o -c build-src/libtcc.c \
 *       -DTCC_TARGET_WASM32 -DCONFIG_TCC_CROSSPREFIX='"wasm32-"' \
 *       -Ibuild-src -Wall -O2
 *   gcc -o tests/test-late-dylink tests/test-late-dylink.c \
 *       tests/wasm32-libtcc.o -Ibuild-src -lm -ldl -lpthread
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libtcc.h"

static const char *SRC = "int answer() { return 42; }";

/* A program that references a process-runtime entry point:
   the undefined dlopen makes the link a dylink main module
   under the content derivation.  The call never executes a
   real loader - the test instantiates with a stub. */
static const char *SRC_LOADER =
    "extern void *dlopen(const char *file, int flag);\n"
    "int answer() { (void)dlopen(0, 0); return 42; }\n";

int main(int argc, char **argv)
{
    TCCState *s;
    int rc;

    if (argc != 3) {
        fprintf(stderr, "usage: %s <early|redecide> <outfile>\n",
                argv[0]);
        return 2;
    }

    s = tcc_new();
    if (!s) { printf("FAIL: tcc_new\n"); return 1; }
    if (tcc_set_options(s, "-nostdlib") != 0) {
        printf("FAIL: -nostdlib\n"); return 1;
    }
    if (tcc_set_output_type(s, TCC_OUTPUT_MEMORY) != 0) {
        printf("FAIL: output MEMORY\n"); return 1;
    }
    if (tcc_compile_string(s,
            strcmp(argv[1], "loader") == 0 ? SRC_LOADER : SRC) != 0) {
        printf("FAIL: compile_string\n"); return 1;
    }
    if (strcmp(argv[1], "redecide") == 0) {
        if (tcc_set_output_type(s, TCC_OUTPUT_DLL) != 0) {
            printf("FAIL: output DLL\n"); return 1;
        }
    } else if (strcmp(argv[1], "early") == 0 ||
               strcmp(argv[1], "loader") == 0) {
        if (tcc_set_output_type(s, TCC_OUTPUT_EXE) != 0) {
            printf("FAIL: output EXE\n"); return 1;
        }
    } else {
        fprintf(stderr, "unknown mode %s\n", argv[1]);
        return 2;
    }
    rc = tcc_output_file(s, argv[2]);
    if (rc != 0) {
        printf("FAIL: output_file\n"); return 1;
    }
    printf("%s: output ok\n", argv[1]);
    return 0;
}
