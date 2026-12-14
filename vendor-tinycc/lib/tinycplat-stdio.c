/* tinycplat-stdio.c - the stream core of the platform
 * library's stdio surface (tinycplat-stdio.h): the file
 * object pool and its one position ledger, the shipped
 * device bindings (serial, display, the console fan-out /
 * input mux), bring-up, the FILE* and fd spellings of the
 * stream operations, and the stat / directory surfaces.
 * The printf / scanf engines live in tinycplat-stdio-fmt.c
 * and are built on the byte paths exported here.
 *
 * No libc: all copies are explicit loops, in the platform
 * library's standing rule.
 */

#include "tinycplat-stdio.h"
#include "tinycplat-display.h"
#include "tinycplat-pci.h"
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include "tinycplat-stdio-internal.h"

int errno;

struct tinycplat_stdio_state tinycplat_stdio_state;
struct tinycplat_stdio_file
    tinycplat_stdio_pool[TINYCPLAT_STDIO_NFILES];

FILE *const stdin  = &tinycplat_stdio_pool[0];
FILE *const stdout = &tinycplat_stdio_pool[1];
FILE *const stderr = &tinycplat_stdio_pool[2];

struct tinycplat_stdio_state *tinycplat_stdio_get_state(void)
{
    return &tinycplat_stdio_state;
}

struct tinycplat_stdio_file *tinycplat_stdio_file_at(int fd)
{
    if (fd < 0 || fd >= TINYCPLAT_STDIO_NFILES)
        return NULL;
    return &tinycplat_stdio_pool[fd];
}

/* ------------------------------------------------------------------ */
/* Shipped device bindings                                             */
/* ------------------------------------------------------------------ */

/* The serial port.  Output follows the console convention of
 * the platform library (a '\n' is sent as CRLF, the way
 * tinycplat_puts does it); input is the raw poll of layer 1. */
static long sio_serial_write(void *ctx, const char *buf, unsigned long n)
{
    unsigned long i;
    (void)ctx;
    for (i = 0; i < n; i++) {
        if (buf[i] == '\n')
            tinycplat_serial_putc('\r');
        tinycplat_serial_putc(buf[i]);
    }
    return (long)n;
}

static int sio_serial_getc(void *ctx)
{
    (void)ctx;
    return tinycplat_serial_getc();
}

static int sio_serial_available(void *ctx)
{
    (void)ctx;
    /* the UART's FIFO depth is not readable through layer 1 */
    return -1;
}

const struct tinycplat_stdio_dev_ops tinycplat_stdio_serial_dev = {
    sio_serial_write, sio_serial_getc, sio_serial_available, 0
};

/* The display text console: output only, through the display
 * surface's own text console.  A write with no live mode is
 * an error, so a fan-out binding can tell the sink is dark. */
static long sio_display_write(void *ctx, const char *buf, unsigned long n)
{
    unsigned long i;
    (void)ctx;
    if (!(tinycplat_disp_state.flags & TINYCPLAT_DISP_F_MODE))
        return -1;
    for (i = 0; i < n; i++)
        tinycplat_disp_putc(buf[i]);
    return (long)n;
}

const struct tinycplat_stdio_dev_ops tinycplat_stdio_display_dev = {
    sio_display_write, 0, 0, 0
};

/* The console output binding behind stdout / stderr: fan out
 * to the sinks bring-up found live.  Succeeds when at least
 * one sink took the bytes. */
static long sio_console_write(void *ctx, const char *buf, unsigned long n)
{
    int took = 0;
    (void)ctx;
    if (tinycplat_stdio_state.flags & TINYCPLAT_STDIO_F_SEROUT)
        if (sio_serial_write(0, buf, n) >= 0)
            took = 1;
    if (tinycplat_stdio_state.flags & TINYCPLAT_STDIO_F_DISPOUT)
        if (sio_display_write(0, buf, n) >= 0)
            took = 1;
    return took ? (long)n : -1;
}

static const struct tinycplat_stdio_dev_ops sio_console_out_ops = {
    sio_console_write, 0, 0, 0
};

/* The console input binding behind stdin: the bound keyboard
 * is polled first, then the serial port (whichever the
 * options left on); first byte wins. */
static int sio_console_getc(void *ctx)
{
    int c;
    (void)ctx;
    if (tinycplat_stdio_state.kbd_bound &&
        tinycplat_stdio_state.kbd.getc) {
        c = tinycplat_stdio_state.kbd.getc(
            tinycplat_stdio_state.kbd.ctx);
        if (c != -1)
            return c;
    }
    if (tinycplat_stdio_state.opts.in_serial != 0)
        return tinycplat_serial_getc();
    return -1;
}

static int sio_console_available(void *ctx)
{
    int a, b = -1;
    (void)ctx;
    if (tinycplat_stdio_state.kbd_bound &&
        tinycplat_stdio_state.kbd.available) {
        a = tinycplat_stdio_state.kbd.available(
            tinycplat_stdio_state.kbd.ctx);
        if (a > 0)
            return a;
        b = a;
    }
    return b;
}

static const struct tinycplat_stdio_dev_ops sio_console_in_ops = {
    0, sio_console_getc, sio_console_available, 0
};

/* ------------------------------------------------------------------ */
/* Bindings and bring-up                                               */
/* ------------------------------------------------------------------ */

void tinycplat_stdio_bind_fs(const struct tinycplat_stdio_fs_ops *ops)
{
    tinycplat_stdio_state.fsops = ops;
}

const struct tinycplat_stdio_fs_ops *tinycplat_stdio_fs(void)
{
    return tinycplat_stdio_state.fsops;
}

/* ------------------------------------------------------------------ */
/* The service lifecycle gate (the contract is in the header):       */
/* this layer consumes the framework's state, it never drives it.    */
/* ------------------------------------------------------------------ */

