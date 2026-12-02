/* Dylink main product linked against the sysroot PCRE2 unit:
 * its needed list declares libpcre2.tinyc.js. */
#include <stdio.h>
#include <string.h>
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

int main(void) {
  int errcode = 0;
  PCRE2_SIZE erroffset = 0;
  pcre2_code *code = pcre2_compile(
    (PCRE2_SPTR)"h(ell)o", PCRE2_ZERO_TERMINATED, 0,
    &errcode, &erroffset, NULL);
  if (!code) {
    printf("pcre2 compile failed\n");
    return 1;
  }
  pcre2_match_data *md = pcre2_match_data_create_from_pattern(code, NULL);
  const char *subject = "say hello world";
  int rc = pcre2_match(code, (PCRE2_SPTR)subject, strlen(subject),
                       0, 0, md, NULL);
  if (rc < 0) {
    printf("pcre2 no match\n");
    return 1;
  }
  PCRE2_SIZE *ov = pcre2_get_ovector_pointer(md);
  printf("pcre2 match: %.*s\n", (int)(ov[3] - ov[2]), subject + ov[2]);
  pcre2_match_data_free(md);
  pcre2_code_free(code);
  return 0;
}
