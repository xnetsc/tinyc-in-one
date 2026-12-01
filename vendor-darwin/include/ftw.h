/* ftw.h - file tree traversal, Darwin.
 *
 * Written for this package from the POSIX ftw/nftw
 * requirements and Darwin's published values.  The traversal
 * calls are the platform's inode64 forms, spelled with the
 * same __DARWIN_INODE64 decoration <sys/stat.h> in this set
 * uses, so the generated stub library carries both names.
 */

#ifndef _TINYC_DARWIN_FTW_H
#define _TINYC_DARWIN_FTW_H

#include <sys/types.h>
#include <sys/stat.h>

/* file types reported to the callback */
#define FTW_F 0
#define FTW_D 1
#define FTW_DNR 2
#define FTW_DP 3
#define FTW_NS 4
#define FTW_SL 5
#define FTW_SLN 6

/* nftw flags */
#define FTW_PHYS 0x01
#define FTW_MOUNT 0x02
#define FTW_DEPTH 0x04
#define FTW_CHDIR 0x08

struct FTW {
	int base;
	int level;
};

int ftw(const char *path,
	int (*fn)(const char *, const struct stat *, int), int ndirs)
	__DARWIN_INODE64(ftw);
int nftw(const char *path,
	int (*fn)(const char *, const struct stat *, int, struct FTW *),
	int ndirs, int flags) __DARWIN_INODE64(nftw);

#endif /* _TINYC_DARWIN_FTW_H */
