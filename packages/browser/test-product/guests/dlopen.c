/* The run-time surface case: unlike a needed entry (which
 * the loader resolves before main), this program opens a
 * user side library itself, by name, while it runs, takes a
 * function from it with dlsym and calls it. A library that
 * is not there must fail the C way — a null handle and a
 * dlerror string — not crash the run. */
#include <stdio.h>
#include <dlfcn.h>

int main(void) {
  void *h = dlopen("libanswer", RTLD_NOW);
  if (!h) {
    printf("dlopen failed: %s\n", dlerror());
    return 1;
  }
  int (*answer_fn)(void) = (int (*)(void))dlsym(h, "answer");
  if (!answer_fn) {
    printf("dlsym failed: %s\n", dlerror());
    return 1;
  }
  printf("dlopen answer: %d\n", answer_fn());

  void *bad = dlopen("libnosuch", RTLD_NOW);
  if (bad) {
    printf("dlopen missing: unexpectedly succeeded\n");
    return 1;
  }
  const char *err = dlerror();
  printf("dlopen missing: %s\n", err ? "error reported" : "no error string");
  return err ? 0 : 1;
}