void tinycplat_stdio_bind_fs_gate(
    tinycplat_stdio_svc_state_t (*query)(void *ctx), void *ctx)
{
    tinycplat_stdio_state.svc_query = query;
    tinycplat_stdio_state.svc_ctx = ctx;
}

tinycplat_stdio_svc_state_t tinycplat_stdio_fs_state(void)
{
    if (!tinycplat_stdio_state.fsops)
        return TINYCPLAT_STDIO_SVC_CLOSED;
    if (tinycplat_stdio_state.svc_query)
        return tinycplat_stdio_state.svc_query(
            tinycplat_stdio_state.svc_ctx);
    return TINYCPLAT_STDIO_SVC_READY;
}

int tinycplat_stdio_fs_available(void)
{
    return tinycplat_stdio_fs_state() == TINYCPLAT_STDIO_SVC_READY;
}

const char *tinycplat_stdio_svc_state_name(
    tinycplat_stdio_svc_state_t s)
{
    switch (s) {
    case TINYCPLAT_STDIO_SVC_CLOSED:    return "closed";
    case TINYCPLAT_STDIO_SVC_STARTING:  return "starting";
    case TINYCPLAT_STDIO_SVC_READY:     return "ready";
    case TINYCPLAT_STDIO_SVC_RESTARTING: return "restarting";
    case TINYCPLAT_STDIO_SVC_STAGE1:    return "stage1";
    default:                            return "unknown";
    }
}

/* a call that would start an operation: no backend bound is
 * ENODEV, a service not READY is the named not-ready error */
static int sio_gate_new(void)
{
    if (!tinycplat_stdio_state.fsops) {
        errno = ENODEV;
        return -1;
    }
    if (tinycplat_stdio_fs_state() != TINYCPLAT_STDIO_SVC_READY) {
        errno = ENOTCONN;
        return -1;
    }
    return 0;
}

/* a call on a live handle: a service out of READY is the
 * named disconnected error */
static int sio_gate_live(void)
{
    if (tinycplat_stdio_fs_state() != TINYCPLAT_STDIO_SVC_READY) {
        errno = ECONNRESET;
        return -1;
    }
    return 0;
}

/* the errno for a backend failure: a failure observed while
 * the service is out of READY is the drop, reported as the
 * disconnected error; in READY it is a plain I/O error */
static int sio_failure_errno(void)
{
    return tinycplat_stdio_fs_state() == TINYCPLAT_STDIO_SVC_READY
           ? EIO : ECONNRESET;
}

int tinycplat_stdio_bind_keyboard(
    const struct tinycplat_stdio_dev_ops *ops)
{
    if (!ops || !ops->getc)
        return -1;
    tinycplat_stdio_state.kbd = *ops;
    tinycplat_stdio_state.kbd_bound = 1;
    tinycplat_stdio_state.flags |= TINYCPLAT_STDIO_F_KBD;
    return 0;
}

static void sio_bind_std(struct tinycplat_stdio_file *f, int fd,
                         const struct tinycplat_stdio_dev_ops *ops,
                         unsigned dirflag)
{
    int i;
    f->flags = TINYCPLAT_SF_USED | TINYCPLAT_SF_DEV | dirflag;
    f->fd = fd;
    f->dev = ops;
    f->fsops = 0;
    f->fh = 0;
    f->pos = f->bufbase = f->bpos = 0;
    f->buflen = f->bufidx = 0;
    f->ungot = -1;
    for (i = 0; i < TINYCPLAT_STDIO_BUFSIZ; i++)
        f->buf[i] = 0;
}

int tinycplat_stdio_bringup(const struct tinycplat_stdio_options *opts)
{
    struct tinycplat_stdio_options o;
    o.out_serial = -1;
    o.out_display = -1;
    o.in_serial = -1;
    if (opts) {
        o = *opts;
    }
    if (tinycplat_stdio_state.flags & TINYCPLAT_STDIO_F_UP)
        return 0;               /* already up: nothing redone */
    tinycplat_stdio_state.opts = o;

    if (o.out_serial != 0 || o.in_serial != 0) {
        tinycplat_console_bringup(NULL);
        if (o.out_serial != 0)
            tinycplat_stdio_state.flags |= TINYCPLAT_STDIO_F_SEROUT;
    }
    if (o.out_display != 0) {
        /* the display layer builds on the PCIe host: bring
         * the host up first (the display suite's own order),
         * unless the user already did */
        if (!(tinycplat_disp_state.flags & TINYCPLAT_DISP_F_MODE) &&
            !(tinycplat_pci_state.flags & TINYCPLAT_PCI_F_HOST)) {
            struct tinycplat_pci_options po;
            unsigned i;
            for (i = 0; i < sizeof(po); i++)
                ((unsigned char *)&po)[i] = 0;
#if defined(TINYCPLAT_ARCH_X86_64)
            po.parse_acpi = 1;
#endif
            tinycplat_pci_bringup(&po);
        }
        if ((tinycplat_disp_state.flags & TINYCPLAT_DISP_F_MODE) ||
            tinycplat_disp_open(NULL) == 0)
            tinycplat_stdio_state.flags |= TINYCPLAT_STDIO_F_DISPOUT;
        /* a dark display drops out of the binding on its own;
         * the serial sink carries the console alone */
    }

    sio_bind_std(&tinycplat_stdio_pool[0], 0, &sio_console_in_ops,
                 TINYCPLAT_SF_READ);
    sio_bind_std(&tinycplat_stdio_pool[1], 1, &sio_console_out_ops,
                 TINYCPLAT_SF_WRITE);
    sio_bind_std(&tinycplat_stdio_pool[2], 2, &sio_console_out_ops,
                 TINYCPLAT_SF_WRITE);
    tinycplat_stdio_state.flags |= TINYCPLAT_STDIO_F_UP;
    return (tinycplat_stdio_state.flags &
            (TINYCPLAT_STDIO_F_SEROUT | TINYCPLAT_STDIO_F_DISPOUT))
        ? 0 : -1;
}

