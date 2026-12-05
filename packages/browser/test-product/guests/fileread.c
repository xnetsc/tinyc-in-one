/* Read-through product guest (round 131): opens a file
 * that is not in its file space, twice. The first open
 * retrieves it from the product's directory (over http as a
 * fetch, on a file:// page as a script-form payload); the
 * second open reads the written-back local copy. The
 * runner asserts the contents, the per-mode load counts,
 * and — on the http leg — that the server was hit once.
 * The dlopen call only keeps the executable in the dylink
 * form (the same device as dualmain.c), so this case
 * covers the read-through in the dylink posture;
 * fileopen.c covers the plain posture, which the export
 * classifies into the process form on the file-open
 * import alone. */
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>

int main(void) {
  char buf[128];
  int i;
  (void)dlopen("libnosuch", 0);
  for (i = 0; i < 2; i++) {
    FILE *f = fopen("/rt-data.js", "r");
    size_t n;
    if (!f) {
      printf("rt open %d: failed\n", i);
      return 1;
    }
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    printf("rt read %d: %s\n", i, buf);
  }
  return 0;
}
