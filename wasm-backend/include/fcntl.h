/* fcntl.h — file-status flag constants for the wasm32
 * sysroot (see netinet/in.h for why this header exists). The
 * shim layer's file surface is the stdio one; these constants
 * serve the bundled libcurl build, whose open() call sites
 * sit on paths the transport subset does not take. */
#ifndef _TINYC_FCNTL_H
#define _TINYC_FCNTL_H

#include <sys/types.h>

#define O_RDONLY 00
#define O_WRONLY 01
#define O_RDWR 02
#define O_ACCMODE 03
#define O_CREAT 0100
#define O_EXCL 0200
#define O_NOCTTY 0400
#define O_TRUNC 01000
#define O_APPEND 02000
#define O_NONBLOCK 04000
#define O_CLOEXEC 02000000

#define F_DUPFD 0
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4

#define FD_CLOEXEC 1

int open(const char *path, int flags, ...);
int creat(const char *path, mode_t mode);
int fcntl(int fd, int cmd, ...);

#endif /* _TINYC_FCNTL_H */