void __tinycplat_sio_ensure(void)
{
    if (!(tinycplat_stdio_state.flags & TINYCPLAT_STDIO_F_UP))
        tinycplat_stdio_bringup(NULL);
}

/* ------------------------------------------------------------------ */
/* Pool allocation                                                     */
/* ------------------------------------------------------------------ */

static struct tinycplat_stdio_file *sio_alloc(void)
{
    int i, fd;
    /* user files take slots from 3 up; the std slots are the
     * fallback, as on a hosted system an fd is an fd */
    for (i = 0; i < TINYCPLAT_STDIO_NFILES; i++) {
        fd = (i + 3) % TINYCPLAT_STDIO_NFILES;
        if (!(tinycplat_stdio_pool[fd].flags & TINYCPLAT_SF_USED))
            return &tinycplat_stdio_pool[fd];
    }
    return NULL;
}

static void sio_reset(struct tinycplat_stdio_file *f, int fd)
{
    int i;
    f->flags = TINYCPLAT_SF_USED;
    f->fd = fd;
    f->dev = 0;
    f->fsops = 0;
    f->fh = 0;
    f->pos = f->bufbase = f->bpos = 0;
    f->buflen = f->bufidx = 0;
    f->ungot = -1;
    for (i = 0; i < TINYCPLAT_STDIO_BUFSIZ; i++)
        f->buf[i] = 0;
}

struct tinycplat_stdio_file *tinycplat_stdio_open_dev(
    const struct tinycplat_stdio_dev_ops *ops, const char *mode)
{
    struct tinycplat_stdio_file *f;
    unsigned dirflag = 0;
    if (!ops || !mode)
        return NULL;
    if (mode[0] == 'r')
        dirflag = TINYCPLAT_SF_READ;
    else if (mode[0] == 'w' || mode[0] == 'a')
        dirflag = TINYCPLAT_SF_WRITE;
    else
        return NULL;
    if (mode[1] == '+' || (mode[1] && mode[2] == '+'))
        dirflag = TINYCPLAT_SF_READ | TINYCPLAT_SF_WRITE;
    f = sio_alloc();
    if (!f)
        return NULL;
    sio_reset(f, (int)(f - tinycplat_stdio_pool));
    f->flags |= TINYCPLAT_SF_DEV | dirflag;
    f->dev = ops;
    return f;
}

/* ------------------------------------------------------------------ */
/* The byte paths (the ledger lives here)                              */
/* ------------------------------------------------------------------ */

static int sio_fs_seek(struct tinycplat_stdio_file *f, long long target)
{
    long long np;
    if (sio_gate_live() != 0) {
        f->flags |= TINYCPLAT_SF_ERROR;
        return -1;
    }
    np = f->fsops->seek(f->fh, target, SEEK_SET);
    if (np < 0) {
        f->flags |= TINYCPLAT_SF_ERROR;
        errno = sio_failure_errno();
        return -1;
    }
    f->pos = f->bufbase = f->bpos = np;
    f->buflen = f->bufidx = 0;
    return 0;
}

/* flush pending write data; the buffer's bytes belong at
 * bufbase (at the end of file for an append stream).  The
 * buffer's direction is not changed: emptying the buffer is
 * all flush does to a writing stream.  On a reading stream
 * flush discards read-ahead and resyncs the handle to the
 * logical position. */
int __tinycplat_sio_flush(FILE *f)
{
    long done;
    if (!f || (f->flags & TINYCPLAT_SF_DEV))
        return 0;
    /* a flush that would touch the backend is a live-handle
     * call: with the service out of READY it fails with the
     * disconnected error; a flush with nothing to move does
     * not touch the backend and does not fail */
    if (((f->flags & TINYCPLAT_SF_WRITING) && f->bufidx) ||
        (!(f->flags & TINYCPLAT_SF_WRITING) && f->buflen &&
         f->bpos != f->pos)) {
        if (sio_gate_live() != 0) {
            f->flags |= TINYCPLAT_SF_ERROR;
            return EOF;
        }
    }
    if (!(f->flags & TINYCPLAT_SF_WRITING)) {
        if (f->buflen) {
            f->buflen = f->bufidx = 0;
            if (f->bpos != f->pos)
                return sio_fs_seek(f, f->pos);
        }
        return 0;
    }
    if (f->bufidx == 0)
        return 0;
    if (f->flags & TINYCPLAT_SF_APPEND) {
        long long end = f->fsops->seek(f->fh, 0, SEEK_END);
        if (end < 0) {
            f->flags |= TINYCPLAT_SF_ERROR;
            errno = sio_failure_errno();
            return EOF;
        }
        f->bufbase = end;
        f->bpos = end;
    } else if (f->bpos != f->bufbase) {
        /* put the handle's cursor at the buffer's base
         * without touching the buffer bookkeeping */
        long long np = f->fsops->seek(f->fh, f->bufbase, SEEK_SET);
        if (np < 0) {
            f->flags |= TINYCPLAT_SF_ERROR;
            errno = sio_failure_errno();
            return EOF;
        }
        f->bpos = np;
    }
    done = f->fsops->write(f->fh, f->buf, f->bufidx);
    if (done < 0 || (unsigned)done != f->bufidx) {
        f->flags |= TINYCPLAT_SF_ERROR;
        errno = sio_failure_errno();
        return EOF;
    }
    f->bufbase += f->bufidx;
    f->bpos = f->bufbase;
    f->pos = f->bufbase;
    f->bufidx = 0;
    f->buflen = 0;
    return 0;
}

