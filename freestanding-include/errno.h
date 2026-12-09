/* errno.h - error numbers for cpu-only (flat) targets.
 *
 * The flat world has no libc, so there is no libc errno and
 * no thread-local storage for one either: `errno` here is a
 * plain int living in the platform library, set by the
 * library's own surfaces (stdio, the fd layer, stat) the way
 * the standard describes - a call that fails sets it, a call
 * that succeeds leaves it alone.  The numbers are the usual
 * Linux values, so code that compares against them reads the
 * same as hosted code. */
#ifndef TINYCPLAT_STDIO_ERRNO_H
#define TINYCPLAT_STDIO_ERRNO_H

extern int errno;

#define EPERM    1
#define ENOENT   2
#define EIO      5
#define EBADF    9
#define ENOMEM  12
#define EACCES  13
#define EEXIST  17
#define ENODEV  19
#define ENOTDIR 20
#define EISDIR  21
#define EINVAL  22
#define ENFILE  23
#define EMFILE  24
#define ENOSPC  28
#define ESPIPE  29
#define EROFS   30
#define ENAMETOOLONG 36
#define ECONNRESET  104
#define ENOTCONN    107
#define ENOSYS  38

#endif /* TINYCPLAT_STDIO_ERRNO_H */
