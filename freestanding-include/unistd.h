/* unistd.h - the fd-level I/O spellings for cpu-only (flat)
 * targets.  read / write / close / lseek operate on the same
 * file objects the stdio surface uses (one ledger per open
 * file - see tinycplat-stdio.h): an fd is the object's pool
 * index, fds 0 / 1 / 2 are stdin / stdout / stderr, and
 * mixing the fd and FILE* spellings on one object keeps one
 * position. */
#ifndef TINYCPLAT_STDIO_UNISTD_H
#define TINYCPLAT_STDIO_UNISTD_H

#include <stddef.h>
#include "sys/types.h"

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
int close(int fd);
off_t lseek(int fd, off_t offset, int whence);

#endif /* TINYCPLAT_STDIO_UNISTD_H */