/* switch a file stream's buffer to the writing direction */
static int sio_to_writing(FILE *f)
{
    if (f->flags & TINYCPLAT_SF_WRITING)
        return 0;
    /* drop read-ahead and put the handle's cursor back at
     * the logical position before any byte lands */
    f->buflen = f->bufidx = 0;
    if (f->bpos != f->pos)
        if (sio_fs_seek(f, f->pos) != 0)
            return -1;
    f->bufbase = f->pos;
    f->flags |= TINYCPLAT_SF_WRITING;
    return 0;
}

/* switch to the reading direction (flush first) */
static int sio_to_reading(FILE *f)
{
    if (!(f->flags & TINYCPLAT_SF_WRITING))
        return 0;
    if (__tinycplat_sio_flush(f) != 0)
        return -1;
    f->flags &= ~TINYCPLAT_SF_WRITING;
    f->buflen = f->bufidx = 0;
    f->bufbase = f->pos;
    return 0;
}

static int sio_refill(FILE *f)
{
    long n;
    if (sio_gate_live() != 0) {
        f->flags |= TINYCPLAT_SF_ERROR;
        return EOF;
    }
    if (f->bpos != f->pos)
        if (sio_fs_seek(f, f->pos) != 0)
            return EOF;
    n = f->fsops->read(f->fh, f->buf, TINYCPLAT_STDIO_BUFSIZ);
    if (n < 0) {
        f->flags |= TINYCPLAT_SF_ERROR;
        errno = sio_failure_errno();
        return EOF;
    }
    if (n == 0) {
        f->flags |= TINYCPLAT_SF_EOF;
        return EOF;
    }
    f->bufbase = f->pos;
    f->buflen = (unsigned)n;
    f->bufidx = 0;
    f->bpos = f->pos + n;
    return 0;
}

int __tinycplat_sio_getc(FILE *f)
{
    __tinycplat_sio_ensure();
    if (!f || !(f->flags & TINYCPLAT_SF_READ)) {
        errno = EBADF;
        return EOF;
    }
    if (f->ungot >= 0) {
        int c = f->ungot;
        f->ungot = -1;
        if (!(f->flags & TINYCPLAT_SF_DEV))
            f->pos++;
        return c;
    }
    if (f->flags & TINYCPLAT_SF_DEV) {
        if (!f->dev || !f->dev->getc) {
            f->flags |= TINYCPLAT_SF_ERROR;
            return EOF;
        }
        for (;;) {
            int c = f->dev->getc(f->dev->ctx);
            if (c >= 0)
                return c;
            if (c == -2) {
                f->flags |= TINYCPLAT_SF_EOF;
                return EOF;
            }
            /* -1: not yet - a console read blocks by polling */
        }
    }
    if (sio_to_reading(f) != 0)
        return EOF;
    if (f->bufidx < f->buflen && sio_gate_live() != 0) {
        /* read-ahead is the dead life's data once the
         * service has dropped: the refill path gates on
         * the way in, and the buffered path must gate on
         * the way out too, or a live handle keeps serving
         * the old daemon's bytes after the drop and the
         * lifecycle contract (a live handle's next call
         * fails ECONNRESET) is unobservable until the
         * buffer drains - measured on the peer seat, whose
         * kill leg reads one byte, kills the daemon and
         * reads the same handle again. */
        f->buflen = f->bufidx = 0;
        f->flags |= TINYCPLAT_SF_ERROR;
        return EOF;
    }

    if (f->bufidx >= f->buflen)
        if (sio_refill(f) == EOF)
            return EOF;
    f->pos++;
    return f->buf[f->bufidx++];
}

int __tinycplat_sio_ungetc(int c, FILE *f)
{
    if (!f || c == EOF)
        return EOF;
    if (f->ungot >= 0)
        return EOF;             /* one byte is the guarantee */
    f->ungot = c;
    f->flags &= ~TINYCPLAT_SF_EOF;
    if (!(f->flags & TINYCPLAT_SF_DEV) && f->pos > 0)
        f->pos--;
    return c;
}

int __tinycplat_sio_putc(int c, FILE *f)
{
    __tinycplat_sio_ensure();
    if (!f || !(f->flags & TINYCPLAT_SF_WRITE)) {
        errno = EBADF;
        return EOF;
    }
    if (f->flags & TINYCPLAT_SF_DEV) {
        char ch = (char)c;
        if (!f->dev || !f->dev->write ||
            f->dev->write(f->dev->ctx, &ch, 1) != 1) {
            f->flags |= TINYCPLAT_SF_ERROR;
            return EOF;
        }
        return c;
    }
    if (sio_to_writing(f) != 0)
        return EOF;
    f->buf[f->bufidx++] = (unsigned char)c;
    f->pos++;
    if (f->bufidx >= TINYCPLAT_STDIO_BUFSIZ)
        if (__tinycplat_sio_flush(f) != 0)
            return EOF;
    return c;
}

