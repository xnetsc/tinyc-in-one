/* tinycplat stdio internal hooks: the interface between the
 * stream core (tinycplat-stdio.c) and the format engines
 * (tinycplat-stdio-fmt.c).  Not part of the user-facing
 * surface. */
#ifndef TINYCPLAT_STDIO_INTERNAL_H
#define TINYCPLAT_STDIO_INTERNAL_H

#include <stdio.h>
#include <errno.h>

/* lazy console bring-up with default options; a no-op once
 * the stdio state is up */
void __tinycplat_sio_ensure(void);

/* the byte paths both engines are built on; they carry the
 * stream semantics (indicators, ungetc, buffering, the one
 * position ledger) so the engines only parse and format */
int  __tinycplat_sio_getc(FILE *f);
int  __tinycplat_sio_ungetc(int c, FILE *f);
int  __tinycplat_sio_putc(int c, FILE *f);
long __tinycplat_sio_write(FILE *f, const char *buf, unsigned long n);
int  __tinycplat_sio_flush(FILE *f);

#endif /* TINYCPLAT_STDIO_INTERNAL_H */
