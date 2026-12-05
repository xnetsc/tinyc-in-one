/* Guest file read-through checks (round 131): the env stdio
 * layer over a process file space that starts out holding
 * none of these files. The host serves rt-data.txt (content
 * "remote-data-content") and rt-local.txt (a different body,
 * "served-remote-content") from the process's base directory,
 * and counts its hits per name; the suite asserts the counts
 * on the host side. */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include "guest_check.h"

static int read_all(const char *path, char *buf, size_t cap) {
  FILE *f = fopen(path, "r");
  if (!f) return -1;
  size_t n = fread(buf, 1, cap - 1, f);
  fclose(f);
  buf[n] = '\0';
  return (int)n;
}

int main(void) {
  char buf[128];
  /* Retrieved on the first open; the second open reads the
   * written-back local copy (host asserts exactly one hit). */
  CK("first read retrieves",
     read_all("/rt-data.txt", buf, sizeof buf) >= 0 &&
     strcmp(buf, "remote-data-content") == 0);
  CK("second read is the cached copy",
     read_all("/rt-data.txt", buf, sizeof buf) >= 0 &&
     strcmp(buf, "remote-data-content") == 0);
  /* A file the guest itself wrote is read locally, even
   * though the host serves a different body under this name
   * (host asserts zero hits for it). */
  FILE *w = fopen("/rt-local.txt", "w");
  CK("local write opens", w != NULL);
  if (w) { fputs("guest-local", w); fclose(w); }
  CK("local file wins",
     read_all("/rt-local.txt", buf, sizeof buf) >= 0 &&
     strcmp(buf, "guest-local") == 0);
  /* A name the host does not serve: ENOENT, no content. */
  errno = 0;
  FILE *missing = fopen("/rt-absent.txt", "r");
  CK("absent file fails with ENOENT", missing == NULL && errno == ENOENT);
  /* A write open retrieves nothing, and what it wrote is
   * what later reads see (host asserts the hit count for
   * rt-data.txt is still one). */
  FILE *w2 = fopen("/rt-data.txt", "w");
  CK("write open", w2 != NULL);
  if (w2) { fputs("guest-wrote", w2); fclose(w2); }
  CK("written content reads back",
     read_all("/rt-data.txt", buf, sizeof buf) >= 0 &&
     strcmp(buf, "guest-wrote") == 0);
  DONE();
}