long __tinycplat_sio_write(FILE *f, const char *buf, unsigned long n)
{
    unsigned long done = 0;
    __tinycplat_sio_ensure();
    if (!f || !(f->flags & TINYCPLAT_SF_WRITE)) {
        errno = EBADF;
        return -1;
    }
    if (f->flags & TINYCPLAT_SF_DEV) {
        long w;
        if (!f->dev || !f->dev->write) {
            f->flags |= TINYCPLAT_SF_ERROR;
            return -1;
        }
        w = f->dev->write(f->dev->ctx, buf, n);
        if (w < 0)
            f->flags |= TINYCPLAT_SF_ERROR;
        return w;
    }
    if (sio_gate_live() != 0) {
        f->flags |= TINYCPLAT_SF_ERROR;
        return -1;
    }
    if (sio_to_writing(f) != 0)
        return -1;
    while (done < n) {
        if (f->bufidx == 0 && (n - done) >= TINYCPLAT_STDIO_BUFSIZ) {
            /* large chunk: flush-through direct write */
            long w;
            if (f->flags & TINYCPLAT_SF_APPEND) {
                long long end = f->fsops->seek(f->fh, 0, SEEK_END);
                if (end < 0) {
                    f->flags |= TINYCPLAT_SF_ERROR;
                    errno = sio_failure_errno();
                    return -1;
                }
                f->bufbase = f->bpos = f->pos = end;
            } else if (f->bpos != f->pos) {
                if (sio_fs_seek(f, f->pos) != 0)
                    return -1;
                f->flags |= TINYCPLAT_SF_WRITING;
            }
            w = f->fsops->write(f->fh, buf + done,
                                (n - done) > 65536 ? 65536
                                                   : (n - done));
            if (w <= 0) {
                f->flags |= TINYCPLAT_SF_ERROR;
                errno = sio_failure_errno();
                return done ? (long)done : -1;
            }
            done += (unsigned long)w;
            f->pos += w;
            f->bufbase = f->bpos = f->pos;
            continue;
        }
        {
            unsigned space = TINYCPLAT_STDIO_BUFSIZ - f->bufidx;
            unsigned take = (n - done) < space ? (unsigned)(n - done)
                                               : space;
            unsigned i;
            for (i = 0; i < take; i++)
                f->buf[f->bufidx + i] = (unsigned char)buf[done + i];
            f->bufidx += take;
            f->pos += take;
            done += take;
            if (f->bufidx >= TINYCPLAT_STDIO_BUFSIZ)
                if (__tinycplat_sio_flush(f) != 0)
                    return done ? (long)done : -1;
        }
    }
    return (long)done;
}

/* shared read path: fill_all distinguishes fread (read the
 * whole request unless EOF/error) from read (one pass) */
static long sio_read_core(FILE *f, char *buf, unsigned long n,
                          int fill_all)
{
    unsigned long done = 0;
    if (!f || !(f->flags & TINYCPLAT_SF_READ)) {
        errno = EBADF;
        return -1;
    }
    if (f->ungot >= 0 && n > 0) {
        buf[0] = (char)__tinycplat_sio_getc(f);
        done = 1;
        if (!fill_all)
            return 1;
    }
    if (f->flags & TINYCPLAT_SF_DEV) {
        while (done < n) {
            int c = __tinycplat_sio_getc(f);
            if (c == EOF)
                break;
            buf[done++] = (char)c;
            if (!fill_all)
                break;
        }
        return (long)done;
    }
    if (sio_to_reading(f) != 0)
        return -1;
    while (done < n) {
        if (f->bufidx < f->buflen) {
            unsigned avail;
            if (sio_gate_live() != 0) {
                /* same rule as the getc path: buffered
                 * bytes are the dead life's once the
                 * service has dropped */
                f->buflen = f->bufidx = 0;
                f->flags |= TINYCPLAT_SF_ERROR;
                return done ? (long)done : -1;
            }
            avail = f->buflen - f->bufidx;

            unsigned take = (n - done) < avail ? (unsigned)(n - done)
                                               : avail;
            unsigned i;
            for (i = 0; i < take; i++)
                buf[done + i] = (char)f->buf[f->bufidx + i];
            f->bufidx += take;
            f->pos += take;
            done += take;
            if (!fill_all)
                break;
            continue;
        }
        if ((n - done) >= TINYCPLAT_STDIO_BUFSIZ && fill_all) {
            long r;
            if (f->bpos != f->pos)
                if (sio_fs_seek(f, f->pos) != 0)
                    return done ? (long)done : -1;
            if (sio_gate_live() != 0) {
                f->flags |= TINYCPLAT_SF_ERROR;
                return done ? (long)done : -1;
            }
            r = f->fsops->read(f->fh, buf + done, n - done);
            if (r < 0) {
                f->flags |= TINYCPLAT_SF_ERROR;
                errno = sio_failure_errno();
                return done ? (long)done : -1;
            }
            if (r == 0) {
                f->flags |= TINYCPLAT_SF_EOF;
                break;
            }
            f->pos += r;
            f->bufbase = f->bpos = f->pos;
            done += (unsigned long)r;
            continue;           /* loop: filled or short, the
                                   while condition decides */
        }
        if (sio_refill(f) == EOF)
            break;
        if (!fill_all) {
            /* loop once more to serve from the fresh buffer */
            if (f->bufidx < f->buflen)
                continue;
            break;
        }
    }
    return (long)done;
}

/* ------------------------------------------------------------------ */
/* Opening and closing (both spellings, one object)                    */
/* ------------------------------------------------------------------ */

