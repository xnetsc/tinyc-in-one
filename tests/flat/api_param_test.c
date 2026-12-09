/* Parameter battery, API side, for a cpu-only (none) target.
 *
 * The parameter discipline is one ledger across three entry
 * points - the command line, tcc_set_options() strings and the
 * libtcc setter functions - so the refusals the command line
 * produces must be the same ones an API caller meets.  This
 * program links a libtcc built with the none target's defines
 * (the build is done by run_flat_param_tests.sh) and checks:
 *
 *   - tcc_set_options() refuses the (b)-class spellings by name;
 *   - tcc_add_symbol() refuses to register a host address;
 *   - tcc_run() / tcc_relocate() refuse in-memory execution;
 *   - a DLL output type is refused at tcc_output_file() with
 *     the -shared text, exactly as on the command line;
 *   - -g is refused at tcc_output_file() for executable output;
 *   - the positive path works: a state that sets an include
 *     path and an output type and compiles a file produces a
 *     flat image (the script runs it under the loader harness).
 *
 *   api_param_test <paraminc-dir> <param_inc.c> <out-image>
 *
 * Exit status 0 iff every check passes. */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "libtcc.h"

static char errbuf[2048];
static int nfail;

static void capture_error(void *opaque, const char *msg)
{
    (void)opaque;
    strncat(errbuf, msg, sizeof(errbuf) - strlen(errbuf) - 1);
    strncat(errbuf, "\n", sizeof(errbuf) - strlen(errbuf) - 1);
}

static TCCState *fresh(void)
{
    TCCState *s = tcc_new();
    if (!s) {
        fprintf(stderr, "tcc_new failed\n");
        exit(2);
    }
    errbuf[0] = '\0';
    tcc_set_error_func(s, NULL, capture_error);
    return s;
}

static void expect_refusal(const char *what, int ret, const char *needle)
{
    if (ret >= 0) {
        printf("FAIL: %s: unexpectedly succeeded\n", what);
        nfail++;
    } else if (!strstr(errbuf, needle)) {
        printf("FAIL: %s: error does not name '%s': %s", what, needle,
               errbuf);
        nfail++;
    } else {
        printf("ok: %s refused with '%s'\n", what, needle);
    }
}

int main(int argc, char **argv)
{
    TCCState *s;
    int ret;

    if (argc != 4) {
        fprintf(stderr, "usage: api_param_test <paraminc-dir> "
                        "<param_inc.c> <out-image>\n");
        return 2;
    }

    /* (b)-class spellings through tcc_set_options() */
    s = fresh();
    ret = tcc_set_options(s, "-rdynamic");
    expect_refusal("tcc_set_options(-rdynamic)", ret, "-rdynamic");
    tcc_delete(s);

    s = fresh();
    ret = tcc_set_options(s, "-Wl,-rpath=/x");
    expect_refusal("tcc_set_options(-Wl,-rpath=/x)", ret, "-Wl,-rpath");
    tcc_delete(s);

    s = fresh();
    ret = tcc_set_options(s, "-Wl,-stack=1048576");
    expect_refusal("tcc_set_options(-Wl,-stack=1048576)", ret,
                   "-Wl,-stack");
    tcc_delete(s);

    s = fresh();
    ret = tcc_set_options(s, "-pthread");
    expect_refusal("tcc_set_options(-pthread)", ret, "-pthread");
    tcc_delete(s);

    s = fresh();
    ret = tcc_set_options(s, "-ftest-coverage");
    expect_refusal("tcc_set_options(-ftest-coverage)", ret,
                   "-ftest-coverage");
    tcc_delete(s);

    /* host symbols cannot be registered for a flat image */
    s = fresh();
    ret = tcc_add_symbol(s, "param_host_fn", (const void *)0x1234);
    expect_refusal("tcc_add_symbol", ret, "tcc_add_symbol");
    tcc_delete(s);

    /* in-memory execution does not exist on this target */
    s = fresh();
    ret = tcc_run(s, 0, NULL);
    expect_refusal("tcc_run", ret, "tcc_run");
    tcc_delete(s);

    s = fresh();
    ret = tcc_relocate(s);
    expect_refusal("tcc_relocate", ret, "tcc_relocate");
    tcc_delete(s);

    /* a DLL output type meets the -shared refusal at output */
    s = fresh();
    tcc_set_output_type(s, TCC_OUTPUT_DLL);
    tcc_compile_string(s, "int main(void) { return 0; }");
    errbuf[0] = '\0';
    ret = tcc_output_file(s, "/dev/null");
    expect_refusal("TCC_OUTPUT_DLL output", ret,
                   "-shared is not supported");
    tcc_delete(s);

    /* -g is refused when the output is a flat executable */
    s = fresh();
    ret = tcc_set_options(s, "-g");
    if (ret < 0) {
        printf("FAIL: -g alone was refused at parse time: %s", errbuf);
        nfail++;
    }
    tcc_set_output_type(s, TCC_OUTPUT_EXE);
    tcc_compile_string(s, "int main(void) { return 0; }");
    errbuf[0] = '\0';
    ret = tcc_output_file(s, "/dev/null");
    expect_refusal("-g executable output", ret, "-g is not supported");
    tcc_delete(s);

    /* the positive path: setters, a file, a flat image out */
    s = fresh();
    if (tcc_add_include_path(s, argv[1]) < 0 ||
        tcc_set_output_type(s, TCC_OUTPUT_EXE) < 0 ||
        tcc_add_file(s, argv[2]) < 0 ||
        tcc_output_file(s, argv[3]) < 0) {
        printf("FAIL: positive API path failed: %s", errbuf);
        nfail++;
    } else {
        printf("ok: positive API path produced a flat image\n");
    }
    tcc_delete(s);

    if (nfail) {
        printf("api param test: %d failure(s)\n", nfail);
        return 1;
    }
    printf("api param test: all passed\n");
    return 0;
}
