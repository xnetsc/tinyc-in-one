/* iconv.h - codeset conversion, Darwin.
 *
 * Written for this package from the POSIX iconv requirements
 * and Darwin's published form: iconv_t is an opaque descriptor
 * pointer, the three conversion calls are the whole portable
 * surface, and the platform's libiconv reports its version in
 * the _libiconv_version object (_LIBICONV_VERSION 0x010b).
 * The libiconv-private extension calls (iconvctl, the hook and
 * fallback interfaces) are not declared.
 */

#ifndef _TINYC_DARWIN_ICONV_H
#define _TINYC_DARWIN_ICONV_H

#include <sys/types.h>

struct __tag_iconv_t;
typedef struct __tag_iconv_t *iconv_t;

#define _LIBICONV_VERSION 0x010b

extern int _libiconv_version;

iconv_t iconv_open(const char *tocode, const char *fromcode);
size_t iconv(iconv_t cd, char **inbuf, size_t *inbytesleft,
	char **outbuf, size_t *outbytesleft);
int iconv_close(iconv_t cd);

#endif /* _TINYC_DARWIN_ICONV_H */
