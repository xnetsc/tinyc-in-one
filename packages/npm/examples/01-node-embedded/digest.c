/* digest.c - one C program, three ways to build and run it
 * (examples 01-03 share this file unchanged).
 *
 * It does two pieces of real work with the libraries bundled
 * in the package: a PCRE2 regular-expression match with named
 * capture groups, and an mbedTLS SHA-256 digest of the match.
 * The output is deterministic.
 */
#define PCRE2_CODE_UNIT_WIDTH 8
#include <stdio.h>
#include <string.h>
#include <pcre2.h>
#include "mbedtls/sha256.h"

int main(void)
{
    const char *subject = "release notes for alice@example.com are ready";
    pcre2_code *re;
    pcre2_match_data *md;
    PCRE2_SIZE erroff, *ov;
    PCRE2_UCHAR *user = NULL, *host = NULL;
    PCRE2_SIZE user_len = 0, host_len = 0;
    unsigned char digest[32];
    char hex[65];
    int err, rc, i;

    re = pcre2_compile((PCRE2_SPTR)"(?<user>\\w+)@(?<host>[\\w.]+)",
                       PCRE2_ZERO_TERMINATED, 0, &err, &erroff, NULL);
    if (!re) { printf("pcre2: compile failed (%d)\n", err); return 1; }
    md = pcre2_match_data_create_from_pattern(re, NULL);
    rc = pcre2_match(re, (PCRE2_SPTR)subject, PCRE2_ZERO_TERMINATED,
                     0, 0, md, NULL);
    if (rc < 0) { printf("pcre2: no match (rc=%d)\n", rc); return 1; }
    ov = pcre2_get_ovector_pointer(md);
    if (pcre2_substring_get_byname(md, (PCRE2_SPTR)"user",
                                   &user, &user_len) ||
        pcre2_substring_get_byname(md, (PCRE2_SPTR)"host",
                                   &host, &host_len)) {
        printf("pcre2: named groups missing\n");
        return 1;
    }

    printf("subject : %s\n", subject);
    printf("pcre2   : matched \"%.*s\" (user=%.*s host=%.*s)\n",
           (int)(ov[1] - ov[0]), subject + ov[0],
           (int)user_len, user, (int)host_len, host);

    mbedtls_sha256((const unsigned char *)subject + ov[0],
                   ov[1] - ov[0], digest, 0);
    for (i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", digest[i]);
    hex[64] = '\0';
    printf("sha256  : sha256(\"%.*s\") = %s\n",
           (int)(ov[1] - ov[0]), subject + ov[0], hex);
    return 0;
}
