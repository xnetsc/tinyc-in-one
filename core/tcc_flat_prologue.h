/* tcc_flat_prologue.h - declarations the flat library build
 * (build.sh's flatlib step) force-includes (-include) ahead of
 * the compiler core and its flat support unit.
 *
 * The core is compiled with the flat environment's own header
 * set first (the platform stdio / errno / fcntl / unistd /
 * dirent / stat declarations, whose layouts are the platform
 * binding's own) and the execution architecture's C library
 * headers behind them for the rest (stdlib, string, math,
 * setjmp, time, semaphore). A handful of functions the core
 * calls are declared by neither set in that order - the
 * platform headers do not carry them because the platform
 * library does not provide them; the compiler library's
 * support unit (tccflatsup.c) does. Their standard prototypes
 * live here so every flat-library translation unit sees the
 * same declarations, and so do the few macros the platform
 * errno set omits (values are the Linux numbers, as in that
 * header) and _SC_PAGESIZE, the one sysconf name the core
 * asks for. */
#ifndef TCC_FLAT_PROLOGUE_H
#define TCC_FLAT_PROLOGUE_H

#include <stddef.h>
#include <stdio.h> /* FILE, for freopen */

#ifndef EINTR
#define EINTR 4
#endif
#ifndef ECHILD
#define ECHILD 10
#endif
#ifndef EAGAIN
#define EAGAIN 11
#endif
#ifndef ERANGE
#define ERANGE 34
#endif

#ifndef _SC_PAGESIZE
#define _SC_PAGESIZE 30
#endif

/* the platform fcntl set has no O_BINARY (it is a no-op on
 * Linux-shaped file faces, which is all the core assumes) */
#ifndef O_BINARY
#define O_BINARY 0
#endif

extern char **environ;

void _exit(int status);
int chmod(const char *path, unsigned int mode);
int system(const char *cmd);
char *getenv(const char *name);
char *getcwd(char *buf, size_t size);
char *realpath(const char *path, char *buf);
FILE *freopen(const char *path, const char *mode, FILE *stream);
int unlink(const char *path);
long sysconf(int name);
int fork(void);
int waitpid(int pid, int *status, int options);

#endif /* TCC_FLAT_PROLOGUE_H */