static int sio_parse_fopen_mode(const char *mode, unsigned *fsflags,
                                unsigned *dirflag)
{
    unsigned ff = 0, df = 0;
    int i;
    if (!mode)
        return -1;
    switch (mode[0]) {
    case 'r': ff = 0;                     df = TINYCPLAT_SF_READ; break;
    case 'w': ff = TINYCPLAT_STDIO_FS_CREATE | TINYCPLAT_STDIO_FS_TRUNC;
              df = TINYCPLAT_SF_WRITE; break;
    case 'a': ff = TINYCPLAT_STDIO_FS_CREATE | TINYCPLAT_STDIO_FS_APPEND;
              df = TINYCPLAT_SF_WRITE | TINYCPLAT_SF_APPEND; break;
    default: return -1;
    }
    for (i = 1; mode[i]; i++) {
        if (mode[i] == '+') {
            df |= TINYCPLAT_SF_READ | TINYCPLAT_SF_WRITE;
            ff |= TINYCPLAT_STDIO_FS_READ | TINYCPLAT_STDIO_FS_WRITE;
        } else if (mode[i] == 'x') {
            ff |= TINYCPLAT_STDIO_FS_EXCL;
        } else if (mode[i] != 'b') {
            return -1;
        }
    }
    if (mode[0] == 'r')
        ff |= TINYCPLAT_STDIO_FS_READ;
    else
        ff |= TINYCPLAT_STDIO_FS_WRITE;
    if (df & TINYCPLAT_SF_READ)
        ff |= TINYCPLAT_STDIO_FS_READ;
    if (df & TINYCPLAT_SF_WRITE)
        ff |= TINYCPLAT_STDIO_FS_WRITE;
    *fsflags = ff;
    *dirflag = df;
    return 0;
}

static FILE *sio_open_common(const char *path, unsigned fsflags,
                             unsigned dirflag)
{
    struct tinycplat_stdio_file *f;
    void *fh;
    int err = 0;
    if (sio_gate_new() != 0)
        return NULL;
    fh = tinycplat_stdio_state.fsops->open(path, fsflags, &err);
    if (!fh) {
        errno = err ? err : ENOENT;
        return NULL;
    }
    f = sio_alloc();
    if (!f) {
        tinycplat_stdio_state.fsops->close(fh);
        errno = EMFILE;
        return NULL;
    }
    sio_reset(f, (int)(f - tinycplat_stdio_pool));
    f->flags |= dirflag;
    f->fsops = tinycplat_stdio_state.fsops;
    f->fh = fh;
    if (dirflag & TINYCPLAT_SF_APPEND) {
        long long end = f->fsops->seek(fh, 0, SEEK_END);
        if (end >= 0)
            f->pos = f->bufbase = f->bpos = end;
    }
    return f;
}

FILE *fopen(const char *path, const char *mode)
{
    unsigned ff, df;
    if (sio_parse_fopen_mode(mode, &ff, &df) != 0) {
        errno = EINVAL;
        return NULL;
    }
    return sio_open_common(path, ff, df);
}

int open(const char *path, int flags, ...)
{
    unsigned ff = 0, df = 0;
    FILE *f;
    switch (flags & O_ACCMODE) {
    case O_RDONLY: df = TINYCPLAT_SF_READ;
                   ff = TINYCPLAT_STDIO_FS_READ; break;
    case O_WRONLY: df = TINYCPLAT_SF_WRITE;
                   ff = TINYCPLAT_STDIO_FS_WRITE; break;
    case O_RDWR:   df = TINYCPLAT_SF_READ | TINYCPLAT_SF_WRITE;
                   ff = TINYCPLAT_STDIO_FS_READ |
                        TINYCPLAT_STDIO_FS_WRITE; break;
    default: errno = EINVAL; return -1;
    }
    if (flags & O_CREAT)  ff |= TINYCPLAT_STDIO_FS_CREATE;
    if (flags & O_TRUNC)  ff |= TINYCPLAT_STDIO_FS_TRUNC;
    if (flags & O_EXCL)   ff |= TINYCPLAT_STDIO_FS_EXCL;
    if (flags & O_APPEND) {
        ff |= TINYCPLAT_STDIO_FS_APPEND;
        df |= TINYCPLAT_SF_APPEND;
    }
    f = sio_open_common(path, ff, df);
    return f ? f->fd : -1;
}

static int sio_close_obj(struct tinycplat_stdio_file *f)
{
    int rc = 0;
    if (f->flags & TINYCPLAT_SF_DEV) {
        f->flags = 0;
        f->dev = 0;
        return 0;
    }
    if (sio_gate_live() != 0) {
        /* the service is gone: the local object is still
         * released, the backend close is not attempted, and
         * the caller sees the disconnected error */
        f->flags = 0;
        f->fsops = 0;
        f->fh = 0;
        return EOF;
    }
    if ((f->flags & TINYCPLAT_SF_WRITING) && f->bufidx)
        if (__tinycplat_sio_flush(f) != 0)
            rc = EOF;
    if (f->fsops && f->fh)
        if (f->fsops->close(f->fh) != 0)
            rc = EOF;
    f->flags = 0;
    f->fsops = 0;
    f->fh = 0;
    return rc;
}

