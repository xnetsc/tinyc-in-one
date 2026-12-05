/* The two-level linked chain: this program links a user side
 * library that itself depends on the toolchain (the crypto
 * archive, statically linked into it, and the toolchain units
 * its complete side file carries). The product's needed list
 * names the library; the library's
 * complete side file — carrying its own toolchain closure —
 * sits beside the product, and the runtime loads it from the
 * product's directory. The directory the product runs from
 * holds the product, the page and the side file. */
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
