/* The two-level linked chain through a toolchain unit: this
 * program links a user side library whose own needed list
 * names the toolchain's mbedTLS unit. The export reads the
 * side module's unit file from beside the product in the
 * virtual FS — no export option names it — and bundles the
 * toolchain unit; the directory the product runs from holds
 * the product, the page and the side file, nothing from the
 * toolchain. */
#include <stdio.h>
#include <string.h>

extern void sidecrypto_sha256_abc(char *out_hex);

int main(void) {
  char hex[65];
  sidecrypto_sha256_abc(hex);
  printf("chaincrypto sha256: %s\n", hex);
  return strcmp(hex,
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
    == 0 ? 0 : 1;
}
