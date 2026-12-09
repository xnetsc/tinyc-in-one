/* testfs.h - the stand-in file-service backend for the
 * stdio acceptance suite.
 *
 * This backend is a test fixture, nothing more: it exists so
 * the stdio file surface (fopen / stat / opendir / lseek /
 * the fd layer) can be exercised end to end before the
 * production backend - the service-channel client - exists.
 * It is not part of the shipped library, it is never linked
 * into a product, and the production file service has
 * exactly one backend: the service channel.  The stdio API
 * and file-object layer above this table are the shipped
 * surface; they do not know or care which backend is bound.
 */
#ifndef TESTFS_H
#define TESTFS_H

#include "tinycplat-stdio.h"

/* the ops table the suite binds through
 * tinycplat_stdio_bind_fs() - the one backend-specific call
 * in the whole suite */
extern const struct tinycplat_stdio_fs_ops testfs_ops;

/* the backing image (defined by the generated tfs_image.inc
 * through testfs.c); the harness reads it back over the
 * serial line after the run and verifies its final bytes */
extern unsigned char testfs_image[];
extern const unsigned testfs_image_size;

#endif /* TESTFS_H */
