/* All four default libraries in one guest, static-dependency
 * form: libcurl, libpqc, mbedTLS crypto and PCRE2. The symbol
 * tables intersect twice over - the compiler runtime helpers
 * are listed by both the libcurl and the libmbedtls tables,
 * and the PSA core face (psa_crypto_init, psa_generate_key,
 * psa_import_key, ...) is listed by both the libmbedtls and
 * the libpqc tables. First registration wins, so the link
 * line puts -lpqc before -lmbedcrypto: the program's PSA
 * calls then land on one provider (the pqc unit, the only
 * one listing psa_encapsulate / psa_decapsulate), while the
 * mbedtls_* symbols still resolve to the mbedcrypto unit.
 * Real symbols are pulled from all four units. */
#include <stdio.h>
#include <string.h>
#include "guest_check.h"
#include <curl/curl.h>
#include <mbedtls/sha256.h>
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#include <psa/crypto.h>

static char body[8192];
static size_t body_len = 0;
static size_t on_data(char *ptr, size_t size, size_t nmemb, void *userdata) {
  size_t n = size * nmemb;
  if (body_len + n < sizeof(body)) {
    memcpy(body + body_len, ptr, n);
    body_len += n;
    body[body_len] = 0;
  }
  return n;
}

static void hexof(const unsigned char *in, int n, char *out) {
  static const char *H = "0123456789abcdef";
  for (int i = 0; i < n; i++) { out[2*i] = H[in[i] >> 4]; out[2*i+1] = H[in[i] & 15]; }
  out[2*n] = 0;
}

int main(void) {
  /* The mbedTLS unit. */
  unsigned char out[32];
  char hex[65];
  CK("sha256_rc", mbedtls_sha256((const unsigned char *)"abc", 3, out, 0) == 0);
  hexof(out, 32, hex);
  CK("sha256_abc", strcmp(hex,
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

  /* The PCRE2 unit. */
  {
    int errcode = 0;
    PCRE2_SIZE erroffset;
    pcre2_code *code = pcre2_compile((PCRE2_SPTR)"(\\d{4})-(\\d{2})-(\\d{2})",
        PCRE2_ZERO_TERMINATED, 0, &errcode, &erroffset, NULL);
    CK("pcre2_compile", code != NULL);
    pcre2_match_data *md = pcre2_match_data_create_from_pattern(code, NULL);
    int rc = pcre2_match(code, (PCRE2_SPTR)"date: 2026-11-28 end", 20, 0, 0, md, NULL);
    CK("pcre2_match_rc", rc == 4);
    PCRE2_SIZE *ov = pcre2_get_ovector_pointer(md);
    CK("pcre2_cap_year", ov[2] == 6 && ov[3] == 10);
    pcre2_match_data_free(md);
    pcre2_code_free(code);
  }

  /* The libpqc unit: a generated ML-KEM-768 pair encapsulates
   * and decapsulates to the same shared secret, through the
   * PSA face. */
  {
    CK("psa_init", psa_crypto_init() == PSA_SUCCESS);
    psa_key_attributes_t g = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&g, PSA_KEY_TYPE_ML_KEM_KEY_PAIR);
    psa_set_key_bits(&g, 768);
    psa_set_key_usage_flags(&g, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&g, PSA_ALG_ML_KEM);
    mbedtls_svc_key_id_t gen = PSA_KEY_ID_NULL;
    CK("kem_generate", psa_generate_key(&g, &gen) == PSA_SUCCESS);
    psa_key_attributes_t oa = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&oa, PSA_KEY_TYPE_DERIVE);
    psa_set_key_usage_flags(&oa, PSA_KEY_USAGE_EXPORT);
    mbedtls_svc_key_id_t o1 = PSA_KEY_ID_NULL, o2 = PSA_KEY_ID_NULL;
    unsigned char ct[1088];
    size_t ctlen = 0;
    CK("kem_encapsulate", psa_encapsulate(gen, PSA_ALG_ML_KEM, &oa, &o1,
      ct, sizeof(ct), &ctlen) == PSA_SUCCESS && ctlen == 1088);
    CK("kem_decapsulate", psa_decapsulate(gen, PSA_ALG_ML_KEM, ct, ctlen,
      &oa, &o2) == PSA_SUCCESS);
    unsigned char s1[32], s2[32];
    size_t l1 = 0, l2 = 0;
    psa_export_key(o1, s1, 32, &l1);
    psa_export_key(o2, s2, 32, &l2);
    CK("kem_secret_agreement", l1 == 32 && l2 == 32 && memcmp(s1, s2, 32) == 0);
    psa_destroy_key(o1);
    psa_destroy_key(o2);
    psa_destroy_key(gen);
  }

  /* The libcurl unit. */
  CK("global_init", curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
  body_len = 0; body[0] = 0;
  CURL *h = curl_easy_init();
  CK("easy_init", h != NULL);
  char url[512];
  snprintf(url, sizeof(url), "%s/get", TEST_HTTP_BASE);
  curl_easy_setopt(h, CURLOPT_URL, url);
  curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_data);
  CURLcode rc2 = curl_easy_perform(h);
  CK("get_perform", rc2 == CURLE_OK);
  long code2 = 0;
  CK("get_info", curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code2) == CURLE_OK);
  CK("get_code_200", code2 == 200);
  CK("get_body_method", strstr(body, "\"method\":\"GET\"") != NULL);
  curl_easy_cleanup(h);
  curl_global_cleanup();
  DONE();
}
