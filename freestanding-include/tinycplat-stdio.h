/* tinycplat-stdio.h - the stdio surface of the platform library
 * for cpu-only (flat) targets: standard C input/output spellings
 * (stdio.h, the fd layer, stat and directory enumeration) bound
 * to the platform's devices and filesystem.
 *
 * The flat world is freestanding: there is no libc under a flat
 * program, so the printf / scanf / fopen family has to come from
 * the platform library itself, bound to what the platform has -
 * the serial console and the display text console for character
 * I/O, and the bound file service for files.  Files do not live
 * in the flat program: they are served by a service system
 * across a channel, and this surface binds to that service
 * through the file-service operations table below - the
 * client of the service channel implements the table, this
 * layer speaks only the table.  This header is the binding
 * layer; <stdio.h> carries the standard spellings that sit on
 * top of it.
 *
 * Two layers, as everywhere in the platform library:
 *
 *   Layer 1 (the binding layer) is the device/service
 *   plumbing: a stream is bound to a character-device operations
 *   table (out / in / availability) or to the file-service
 *   operations table (open by path, sequential read/write,
 *   seek, stat, directory enumeration).  The library ships
 *   bindings for the devices it owns - the serial port
 *   (tinycplat.h), the display text console
 *   (tinycplat-display.h) - and a registration point for the
 *   keyboard input surface and for the file service, both
 *   provided from outside this surface (the keyboard by the
 *   input surface, the file service by the service-channel
 *   client).  Any other device with the same operations shape
 *   binds the same way.
 *
 *   Layer 2 (the standard API) is <stdio.h> and its neighbours
 *   (the fd layer in <fcntl.h> / <unistd.h>, <sys/stat.h>,
 *   <dirent.h>), implemented exclusively on layer 1.  It adds
 *   the stream bookkeeping (buffering, position, indicators)
 *   and the printf / scanf engines.
 *
 * One ledger: a file object is the single record of an open
 * file - its position, buffer and indicators live in the
 * struct below and nowhere else.  The FILE* spelling and the
 * fd spelling are two names for the same object: an fd is the
 * object's index in the pool, fileno() and fdopen() move
 * between the spellings, and read() / fwrite() / lseek() /
 * fseek() on the two spellings advance the same position.
 *
 * The shared state (bindings, options, the pool) is the public
 * struct below; the convenience layer keeps no shadow state.
 */
#ifndef TINYCPLAT_STDIO_H
#define TINYCPLAT_STDIO_H

#include "tinycplat.h"
#include <stddef.h>

/* ------------------------------------------------------------------ */
/* Layer 1: operations shapes a binding is made of                     */
/* ------------------------------------------------------------------ */

/* A character device: the shape the console bindings and the
 * keyboard registration share.  write() accepts up to n bytes
 * and returns how many it took (< 0 on error); a console sink
 * takes everything.  getc() returns one byte (>= 0), -1 when
 * no byte is ready yet, or -2 at end of input; the stream
 * layer turns "not yet" into blocking by polling, so a source
 * never has to block itself.  available() returns the number
 * of bytes readable without blocking, or -1 when the device
 * cannot say.  Either of write / getc may be NULL for a
 * one-direction device. */
struct tinycplat_stdio_dev_ops {
    long (*write)(void *ctx, const char *buf, unsigned long n);
    int  (*getc)(void *ctx);
    int  (*available)(void *ctx);
    void *ctx;
};

/* Open flags the filesystem binding receives (the fopen mode
 * letters and the O_* flags are both translated into these). */
#define TINYCPLAT_STDIO_FS_READ   0x01
#define TINYCPLAT_STDIO_FS_WRITE  0x02
#define TINYCPLAT_STDIO_FS_CREATE 0x04
#define TINYCPLAT_STDIO_FS_TRUNC  0x08
#define TINYCPLAT_STDIO_FS_APPEND 0x10
#define TINYCPLAT_STDIO_FS_EXCL   0x20

/* What the filesystem behind the file service actually
 * carries about a file.  `carried` says which of the other
 * fields were provided; fields outside the mask are not the
 * filesystem's to give (the stat() spelling reports them as
 * 0, the named "not carried" value).  One filesystem carries
 * size / type / mtime, another those plus inode and the other
 * two times - the mask is how the difference is told, per
 * filesystem, per file. */
