/* The mbedTLS crypto unit exercised against published
 * known answers: AES-256 (FIPS-197), SHA-256 and
 * HMAC-SHA-256 (RFC 4231 test case 1). The guest links
 * -lmbedcrypto; its unit is one of the toolchain units the
 * runnable JS form bundles, so this program's directory
 * holds the product file alone. */
#include <stdio.h>
#include <string.h>
#include <mbedtls/aes.h>
#include <mbedtls/sha256.h>
#include <mbedtls/md.h>

static int failures = 0;
static void report(const char *name, int ok) {
  printf("%s: %s\n", name, ok ? "ok" : "FAIL");
  if (!ok) failures++;
}

static int hex_eq(const unsigned char *got, const char *want_hex,
                  size_t len) {
  for (size_t i = 0; i < len; i++) {
    unsigned int v;
    if (sscanf(want_hex + 2 * i, "%2x", &v) != 1) return 0;
    if (got[i] != (unsigned char)v) return 0;
  }
  return 1;
}

int main(void) {
  /* AES-256 ECB, FIPS-197 appendix C.3 */
  static const unsigned char key[32] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
  };
  static const unsigned char plain[16] = {
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
    0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff,
  };
  unsigned char out[16];
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  int aes_ok = mbedtls_aes_setkey_enc(&aes, key, 256) == 0 &&
    mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_ENCRYPT, plain, out) == 0 &&
    hex_eq(out, "8ea2b7ca516745bfeafc49904b496089", 16);
  mbedtls_aes_free(&aes);
  report("aes", aes_ok);

  unsigned char digest[32];
  int sha_ok = mbedtls_sha256((const unsigned char *)"abc", 3,
                               digest, 0) == 0 &&
    hex_eq(digest,
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
      32);
  report("sha256", sha_ok);

  unsigned char hkey[20];
  unsigned char hmac[32];
  memset(hkey, 0x0b, sizeof(hkey));
  const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  int hmac_ok = md != NULL &&
    mbedtls_md_hmac(md, hkey, sizeof(hkey),
                    (const unsigned char *)"Hi There", 8, hmac) == 0 &&
    hex_eq(hmac,
      "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
      32);
  report("hmac", hmac_ok);

  if (failures) return 1;
  printf("crypto: all ok\n");
  return 0;
}
