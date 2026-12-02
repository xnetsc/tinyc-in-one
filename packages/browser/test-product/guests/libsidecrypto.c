/* A user side library that itself depends on a toolchain
 * library: it computes SHA-256 with the mbedTLS crypto unit
 * (linked -lmbedcrypto), so its own needed list names the
 * toolchain's mbedTLS unit. A product that reaches this
 * library — through its needed list or through dlopen — must
 * carry that unit inside the product file; this library
 * itself stays a side file beside the product. */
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