#define TINYCPLAT_STDIO_STAT_SIZE  0x01
#define TINYCPLAT_STDIO_STAT_TYPE  0x02
#define TINYCPLAT_STDIO_STAT_MTIME 0x04
#define TINYCPLAT_STDIO_STAT_ATIME 0x08
#define TINYCPLAT_STDIO_STAT_CTIME 0x10
#define TINYCPLAT_STDIO_STAT_INO   0x20
#define TINYCPLAT_STDIO_STAT_NLINK 0x40

struct tinycplat_stdio_stat {
    unsigned carried;           /* TINYCPLAT_STDIO_STAT_* */
    unsigned long long size;
    int is_dir;                 /* valid with STAT_TYPE */
    long long mtime, atime, ctime; /* seconds since the epoch */
    unsigned long long ino;
    unsigned nlink;
};

/* One directory entry at the binding layer.  `cookie` is the
 * value that, handed back to the binding's seekdir, makes the
 * next readdir return this same entry; telldir reports the
 * cookie of the next entry to be read, and cookie 0 is the
 * position before the first entry (rewinddir seeks there). */
#define TINYCPLAT_STDIO_DT_UNKNOWN 0
#define TINYCPLAT_STDIO_DT_FILE    1
#define TINYCPLAT_STDIO_DT_DIR     2

#define TINYCPLAT_STDIO_NAME_MAX 64

struct tinycplat_stdio_dirent {
    char name[TINYCPLAT_STDIO_NAME_MAX];
    int type;                   /* TINYCPLAT_STDIO_DT_* */
    unsigned long long ino;
    long cookie;
};

/* The file service: the shape the service-channel client
 * registers.  open / opendir report failure as NULL with
 * *err set to an <errno.h> code; read / write return bytes
 * moved, 0 at end of file (read only), < 0 on error; seek
 * returns the new absolute position or < 0; stat / fstat
 * return 0 or an <errno.h> code.  Mid-stream errors carry no
 * detail through this shape - the stream layer reports them
 * as EIO; the open and stat paths are where ENOENT / EACCES /
 * EROFS and friends are told apart.
 *
 * This table is an in-process seam, not the wire: the
 * service channel is never crossed one call at a time.  The
 * client that implements this table for the channel speaks
 * to the service in whole operation intents at semantic
 * granularity - "read this range of this file", "write this
 * range", "list this directory" - with requests in flight
 * as submission / completion queue pairs.  Completion
 * handling hooks onto the platform's queue primitives (the
 * interrupt-safe enqueue and drain-side interfaces of the
 * platform queue surface): the channel client enqueues
 * completions for deferred processing in the platform's
 * callback shape and ships no queue or deferral mechanism
 * of its own; whether and when to defer is the caller's
 * policy, not a structure this layer imposes.  The data plane
 * is zero-copy: bulk data and parameter regions are never
 * carried by the channel - the VMM maps the requester's
 * buffers into the service's view, and messages carry only
 * descriptors (address, length, token).  Signalling is a
 * virtual-interrupt doorbell in both directions; neither
 * side polls.  The fine-grained
 * calls of this table are served inside the client by
 * batching and prefetch: a read crosses only on a window
 * miss and fetches a large range, writes are coalesced and
 * cross on flush, fill or close, a directory listing crosses
 * once per opendir and readdir walks the fetched entries,
 * and seek never crosses at all - it is cursor arithmetic
 * against the client's own window.  The round's CHECK
 * states the wire shape and the batching points; nothing
 * above this table can tell, or may depend on, how often the
 * channel was crossed. */
struct tinycplat_stdio_fs_ops {
    void *(*open)(const char *path, unsigned flags, int *err);
    long  (*read)(void *fh, void *buf, unsigned long n);
    long  (*write)(void *fh, const void *buf, unsigned long n);
    long long (*seek)(void *fh, long long off, int whence);
    int   (*close)(void *fh);
    int   (*stat)(const char *path, struct tinycplat_stdio_stat *st);
    int   (*fstat)(void *fh, struct tinycplat_stdio_stat *st);
    void *(*opendir)(const char *path, int *err);
    int   (*readdir)(void *dh, struct tinycplat_stdio_dirent *de);
    long  (*telldir)(void *dh);
    int   (*seekdir)(void *dh, long cookie);
    void  (*closedir)(void *dh);
};

/* ------------------------------------------------------------------ */
/* The one file object (the ledger both spellings share)               */
/* ------------------------------------------------------------------ */

#define TINYCPLAT_STDIO_BUFSIZ 512
#define TINYCPLAT_STDIO_NFILES 12  /* pool size, std streams included */

