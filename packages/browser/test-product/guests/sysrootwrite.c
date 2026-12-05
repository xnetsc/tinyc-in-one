/* Sysroot write probe: a guest write under /sysroot must
 * read back within the run but never land in the shared
 * store (the builder checks the store afterwards); a write
 * outside /sysroot lands as usual. */
#include <stdio.h>
#include <string.h>

static void wr(const char *path, const char *text) {
  FILE *f = fopen(path, "wb");
  printf("WRITE %s : %s\n", path, f ? "OK" : "FAIL");
  if (f) { fwrite(text, 1, strlen(text), f); fclose(f); }
}

static void rd(const char *path) {
  char buf[64] = {0};
  FILE *f = fopen(path, "rb");
  printf("READBACK %s : ", path);
  if (!f) { printf("FAIL\n"); return; }
  size_t n = fread(buf, 1, sizeof(buf) - 1, f);
  fclose(f);
  printf("OK %.*s\n", (int)n, buf);
}

int main(void) {
  wr("/sysroot/lib/evil.tinyc.js", "planted-by-guest");
  rd("/sysroot/lib/evil.tinyc.js");
  wr("/work-note.txt", "guest-note");
  rd("/work-note.txt");
  printf("write probe done\n");
  return 0;
}
