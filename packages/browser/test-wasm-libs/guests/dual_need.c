/* libcurl and mbedTLS crypto in one guest, static-dependency
 * form: the two import libraries' symbol tables intersect -
 * the compiler runtime helpers (__divdi3 and family) are
 * listed by both - and the guest pulls real symbols from each
 * unit, so both units land in the needed list. */
#include <stdio.h>
#include <string.h>
#include "guest_check.h"
#include <curl/curl.h>
#include <mbedtls/sha256.h>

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
  /* The mbedTLS unit: a SHA-256 known-answer check. */
  unsigned char out[32];
  char hex[65];
  CK("sha256_rc", mbedtls_sha256((const unsigned char *)"abc", 3, out, 0) == 0);
  hexof(out, 32, hex);
  CK("sha256_abc", strcmp(hex,
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

  /* The libcurl unit: a GET against the echo server. */
  CK("global_init", curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
  body_len = 0; body[0] = 0;
  CURL *h = curl_easy_init();
  CK("easy_init", h != NULL);
  char url[512];
  snprintf(url, sizeof(url), "%s/get", TEST_HTTP_BASE);
  curl_easy_setopt(h, CURLOPT_URL, url);
  curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_data);
  CURLcode rc = curl_easy_perform(h);
  CK("get_perform", rc == CURLE_OK);
  long code = 0;
  CK("get_info", curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code) == CURLE_OK);
  CK("get_code_200", code == 200);
  CK("get_body_method", strstr(body, "\"method\":\"GET\"") != NULL);
  curl_easy_cleanup(h);
  curl_global_cleanup();
  DONE();
}
