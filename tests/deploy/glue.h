/* glue.h - test-local caller glue for the deployment
 * interface (tools/tinycdeploy.h).
 *
 * The deployment library contains no OS calls: the
 * caller's program implements the system functions
 * (read, write, size, flush) as callbacks and the library
 * drives the whole deployment through them.  This header
 * is the shape of the two caller implementations the
 * suites use:
 *
 *   glue_posix.c - the target is a file descriptor,
 *     accessed with the platform's disk IO (open, lseek,
 *     read, write, ftruncate, fsync); sources are plain
 *     files read the same way.  Used for partition
 *     deployment, where the target is "a disk".
 *
 *   glue_stdio.c - the target and the sources are stdio
 *     streams (fopen, fseek, fread, fwrite, fflush).
 *     Used for image construction and for the equivalence
 *     leg that runs a partition deployment through this
 *     second implementation and compares the resulting
 *     disk byte for byte.
 *
 * Both expose the same three calls; a user program opens
 * a target, registers its sources in the interface's
 * source order (stub, payload, svcimg, peerplan, seeds),
 * fills a struct tinyc_deploy_io, and makes one library
 * call.  Registering a NULL source path records an absent
 * source (size 0), which is how the optional unit members
 * are passed.
 */
#ifndef DEPLOY_TEST_GLUE_H
#define DEPLOY_TEST_GLUE_H

#include "tinycdeploy.h"

struct deploy_glue;

/* Open the target.  create_size < 0 opens an existing
 * target read/write; create_size >= 0 creates/truncates
 * it to exactly that many zero bytes first (the fresh
 * target image construction requires). */
int glue_open_target(struct deploy_glue **g,
                     const char *path, int64_t create_size);

/* Register the next source (interface source order).
 * path NULL records an absent source.  Returns the
 * source number, or -1 on failure. */
int glue_add_source(struct deploy_glue *g, const char *path);

/* Grow the target to the given size (the gap reads back
 * as zeros).  Image construction asks the library for
 * the size first, then the caller prepares the target
 * with it - the caller's IO, the library's number. */
int glue_resize_target(struct deploy_glue *g, int64_t size);

void glue_fill_io(struct deploy_glue *g,
                  struct tinyc_deploy_io *io);
void glue_close(struct deploy_glue *g);

#endif
