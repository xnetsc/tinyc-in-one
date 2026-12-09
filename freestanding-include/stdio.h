/* stdio.h - standard C input/output for cpu-only (flat)
 * targets, provided by the platform library (tinycplat-stdio.h
 * carries the binding layer under this surface).
 *
 * The flat world has no libc: these spellings are the platform
 * library's own implementation, bound to the platform's
 * console devices (serial + display text console) and to the
 * bound file service.  Semantics are the standard ones, with
 * the boundaries the flat world imposes named where they bite:
 *
 *   - Console streams are unbuffered: a putc reaches the
 *     device at once, a getc polls the device until a byte
 *     arrives (console input has no end-of-file; a read at a
 *     device that reports end of input returns EOF).
 *   - File streams are buffered (BUFSIZ bytes).  The fd layer
 *     (<fcntl.h> / <unistd.h>) and this surface share one file
 *     object per open file - see tinycplat-stdio.h.
 *   - gets() is not provided: it was removed from C in C11
 *     because it cannot be used safely, and this header does
 *     not revive it.  fgets() is the spelling.
 *   - Wide-character spellings (fwprintf, fgetwc, ...) and
 *     %lc / %ls are not part of this surface; the length
 *     modifier l with %c / %s is accepted and reads the narrow
 *     argument, as the flat world's only character set is the
 *     byte set.
 */
#ifndef TINYCPLAT_STDIO_STDIO_H
#define TINYCPLAT_STDIO_STDIO_H

#include <stddef.h>
#include <stdarg.h>
#include "tinycplat-stdio.h"

typedef struct tinycplat_stdio_file FILE;
typedef long long fpos_t;

#define EOF (-1)
#define BUFSIZ TINYCPLAT_STDIO_BUFSIZ
#define FOPEN_MAX TINYCPLAT_STDIO_NFILES

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

/* The standard streams are pointers to the first three pool
 * objects; the pointers never move, the bindings inside the
 * objects are set by bring-up (explicit, or lazy on first
 * use). */
extern FILE *const stdin;
extern FILE *const stdout;
extern FILE *const stderr;

/* file opening / closing */
FILE *fopen(const char *path, const char *mode);
int fclose(FILE *f);
int fflush(FILE *f);

/* character and line I/O */
int fgetc(FILE *f);
int getc(FILE *f);
int getchar(void);
int ungetc(int c, FILE *f);
char *fgets(char *s, int n, FILE *f);
int fputc(int c, FILE *f);
int putc(int c, FILE *f);
int putchar(int c);
int fputs(const char *s, FILE *f);
int puts(const char *s);

/* direct I/O */
size_t fread(void *ptr, size_t size, size_t nmemb, FILE *f);
size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *f);

/* positioning */
int fseek(FILE *f, long offset, int whence);
long ftell(FILE *f);
void rewind(FILE *f);
int fgetpos(FILE *f, fpos_t *pos);
int fsetpos(FILE *f, const fpos_t *pos);

/* error indicators */
void clearerr(FILE *f);
int feof(FILE *f);
int ferror(FILE *f);
int fileno(FILE *f);
FILE *fdopen(int fd, const char *mode);

/* formatted output */
int printf(const char *fmt, ...);
int fprintf(FILE *f, const char *fmt, ...);
int sprintf(char *s, const char *fmt, ...);
int snprintf(char *s, size_t n, const char *fmt, ...);
int vprintf(const char *fmt, va_list ap);
int vfprintf(FILE *f, const char *fmt, va_list ap);
int vsprintf(char *s, const char *fmt, va_list ap);
int vsnprintf(char *s, size_t n, const char *fmt, va_list ap);

/* formatted input */
int scanf(const char *fmt, ...);
int fscanf(FILE *f, const char *fmt, ...);
int sscanf(const char *s, const char *fmt, ...);
int vscanf(const char *fmt, va_list ap);
int vfscanf(FILE *f, const char *fmt, va_list ap);
int vsscanf(const char *s, const char *fmt, va_list ap);

#endif /* TINYCPLAT_STDIO_STDIO_H */
