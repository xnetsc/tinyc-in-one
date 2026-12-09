/* sys/stat.h - file status for cpu-only (flat) targets.
 *
 * stat / fstat / lstat resolve through the filesystem bound
 * to the stdio surface (tinycplat-stdio.h).  A field the
 * filesystem does not carry is reported as 0 - the "not
 * carried" value, named per field below; the binding layer's
 * carried mask (TINYCPLAT_STDIO_STAT_*) is where a program
 * that needs to know asks.  There are no symbolic links in
 * the binding shape, so lstat is stat: if a bound filesystem
 * grows a link surface, lstat is where it lands. */
#ifndef TINYCPLAT_STDIO_SYS_STAT_H
#define TINYCPLAT_STDIO_SYS_STAT_H

#include "sys/types.h"

struct stat {
    unsigned long long st_size; /* 0 when not carried */
    mode_t st_mode;             /* type bits always set on success */
    unsigned long long st_ino;  /* 0 when not carried */
    unsigned int st_nlink;      /* 0 when not carried */
    long long st_mtime;         /* seconds since the epoch, 0 = not carried */
    long long st_atime;         /* 0 when not carried */
    long long st_ctime;         /* 0 when not carried */
};

#define S_IFMT  0xF000
#define S_IFREG 0x8000
#define S_IFDIR 0x4000

#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)

int stat(const char *path, struct stat *st);
int fstat(int fd, struct stat *st);
int lstat(const char *path, struct stat *st);

#endif /* TINYCPLAT_STDIO_SYS_STAT_H */
