/* test-deadlit-driver.c - dylink main module (the default
   output form): dlopen the side module built from
   test-deadlit.c and run its main; the side module is built
   with -shared. */
#include <dlfcn.h>
int puts(const char *s);
typedef int (*intfn)(void);
int main(void)
{
    void *h = dlopen("libdeadlit.wasm", RTLD_NOW | RTLD_LOCAL);
    intfn run;
    int rc;
    if (!h) { puts("FAIL: dlopen libdeadlit"); return 1; }
    run = (intfn)dlsym(h, "main");
    if (!run) { puts("FAIL: dlsym main"); return 2; }
    rc = run();
    return rc;
}
