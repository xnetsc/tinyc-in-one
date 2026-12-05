/* Sysroot view probe: enumerate what this product's world
 * shows under /sysroot, and which compiler-environment files
 * it can open. A clean product world shows only the
 * product's own runtime units there (a shipped bundle: none
 * in its file space at all — its units live in the loader's
 * registry, which the case page dumps separately).
 * (dirent.h is not in the shipped header set; the
 * declarations below match the shim layer's dirent layout:
 * d_ino, d_reclen, d_namlen, then a pointer to the name.)
 * Each report line is composed in a buffer and printed with
 * one printf, so the runner reads whole lines. */
#include <stdio.h>
#include <errno.h>

struct tinyc_dirent {
  unsigned int d_ino;
  unsigned short d_reclen;
  unsigned short d_namlen;
  char *d_name;
};
typedef void DIR;
DIR *opendir(const char *);
struct tinyc_dirent *readdir(DIR *);
int closedir(DIR *);

#ifdef USE_A
extern int a_value(void);
#endif

static void list(const char *path) {
  char line[1024];
  int off = snprintf(line, sizeof(line), "DIR %s : ", path);
  DIR *d = opendir(path);
  if (!d) {
    printf("%sFAIL errno=%d\n", line, errno);
    return;
  }
  struct tinyc_dirent *e;
  int n = 0;
  while ((e = readdir(d)) != NULL) {
    off += snprintf(line + off, sizeof(line) - (size_t)off,
                    "%s%s", n ? "," : "", e->d_name);
    n++;
  }
  closedir(d);
  printf("%s (%d entries)\n", line, n);
}

static void probe(const char *path) {
  FILE *f = fopen(path, "rb");
  printf("OPEN %s : %s\n", path, f ? "OK" : "FAIL");
  if (f) fclose(f);
}

int main(void) {
#ifdef USE_A
  printf("a_value: %d\n", a_value());
#endif
  list("/");
  list("/sysroot");
  list("/sysroot/lib");
  list("/sysroot/include");
  probe("/sysroot/include/stdio.h");
  probe("/sysroot/lib/libcurl.a");
  probe("/sysroot/lib/libtcc1.a");
  probe("/sysroot/.tinyc-sysroot-stamp");
  probe("/sysroot/lib/libtcc1.tinyc.js");
  probe("/sysroot/lib/liba.tinyc.js");
  printf("probe done\n");
  return 0;
}
