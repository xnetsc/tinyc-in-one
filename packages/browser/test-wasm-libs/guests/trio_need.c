/* libcurl, mbedTLS crypto and PCRE2 in one guest,
 * static-dependency form: three import libraries at once,
 * two of whose symbol tables intersect (the compiler
 * runtime helpers are listed by both the libcurl and the
 * libmbedtls tables). Real symbols are pulled from all
 * three units. */
#include <stdio.h>
#include <string.h>
#include "guest_check.h"
#include <curl/curl.h>
#include <mbedtls/sha256.h>
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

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

  /* The PCRE2 unit: a date pattern with capture groups. */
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
