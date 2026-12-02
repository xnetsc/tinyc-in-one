/* The two-level dlopen case: this program opens a user side
 * library by name while it runs, and the library itself
 * depends on a toolchain unit (the mbedTLS unit, through
 * -lmbedcrypto). No needed list of the product's own names
 * the library, so the export learns the library's
 * dependencies from the sideModules declaration and bundles
 * the toolchain unit; the library stays a side file. A
 * library that is not there fails the C way — a null handle
 * and a dlerror string — exactly as a plain dlopen does. */
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>

int main(void) {
  void *h = dlopen("libsidecrypto", RTLD_NOW);
  if (!h) {
    printf("dlopen failed: %s\n", dlerror());
    return 1;
  }
  void (*digest_fn)(char *) =
    (void (*)(char *))dlsym(h, "sidecrypto_sha256_abc");
  if (!digest_fn) {
    printf("dlsym failed: %s\n", dlerror());
    return 1;
  }
  char hex[65];
  digest_fn(hex);
  printf("dlchain sha256: %s\n", hex);
  return strcmp(hex,
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
    == 0 ? 0 : 1;
}