/* stream flag bits (public: they are the object's state) */
#define TINYCPLAT_SF_USED    0x01
#define TINYCPLAT_SF_READ    0x02
#define TINYCPLAT_SF_WRITE   0x04
#define TINYCPLAT_SF_APPEND  0x08
#define TINYCPLAT_SF_EOF     0x10
#define TINYCPLAT_SF_ERROR   0x20
#define TINYCPLAT_SF_DEV     0x40  /* bound to a device, not a file */
#define TINYCPLAT_SF_WRITING 0x80  /* buffer holds write data */

struct tinycplat_stdio_file {
    unsigned flags;             /* TINYCPLAT_SF_* */
    int fd;                     /* own pool index (the fd spelling) */
    /* device binding (SF_DEV) */
    const struct tinycplat_stdio_dev_ops *dev;
    /* filesystem binding */
    const struct tinycplat_stdio_fs_ops *fsops;
    void *fh;                   /* the binding's handle */
    /* the position ledger: `pos` is the logical position -
     * the offset the next read delivers from / the next write
     * lands at.  The buffer covers [bufbase, bufbase+buflen);
     * in read mode buflen bytes are read-ahead with bufidx
     * consumed, in write mode bufidx bytes are pending in
     * [bufbase, bufbase+bufidx).  pos == bufbase + bufidx in
     * both directions.  Devices have no position; their pos
     * stays 0 and seeking them fails with ESPIPE. */
    long long pos;
    long long bufbase;
    long long bpos;             /* the binding handle's cursor,
                                   as this layer tracks it */
    unsigned buflen, bufidx;
    int ungot;                  /* ungetc byte, -1 when none */
    unsigned char buf[TINYCPLAT_STDIO_BUFSIZ];
};

/* A directory stream: the enumeration ledger, same rule -
 * one object, public, shared by the dirent spellings. */
struct tinycplat_stdio_dir {
    const struct tinycplat_stdio_fs_ops *fsops;
    void *dh;
    struct tinycplat_stdio_dirent cur;
    int has_cur;
};

/* ------------------------------------------------------------------ */
/* Shared state and the shipped bindings                               */
/* ------------------------------------------------------------------ */

/* The service lifecycle states, named by the framework that
 * owns the state machine (the service system's bring-up,
 * supervision and restart).  This surface only consumes the
 * state - it never drives a transition.  The values are
 * ordered so a state query can be a plain integer read.
 * STAGE1 is the two-stage boot's decision wait: the
 * service's first stage is up and holds its snapshot
 * information ready, and the service itself does not exist
 * yet - the program's decision decides whether the full
 * service kernel boots or the recorded snapshot is
 * restored.  It is a wait inside STARTING or RESTARTING,
 * not a step past them, so it sits outside the ordered
 * run. */
enum tinycplat_stdio_svc_state {
    TINYCPLAT_STDIO_SVC_CLOSED = 0,   /* no service */
    TINYCPLAT_STDIO_SVC_STARTING,     /* coming up, not usable */
    TINYCPLAT_STDIO_SVC_READY,        /* usable */
    TINYCPLAT_STDIO_SVC_RESTARTING,   /* was ready, coming back */
    TINYCPLAT_STDIO_SVC_STAGE1 = 4    /* first stage up,
                                       * awaiting the boot
                                       * decision */
};
typedef enum tinycplat_stdio_svc_state tinycplat_stdio_svc_state_t;

struct tinycplat_stdio_options {
    /* Console output sinks for stdout / stderr.  -1 = default
     * (on), 0 = off, 1 = on.  The default console writes to
     * both the serial port and the display text console; a
     * sink whose device is absent (no display attached) drops
     * out of the binding on its own - the binding records what
     * is actually live in the state below. */
    int out_serial;
    int out_display;
    /* Console input source.  The serial port is the default
     * source; a bound keyboard joins it (the stream polls
     * both, first byte wins).  0 turns the serial source off. */
    int in_serial;
};

#define TINYCPLAT_STDIO_F_UP    0x01 /* bring-up has run */
#define TINYCPLAT_STDIO_F_SEROUT 0x02 /* serial sink is live */
#define TINYCPLAT_STDIO_F_DISPOUT 0x04 /* display sink is live */
#define TINYCPLAT_STDIO_F_KBD   0x08 /* a keyboard source is bound */

