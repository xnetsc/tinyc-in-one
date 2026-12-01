/* sys/statvfs.h - file system information, Darwin.
 *
 * Written for this package from the POSIX statvfs requirements
 * and Darwin's published layout: f_bsize, f_frsize, f_fsid,
 * f_flag and f_namemax are unsigned long; the block and file
 * count types fsblkcnt_t and fsfilcnt_t are unsigned int
 * (32-bit), so struct statvfs is 64 bytes.  Only the two
 * standard f_flag bits exist.
 */

#ifndef _TINYC_DARWIN_SYS_STATVFS_H
#define _TINYC_DARWIN_SYS_STATVFS_H

#include <sys/types.h>

typedef unsigned int fsblkcnt_t;
typedef unsigned int fsfilcnt_t;

struct statvfs {
	unsigned long f_bsize;
	unsigned long f_frsize;
	fsblkcnt_t f_blocks;
	fsblkcnt_t f_bfree;
	fsblkcnt_t f_bavail;
	fsfilcnt_t f_files;
	fsfilcnt_t f_ffree;
	fsfilcnt_t f_favail;
	unsigned long f_fsid;
	unsigned long f_flag;
	unsigned long f_namemax;
};

#define ST_RDONLY 0x00000001
#define ST_NOSUID 0x00000002

int fstatvfs(int fd, struct statvfs *buf);
int statvfs(const char *path, struct statvfs *buf);

#endif /* _TINYC_DARWIN_SYS_STATVFS_H */
