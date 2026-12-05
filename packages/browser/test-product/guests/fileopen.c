/* File-open product guest (round 133): opens a file that
 * is not in its file space, twice — and does nothing else:
 * no dlopen, no dylink link, no process feature of any
 * kind. The file-open import alone classifies the product's
 * export into the process form, whose file space resolves a
 * read miss against the product's directory (over http as a
 * fetch, on a file:// page as a script-form payload); the
 * second open reads the written-back local copy. The
 * runner asserts the contents, the per-mode load counts,
 * and — on the http leg — that the server was hit once;
 * the builder asserts the bundle's runtime form. */
#include <stdio.h>
#include <string.h>

int main(void) {
  char buf[128];
  int i;
  for (i = 0; i < 2; i++) {
    FILE *f = fopen("/fo-data.js", "r");
    size_t n;
    if (!f) {
      printf("fo open %d: failed\n", i);
      return 1;
    }
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    printf("fo read %d: %s\n", i, buf);
  }
  return 0;
}
