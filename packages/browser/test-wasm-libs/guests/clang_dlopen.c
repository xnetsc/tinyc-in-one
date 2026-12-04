/* A guest main dlopens a clang/wasi side module by name and
 * drives it through dlsym, the way any guest reaches a library:
 * the module is a bare .wasm file (fixtures/clang/), loaded by
 * the same loader path as a unit. Function exports are called
 * through their dlsym addresses; the data export is read and
 * written through its address, and the module's own accessor
 * must agree — the address the loader reports for the data
 * export is the module's real address in the shared memory. */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include "guest_check.h"

typedef int (*add_fn)(int, int);
typedef int (*get_fn)(void);

int main(void) {
  void *h = dlopen("libclangcalc.wasm", RTLD_NOW);
  CK("clang_dlopen", h != NULL);
  if (!h) { printf("dlerror: %s\n", dlerror()); DONE(); }

  add_fn add = (add_fn)(uintptr_t)dlsym(h, "calc_add");
  get_fn get = (get_fn)(uintptr_t)dlsym(h, "calc_counter");
  int *counter = (int *)(uintptr_t)dlsym(h, "clang_counter");
  CK("clang_syms", add != NULL && get != NULL && counter != NULL);
  if (add && get && counter) {
    CK("clang_add", add(19, 3) == 42);
    CK("clang_counter_init", get() == 7 && *counter == 7);
    *counter = 1234;
    CK("clang_counter_write", get() == 1234);
  }
  CK("clang_dlclose", dlclose(h) == 0);
  DONE();
}
