/* A side library whose only job is file work: it writes a
 * file through stdio, reads it back, and returns the length
 * of what it read. It exists for the dlfile case: a main
 * program with no file reference of its own dlopens this
 * library, and the run proves the file machinery the main's
 * bundle carries (it must carry it — dlopen capability
 * counts as a file reference) serves the library's calls. */
#include <stdio.h>

int fileprobe(void) {
  FILE *f = fopen("/probe.txt", "w");
  if (!f) return -1;
  fputs("probe-134", f);
  fclose(f);
  f = fopen("/probe.txt", "r");
  if (!f) return -2;
  char buf[32] = {0};
  char *got = fgets(buf, sizeof buf, f);
  fclose(f);
  if (!got) return -3;
  int n = 0;
  while (buf[n]) n++;
  return n;
}