struct tinycplat_stdio_state {
    unsigned flags;             /* TINYCPLAT_STDIO_F_* */
    struct tinycplat_stdio_options opts;
    const struct tinycplat_stdio_fs_ops *fsops; /* bound fs */
    struct tinycplat_stdio_dev_ops kbd;         /* bound keyboard */
    int kbd_bound;
    /* the service lifecycle gate (below): the framework's
     * state query, bound alongside the file service */
    tinycplat_stdio_svc_state_t (*svc_query)(void *ctx);
    void *svc_ctx;
};

extern struct tinycplat_stdio_state tinycplat_stdio_state;
extern struct tinycplat_stdio_file
    tinycplat_stdio_pool[TINYCPLAT_STDIO_NFILES];

struct tinycplat_stdio_state *tinycplat_stdio_get_state(void);
struct tinycplat_stdio_file *tinycplat_stdio_file_at(int fd);

/* The shipped device bindings (layer 1 handles on the
 * library's own devices, for assembling streams by hand). */
extern const struct tinycplat_stdio_dev_ops tinycplat_stdio_serial_dev;
extern const struct tinycplat_stdio_dev_ops tinycplat_stdio_display_dev;

/* Bind the file service every fopen / open / stat /
 * opendir resolves through.  Until one is bound those calls
 * fail with ENODEV. */
void tinycplat_stdio_bind_fs(const struct tinycplat_stdio_fs_ops *ops);
const struct tinycplat_stdio_fs_ops *tinycplat_stdio_fs(void);

/* The service lifecycle gate.  The file surface serves a
 * service system, and a service that is not READY is not
 * half-usable: with a state query bound, every file call
 * checks the state before it touches the backend -
 *
 *   - a call that would start an operation (fopen / open /
 *     stat / opendir) while the state is not READY fails at
 *     once with ENOTCONN, the named not-ready error;
 *   - a call on a live handle (read / write / seek / fstat /
 *     readdir, and the flush inside close) whose service has
 *     dropped out of READY fails with ECONNRESET, the named
 *     disconnected error; close still releases the local
 *     object.  A backend failure observed while the state is
 *     not READY is reported as ECONNRESET too - the drop,
 *     not the detail, is what the caller can act on;
 *   - nothing waits for the service, nothing falls back to
 *     another backend, and the surface stays unusable until
 *     the state is READY again.
 *
 * The state machine itself - CLOSED / STARTING / READY /
 * RESTARTING and every transition between them - belongs to
 * the framework that supervises the service; a channel
 * backend binds the framework's query here when it binds
 * its ops.  With no query bound the surface serves its
 * backend directly (the state reads READY whenever a
 * backend is bound, CLOSED when none is).
 *
 * The query surface below never touches the service: it
 * reads the bound state only, so it works in every state,
 * including with the service down. */
void tinycplat_stdio_bind_fs_gate(
    tinycplat_stdio_svc_state_t (*query)(void *ctx), void *ctx);
tinycplat_stdio_svc_state_t tinycplat_stdio_fs_state(void);
int tinycplat_stdio_fs_available(void);
const char *tinycplat_stdio_svc_state_name(
    tinycplat_stdio_svc_state_t s);

/* Register the keyboard input source (the input surface's
 * registration point): its ops join the console input mux.
 * Returns 0, or -1 when the ops have no getc. */
int tinycplat_stdio_bind_keyboard(
    const struct tinycplat_stdio_dev_ops *ops);

/* Open a stream over a character device (layer 1): the pool
 * object is bound to the given ops in the given direction
 * ("r" / "w" / "r+").  Returns the object, or NULL when the
 * pool is full.  The standard fclose / close spellings close
 * it (a device close runs no binding call - devices here have
 * no close step). */
struct tinycplat_stdio_file *tinycplat_stdio_open_dev(
    const struct tinycplat_stdio_dev_ops *ops, const char *mode);

/* ------------------------------------------------------------------ */
/* Layer 2 bring-up                                                    */
/* ------------------------------------------------------------------ */

/* Bind stdin / stdout / stderr to the console per the
 * options (NULL = all defaults: output to serial + display,
 * input from serial and any bound keyboard).  Bring-up does
 * only what is missing: a serial console or display the user
 * already brought up through their own surfaces is used as
 * found, never re-initialised.  The standard streams are also
 * bound lazily, with default options, on first use - a bare
 * printf in main works without calling this.  Returns 0 when
 * at least the serial sink is live, < 0 when no output sink
 * could be bound at all. */
int tinycplat_stdio_bringup(const struct tinycplat_stdio_options *opts);

#endif /* TINYCPLAT_STDIO_H */