int fclose(FILE *f)
{
    if (!f || !(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return EOF;
    }
    return sio_close_obj(f);
}

int close(int fd)
{
    struct tinycplat_stdio_file *f = tinycplat_stdio_file_at(fd);
    if (!f || !(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return -1;
    }
    return sio_close_obj(f) == 0 ? 0 : -1;
}

int fileno(FILE *f)
{
    if (!f)
        return -1;
    return f->fd;
}

FILE *fdopen(int fd, const char *mode)
{
    struct tinycplat_stdio_file *f = tinycplat_stdio_file_at(fd);
    unsigned ff, df;
    if (!f || !(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return NULL;
    }
    if (sio_parse_fopen_mode(mode, &ff, &df) != 0) {
        errno = EINVAL;
        return NULL;
    }
    /* the mode must not widen the object's direction */
    if ((df & TINYCPLAT_SF_READ) && !(f->flags & TINYCPLAT_SF_READ)) {
        errno = EINVAL;
        return NULL;
    }
    if ((df & TINYCPLAT_SF_WRITE) && !(f->flags & TINYCPLAT_SF_WRITE)) {
        errno = EINVAL;
        return NULL;
    }
    return f;
}

/* ------------------------------------------------------------------ */
/* Stream operations                                                   */
/* ------------------------------------------------------------------ */

int fflush(FILE *f)
{
    if (!f) {
        int i, rc = 0;
        for (i = 0; i < TINYCPLAT_STDIO_NFILES; i++)
            if (tinycplat_stdio_pool[i].flags & TINYCPLAT_SF_USED)
                if (__tinycplat_sio_flush(&tinycplat_stdio_pool[i])
                    != 0)
                    rc = EOF;
        return rc;
    }
    if (!(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return EOF;
    }
    return __tinycplat_sio_flush(f);
}

int fgetc(FILE *f) { return __tinycplat_sio_getc(f); }
int getc(FILE *f)  { return __tinycplat_sio_getc(f); }
int getchar(void)  { return __tinycplat_sio_getc(stdin); }
int ungetc(int c, FILE *f) { return __tinycplat_sio_ungetc(c, f); }

int fputc(int c, FILE *f) { return __tinycplat_sio_putc(c, f); }
int putc(int c, FILE *f)  { return __tinycplat_sio_putc(c, f); }
int putchar(int c)        { return __tinycplat_sio_putc(c, stdout); }

char *fgets(char *s, int n, FILE *f)
{
    int i = 0;
    if (!s || n <= 0) {
        errno = EINVAL;
        return NULL;
    }
    if (n == 1) {
        s[0] = 0;
        return s;
    }
    while (i < n - 1) {
        int c = __tinycplat_sio_getc(f);
        if (c == EOF) {
            if (i == 0)
                return NULL;
            break;
        }
        s[i++] = (char)c;
        if (c == '\n')
            break;
    }
    s[i] = 0;
    return s;
}

int fputs(const char *s, FILE *f)
{
    unsigned long n = 0;
    while (s[n])
        n++;
    return __tinycplat_sio_write(f, s, n) == (long)n ? 0 : EOF;
}

int puts(const char *s)
{
    if (fputs(s, stdout) == EOF)
        return EOF;
    if (__tinycplat_sio_putc('\n', stdout) == EOF)
        return EOF;
    return 0;
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *f)
{
    long got;
    if (size == 0 || nmemb == 0)
        return 0;
    got = sio_read_core(f, (char *)ptr, size * nmemb, 1);
    if (got < 0)
        return 0;
    return (size_t)got / size;
}

size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *f)
{
    long w;
    if (size == 0 || nmemb == 0)
        return 0;
    w = __tinycplat_sio_write(f, (const char *)ptr, size * nmemb);
    if (w < 0)
        return 0;
    return (size_t)w / size;
}

ssize_t read(int fd, void *buf, size_t n)
{
    struct tinycplat_stdio_file *f = tinycplat_stdio_file_at(fd);
    if (!f || !(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return -1;
    }
    return (ssize_t)sio_read_core(f, (char *)buf, n, 0);
}

ssize_t write(int fd, const void *buf, size_t n)
{
    struct tinycplat_stdio_file *f = tinycplat_stdio_file_at(fd);
    if (!f || !(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return -1;
    }
    return (ssize_t)__tinycplat_sio_write(f, (const char *)buf, n);
}

/* ------------------------------------------------------------------ */
/* Positioning                                                         */
/* ------------------------------------------------------------------ */

static int sio_seek_obj(struct tinycplat_stdio_file *f,
                        long long off, int whence)
{
    long long np;
    if (f->flags & TINYCPLAT_SF_DEV) {
        errno = ESPIPE;
        return -1;
    }
    if (sio_gate_live() != 0) {
        f->flags |= TINYCPLAT_SF_ERROR;
        return -1;
    }
    if ((f->flags & TINYCPLAT_SF_WRITING) && f->bufidx)
        if (__tinycplat_sio_flush(f) != 0)
            return -1;
    f->buflen = f->bufidx = 0;
    f->flags &= ~(TINYCPLAT_SF_WRITING | TINYCPLAT_SF_EOF);
    f->ungot = -1;
    if (whence == SEEK_CUR) {
        /* the handle's cursor may sit past pos (read-ahead):
         * relative seeks are computed from the logical pos */
        np = f->fsops->seek(f->fh, f->pos + off, SEEK_SET);
    } else {
        np = f->fsops->seek(f->fh, off, whence);
    }
    if (np < 0) {
        f->flags |= TINYCPLAT_SF_ERROR;
        errno = sio_failure_errno();
        return -1;
    }
    f->pos = f->bufbase = f->bpos = np;
    return 0;
}

int fseek(FILE *f, long offset, int whence)
{
    if (!f || !(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return -1;
    }
    return sio_seek_obj(f, offset, whence);
}

long ftell(FILE *f)
{
    if (!f || !(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return -1;
    }
    if (f->flags & TINYCPLAT_SF_DEV) {
        errno = ESPIPE;
        return -1;
    }
    return (long)f->pos;
}

void rewind(FILE *f)
{
    if (!f)
        return;
    sio_seek_obj(f, 0, SEEK_SET);
    clearerr(f);
}

int fgetpos(FILE *f, fpos_t *pos)
{
    if (!f || !pos || !(f->flags & TINYCPLAT_SF_USED) ||
        (f->flags & TINYCPLAT_SF_DEV)) {
        errno = ESPIPE;
        return -1;
    }
    *pos = f->pos;
    return 0;
}

int fsetpos(FILE *f, const fpos_t *pos)
{
    if (!f || !pos)
        return -1;
    return fseek(f, (long)*pos, SEEK_SET);
}

off_t lseek(int fd, off_t offset, int whence)
{
    struct tinycplat_stdio_file *f = tinycplat_stdio_file_at(fd);
    if (!f || !(f->flags & TINYCPLAT_SF_USED)) {
        errno = EBADF;
        return -1;
    }
    if (sio_seek_obj(f, offset, whence) != 0)
        return -1;
    return (off_t)f->pos;
}

/* ------------------------------------------------------------------ */
/* Indicators                                                          */
/* ------------------------------------------------------------------ */

void clearerr(FILE *f)
{
    if (f)
        f->flags &= ~(TINYCPLAT_SF_EOF | TINYCPLAT_SF_ERROR);
}

int feof(FILE *f)
{
    return f ? !!(f->flags & TINYCPLAT_SF_EOF) : 0;
}

int ferror(FILE *f)
{
    return f ? !!(f->flags & TINYCPLAT_SF_ERROR) : 0;
}

/* ------------------------------------------------------------------ */
/* Status                                                              */
/* ------------------------------------------------------------------ */

static void sio_stat_convert(const struct tinycplat_stdio_stat *ts,
                             struct stat *st)
{
    st->st_size = (ts->carried & TINYCPLAT_STDIO_STAT_SIZE)
                  ? ts->size : 0;
    st->st_mode = (ts->carried & TINYCPLAT_STDIO_STAT_TYPE)
                  ? (ts->is_dir ? S_IFDIR : S_IFREG) : S_IFREG;
    st->st_ino = (ts->carried & TINYCPLAT_STDIO_STAT_INO)
                 ? ts->ino : 0;
    st->st_nlink = (ts->carried & TINYCPLAT_STDIO_STAT_NLINK)
                   ? ts->nlink : 0;
    st->st_mtime = (ts->carried & TINYCPLAT_STDIO_STAT_MTIME)
                   ? ts->mtime : 0;
    st->st_atime = (ts->carried & TINYCPLAT_STDIO_STAT_ATIME)
                   ? ts->atime : 0;
    st->st_ctime = (ts->carried & TINYCPLAT_STDIO_STAT_CTIME)
                   ? ts->ctime : 0;
}

int stat(const char *path, struct stat *st)
{
    struct tinycplat_stdio_stat ts;
    int rc;
    if (sio_gate_new() != 0)
        return -1;
    if (!tinycplat_stdio_state.fsops->stat) {
        errno = ENODEV;
        return -1;
    }
    rc = tinycplat_stdio_state.fsops->stat(path, &ts);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    sio_stat_convert(&ts, st);
    return 0;
}

int lstat(const char *path, struct stat *st)
{
    /* no link surface in the binding shape: lstat is stat */
    return stat(path, st);
}

int fstat(int fd, struct stat *st)
{
    struct tinycplat_stdio_file *f = tinycplat_stdio_file_at(fd);
    struct tinycplat_stdio_stat ts;
    int rc;
    if (!f || !(f->flags & TINYCPLAT_SF_USED) ||
        (f->flags & TINYCPLAT_SF_DEV) || !f->fsops ||
        !f->fsops->fstat) {
        errno = EBADF;
        return -1;
    }
    if (sio_gate_live() != 0)
        return -1;
    rc = f->fsops->fstat(f->fh, &ts);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    sio_stat_convert(&ts, st);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Directory enumeration                                               */
/* ------------------------------------------------------------------ */

#define TINYCPLAT_STDIO_NDIRS 4
static struct tinycplat_stdio_dir sio_dirs[TINYCPLAT_STDIO_NDIRS];
static int sio_dirs_used[TINYCPLAT_STDIO_NDIRS];
static struct dirent sio_dirent;

DIR *opendir(const char *path)
{
    int i, err = 0;
    void *dh;
    if (sio_gate_new() != 0)
        return NULL;
    if (!tinycplat_stdio_state.fsops->opendir) {
        errno = ENODEV;
        return NULL;
    }
    dh = tinycplat_stdio_state.fsops->opendir(path, &err);
    if (!dh) {
        errno = err ? err : ENOENT;
        return NULL;
    }
    for (i = 0; i < TINYCPLAT_STDIO_NDIRS; i++) {
        if (!sio_dirs_used[i]) {
            sio_dirs_used[i] = 1;
            sio_dirs[i].fsops = tinycplat_stdio_state.fsops;
            sio_dirs[i].dh = dh;
            sio_dirs[i].has_cur = 0;
            return &sio_dirs[i];
        }
    }
    tinycplat_stdio_state.fsops->closedir(dh);
    errno = EMFILE;
    return NULL;
}

struct dirent *readdir(DIR *d)
{
    unsigned i;
    if (!d)
        return NULL;
    if (sio_gate_live() != 0)
        return NULL;
    if (d->fsops->readdir(d->dh, &d->cur) != 1)
        return NULL;
    d->has_cur = 1;
    sio_dirent.d_ino = d->cur.ino;
    sio_dirent.d_type = (unsigned char)d->cur.type;
    for (i = 0; i < TINYCPLAT_STDIO_NAME_MAX; i++) {
        sio_dirent.d_name[i] = d->cur.name[i];
        if (!d->cur.name[i])
            break;
    }
    sio_dirent.d_name[TINYCPLAT_STDIO_NAME_MAX - 1] = 0;
    return &sio_dirent;
}

int closedir(DIR *d)
{
    int i;
    if (!d)
        return -1;
    if (sio_gate_live() == 0)
        d->fsops->closedir(d->dh);
    for (i = 0; i < TINYCPLAT_STDIO_NDIRS; i++)
        if (&sio_dirs[i] == d)
            sio_dirs_used[i] = 0;
    return 0;
}

void rewinddir(DIR *d)
{
    if (d && sio_gate_live() == 0)
        d->fsops->seekdir(d->dh, 0);
}

long telldir(DIR *d)
{
    if (!d)
        return -1;
    if (sio_gate_live() != 0)
        return -1;
    return d->fsops->telldir(d->dh);
}

void seekdir(DIR *d, long cookie)
{
    if (d && sio_gate_live() == 0)
        d->fsops->seekdir(d->dh, cookie);
}
