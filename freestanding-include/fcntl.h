/* fcntl.h - file control and the fd-level open for cpu-only
 * (flat) targets.
 *
 * open() here is the fd spelling of fopen(): it allocates the
 * same pool object, with the same position ledger, buffer and
 * indicators (tinycplat-stdio.h).  The O_* values are the
 * usual Linux ones; the stdio layer translates them into the
 * binding layer's flags. */
#ifndef TINYCPLAT_STDIO_FCNTL_H
#define TINYCPLAT_STDIO_FCNTL_H

#define O_RDONLY 0x0000
#define O_WRONLY 0x0001
#define O_RDWR   0x0002
#define O_ACCMODE 0x0003
#define O_CREAT  0x0040
#define O_EXCL   0x0080
#define O_TRUNC  0x0200
#define O_APPEND 0x0400

int open(const char *path, int flags, ...);

#endif /* TINYCPLAT_STDIO_FCNTL_H */
