/* test-static-inline-dymain.c - dylink main module: dlopens the
 * two-unit side module and checks that each unit's exported
 * callers reach that unit's own static inline helper, directly
 * and through its initialised function pointer. */
#include <dlfcn.h>
int puts(const char *s);
typedef int (*intfn)(int);
typedef int (*voidfn)(void);
int main(void)
{
    void *h = dlopen("libsi.wasm", RTLD_NOW | RTLD_LOCAL);
    intfn a, b, fa, fb;
    voidfn oka, okb;
    if (!h) { puts("FAIL: dlopen libsi"); return 1; }
    a = (intfn)dlsym(h, "si_side_a");
    b = (intfn)dlsym(h, "si_side_b");
    fa = (intfn)dlsym(h, "si_side_fp_a");
    fb = (intfn)dlsym(h, "si_side_fp_b");
    oka = (voidfn)dlsym(h, "si_side_fp_ok_a");
    okb = (voidfn)dlsym(h, "si_side_fp_ok_b");
    if (!a || !b || !fa || !fb || !oka || !okb) { puts("FAIL: dlsym"); return 2; }
    if (a(1) != 20) { puts("FAIL: side a helper"); return 3; }
    if (b(1) != 400) { puts("FAIL: side b helper"); return 4; }
    if (fa(1) != 20) { puts("FAIL: side a fp"); return 5; }
    if (fb(1) != 400) { puts("FAIL: side b fp"); return 6; }
    if (!oka()) { puts("FAIL: side a fp identity"); return 7; }
    if (!okb()) { puts("FAIL: side b fp identity"); return 8; }
    puts("DYSI-RESULT: PASS");
    return 0;
}
