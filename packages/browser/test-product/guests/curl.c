/* A libcurl fetch of a URL, printed with a marker. The URL
 * arrives in argv[1] when the product runs as a dylink main
 * (the runner's page passes it as a run argument); a
 * standalone product's main is called as main(0, 0) — it has
 * no argv area — so the runner's page then passes the URL
 * through the TINYC_CURL_URL environment entry instead.
 * Certificate verification stays at libcurl's default (on):
 * the HTTPS case in the runner points this same program at a
 * local TLS server whose certificate the browser does not
 * trust, and expects the fetch to fail. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>

static char body[8192];
static size_t body_len = 0;

static size_t on_write(void *ptr, size_t size, size_t nmemb, void *ud) {
  size_t n = size * nmemb;
  (void)ud;
  if (body_len + n < sizeof(body)) {
    memcpy(body + body_len, ptr, n);
    body_len += n;
  }
  return n;
}

int main(int argc, char **argv) {
  const char *url = argc >= 2 ? argv[1] : getenv("TINYC_CURL_URL");
  if (!url) {
    printf("usage: curl <url>\n");
    return 2;
  }
  curl_global_init(CURL_GLOBAL_DEFAULT);
  CURL *h = curl_easy_init();
  if (!h) {
    printf("curl failed: no handle\n");
    return 1;
  }
  curl_easy_setopt(h, CURLOPT_URL, url);
  curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_write);
  CURLcode rc = curl_easy_perform(h);
  if (rc != CURLE_OK) {
    printf("curl failed: %s\n", curl_easy_strerror(rc));
    return 1;
  }
  body[body_len] = '\0';
  printf("curl body: %s\n", body);
  return 0;
}
