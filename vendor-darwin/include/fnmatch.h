/* fnmatch.h - filename matching, Darwin.
 *
 * Written for this package from the POSIX fnmatch requirements
 * and Darwin's published flag values: FNM_NOMATCH is 1, the
 * option bits are the BSD assignments (FNM_NOESCAPE is 0x01,
 * not the larger value some other systems use).
 */

#ifndef _TINYC_DARWIN_FNMATCH_H
#define _TINYC_DARWIN_FNMATCH_H

#define FNM_NOMATCH 1
#define FNM_NOESCAPE 0x01
#define FNM_PATHNAME 0x02
#define FNM_PERIOD 0x04
#define FNM_LEADING_DIR 0x08
#define FNM_CASEFOLD 0x10
#define FNM_IGNORECASE FNM_CASEFOLD
#define FNM_FILE_NAME FNM_PATHNAME
#define FNM_NOSYS (-1)

int fnmatch(const char *pattern, const char *string, int flags);

#endif /* _TINYC_DARWIN_FNMATCH_H */
