/* regex.h - regular expressions, Darwin.
 *
 * Written for this package from the POSIX regex requirements
 * and Darwin's published layout and values.  The platform's
 * engine is the BSD one: regex_t is a magic word, the
 * subexpression count, the pattern end pointer and the opaque
 * engine pointer (32 bytes); regoff_t is off_t; the compile
 * and execute flags and the error codes use the BSD numbering
 * (REG_EXTENDED is 1, REG_NOSPEC exists, REG_STARTEND is an
 * execute flag).  The platform also carries the named-subexpression
 * and wide-character variants declared at the end.
 */

#ifndef _TINYC_DARWIN_REGEX_H
#define _TINYC_DARWIN_REGEX_H

#include <stddef.h>
#include <sys/types.h>

typedef off_t regoff_t;

struct re_guts;

typedef struct {
	int re_magic;
	size_t re_nsub;
	const char *re_endp;
	struct re_guts *re_g;
} regex_t;

typedef struct {
	regoff_t rm_so;
	regoff_t rm_eo;
} regmatch_t;

/* regcomp flags */
#define REG_BASIC 0
#define REG_EXTENDED 0001
#define REG_ICASE 0002
#define REG_NOSUB 0004
#define REG_NEWLINE 0010
#define REG_NOSPEC 0020
#define REG_LITERAL REG_NOSPEC
#define REG_PEND 0040
#define REG_MINIMAL 0100
#define REG_UNGREEDY REG_MINIMAL
#define REG_DUMP 0200
#define REG_ENHANCED 0400

/* regerror codes */
#define REG_ENOSYS (-1)
#define REG_NOMATCH 1
#define REG_BADPAT 2
#define REG_ECOLLATE 3
#define REG_ECTYPE 4
#define REG_EESCAPE 5
#define REG_ESUBREG 6
#define REG_EBRACK 7
#define REG_EPAREN 8
#define REG_EBRACE 9
#define REG_BADBR 10
#define REG_ERANGE 11
#define REG_ESPACE 12
#define REG_BADRPT 13
#define REG_EMPTY 14
#define REG_ASSERT 15
#define REG_INVARG 16
#define REG_ILLSEQ 17
#define REG_ATOI 255
#define REG_ITOA 0400

/* regexec flags */
#define REG_NOTBOL 00001
#define REG_NOTEOL 00002
#define REG_STARTEND 00004
#define REG_TRACE 00400
#define REG_LARGE 01000
#define REG_BACKR 02000

int regcomp(regex_t *preg, const char *pattern, int cflags);
size_t regerror(int errcode, const regex_t *preg, char *errbuf,
	size_t errbuf_size);
int regexec(const regex_t *preg, const char *string, size_t nmatch,
	regmatch_t *pmatch, int eflags);
void regfree(regex_t *preg);

int regncomp(regex_t *preg, const char *pattern, size_t len, int cflags);
int regnexec(const regex_t *preg, const char *string, size_t len,
	size_t nmatch, regmatch_t *pmatch, int eflags);
int regwcomp(regex_t *preg, const wchar_t *pattern, int cflags);
int regwexec(const regex_t *preg, const wchar_t *string, size_t nmatch,
	regmatch_t *pmatch, int eflags);
int regwncomp(regex_t *preg, const wchar_t *pattern, size_t len,
	int cflags);
int regwnexec(const regex_t *preg, const wchar_t *string, size_t len,
	size_t nmatch, regmatch_t *pmatch, int eflags);

#endif /* _TINYC_DARWIN_REGEX_H */
