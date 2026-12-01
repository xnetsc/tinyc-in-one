/* test-stacksize-main.c - a dylink main module (it references
   dlopen, so the output form is a dylink main unit) whose run
   only proves the unit loads and executes; the point of the
   test is the stack_size recorded in the unit's metadata. */
#include <dlfcn.h>
int puts(const char *s);
int main(void)
{
    void *h = dlopen("nonexistent.wasm", 0);
    if (h) {
        puts("STACKSIZE-MAIN: unexpected dlopen success");
        return 1;
    }
    puts("STACKSIZE-MAIN: PASS");
    return 0;
}
