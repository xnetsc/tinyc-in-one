/* A user side library that itself depends on the toolchain:
 * it computes SHA-256 with the mbedTLS crypto archive (linked
 * -lmbedcrypto, statically absorbed into its body), and its
 * complete side file carries the toolchain units of its
 * closure — the libtcc1 unit's registration ahead of its own,
 * under the same rule a main product's bundle follows. A
 * product that reaches this library — through its needed list
 * or through dlopen — embeds nothing for it; the library
 * stays a side file beside the product. */
#include <mbedtls/sha256.h>

void sidecrypto_sha256_abc(char *out_hex) {
  unsigned char digest[32];
  static const char hexd[] = "0123456789abcdef";
  mbedtls_sha256((const unsigned char *)"abc", 3, digest, 0);
  for (int i = 0; i < 32; i++) {
    out_hex[2 * i] = hexd[digest[i] >> 4];
    out_hex[2 * i + 1] = hexd[digest[i] & 15];
  }
  out_hex[64] = '\0';
}
