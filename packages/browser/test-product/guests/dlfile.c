/* The dynamic-loading posture case (round 134): this main
 * references no file interface at all — printf and dlopen
 * only — but it can dlopen, so libraries it loads at run
 * time may use files freely. Its bundle must therefore
 * carry the complete file machinery, and the dlopened
 * libfileprobe's stdio file work must succeed. */
#include <stdio.h>
#include <dlfcn.h>

int main(void) {
  void *h = dlopen("libfileprobe", RTLD_NOW);
  if (!h) {
    printf("dlopen failed: %s\n", dlerror());
    return 1;
  }
  int (*probe_fn)(void) = (int (*)(void))dlsym(h, "fileprobe");
  if (!probe_fn) {
    printf("dlsym failed: %s\n", dlerror());
    return 1;
  }
  printf("dlfile probe: %d\n", probe_fn());
  return 0;
}
