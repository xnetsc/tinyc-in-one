/* ccacd.c - the service image's CCA image component: a
 * framework daemon beside svcd that holds CCA realm images
 * for the framework's execution face and hands their measured
 * pages out in batches (the core is ccacd-core.c; this file
 * is its binding to the service image: raw system calls, the
 * channel device's shared window, and the relay socket svcd
 * forwards CCA intents over).
 *
 * The component is custody and nothing else: it opens the
 * image the requester named, walks its pages, and
 * closes it when told.  It contains no launch policy, no
 * realm bookkeeping and no realm-manager knowledge - those
 * live on the
 * requester's side of the channel and in the framework's
 * execution face.  No user code runs in this image, here or
 * anywhere else in it.
 */
#include "svc-sys.h"
#include "ccacd-core.h"
#include "cca-relay.h"

static void note(const char *s) { svc_puts(2, s); }

static uint8_t *cca_win;      /* the channel window, mapped */
static int cca_chan_fd = -1;

/* ---------------------------------------------------------- */
/* Path resolution: the same rules the daemon applies to the   */
/* file intents (default root /fat, //ext4/ and //ntfs/        */
/* prefixes), so an image name means the same thing to every   */
/* surface that resolves one.                                  */
/* ---------------------------------------------------------- */

static char cca_resolved[256];
static const char *cca_resolve(const char *path)
{
    const char *root = "/fat";
    const char *rest = path;
    if (path[0] == '/' && path[1] == '/') {
        if (path[2] == 'e' && path[3] == 'x' && path[4] == 't'
            && path[5] == '4' && (path[6] == '/' || !path[6])) {
            root = "/ext4";
            rest = path + 6;
        } else if (path[2] == 'n' && path[3] == 't'
                   && path[4] == 'f' && path[5] == 's'
                   && (path[6] == '/' || !path[6])) {
            root = "/ntfs";
            rest = path + 6;
        }
    }
    {
        unsigned i = 0, j = 0, k = 0;
        while (root[i] && j < 250)
            cca_resolved[j++] = root[i++];
        if (rest[0] != '/' && j < 250)
            cca_resolved[j++] = '/';
        while (rest[k] && j < 250)
            cca_resolved[j++] = rest[k++];
        cca_resolved[j] = 0;
    }
    return cca_resolved;
}

/* ---------------------------------------------------------- */
/* The core's operations, bound to this image                  */
/* ---------------------------------------------------------- */

static void cca_sleep_ms(long ms)
{
    struct svc_timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000;
    sc2(SYS_nanosleep, &ts, 0);
}

/* The daemon mounts the filesystems; an image open that
 * arrives ahead of its mount point's filesystem retries for
 * a few seconds before it believes a not-found answer. */
static int cca_open_image(void *ctx, const char *path,
                          const uint8_t **base_out,
                          uint64_t *size_out)
{
    const char *local;
    struct svc_stat st;
    long fd = -SVC_ENOENT;
    int tries;
    (void)ctx;

    local = cca_resolve(path);
    for (tries = 0; tries < 50; tries++) {
        fd = sc4(SYS_openat, AT_FDCWD, local, O_RDONLY, 0);
        if (fd >= 0)
            break;
        if (fd != -SVC_ENOENT && fd != -SVC_ENODEV)
            return (int)fd;
        cca_sleep_ms(100);
    }
    if (fd < 0)
        return (int)fd;
    if (sc2(SYS_fstat, fd, &st) < 0) {
        sc1(SYS_close, fd);
        return -SVC_EIO;
    }
    {
        long base = sc6(SYS_mmap, 0, (long)st.st_size,
                        0x1 /* PROT_READ */, 0x2 /* MAP_PRIVATE */,
                        fd, 0);
        sc1(SYS_close, fd);
        if (base < 0 && base > -4096)
            return (int)base;
        *base_out = (const uint8_t *)base;
        *size_out = (uint64_t)st.st_size;
    }
    return 0;
}

static void cca_close_image(void *ctx, const uint8_t *base,
                            uint64_t size)
{
    (void)ctx;
    sc2(SYS_munmap, (long)base, (long)size);
}

static void cca_barrier_op(void *ctx)
{
    (void)ctx;
    svc_barrier();
}

static struct ccacd_ops cca_ops = {
    0, cca_open_image, cca_close_image, 0, cca_barrier_op
};

/* ---------------------------------------------------------- */
/* The relay socket                                            */
/* ---------------------------------------------------------- */

struct cca_sockaddr_un {
    uint16_t sun_family;
    char     sun_path[108];
};

static int cca_read_full(int fd, void *buf, unsigned n)
{
    uint8_t *p = (uint8_t *)buf;
    unsigned got = 0;
    while (got < n) {
        long rc = sc3(SYS_read, fd, p + got, n - got);
        if (rc <= 0)
            return -1;
        got += (unsigned)rc;
    }
    return 0;
}

static int cca_write_full(int fd, const void *buf, unsigned n)
{
    const uint8_t *p = (const uint8_t *)buf;
    unsigned put = 0;
    while (put < n) {
        long rc = sc3(SYS_write, fd, p + put, n - put);
        if (rc <= 0)
            return -1;
        put += (unsigned)rc;
    }
    return 0;
}

void _start(void)
{
    struct cca_sockaddr_un addr;
    long lfd;

    note("[ccacd] CCA image component starting\n");

    svc_ignore_sigpipe();
    cca_chan_fd = (int)sc3(SYS_openat, AT_FDCWD, "/dev/tinycsvc",
                           O_RDWR);
    if (cca_chan_fd < 0) {
        note("[ccacd] FATAL: no channel device\n");
        sc1(SYS_exit_group, 1);
    }
    cca_win = (uint8_t *)sc6(SYS_mmap, 0, TINYCSVC_WINDOW_SIZE,
                             0x1 | 0x2 /* READ|WRITE */,
                             0x1 /* MAP_SHARED */, cca_chan_fd, 0);
    if ((long)cca_win < 0 && (long)cca_win > -4096) {
        note("[ccacd] FATAL: channel window mmap failed\n");
        sc1(SYS_exit_group, 1);
    }
    cca_ops.data = cca_win + TINYCSVC_DATA_OFF;

    sc3(SYS_unlinkat, AT_FDCWD, CCA_RELAY_PATH, 0);
    lfd = sc3(SYS_socket, 1 /* AF_UNIX */, 1 /* SOCK_STREAM */, 0);
    if (lfd < 0) {
        note("[ccacd] FATAL: relay socket failed\n");
        sc1(SYS_exit_group, 1);
    }
    svc_memset(&addr, 0, sizeof addr);
    addr.sun_family = 1;
    svc_memcpy(addr.sun_path, CCA_RELAY_PATH,
               svc_strlen(CCA_RELAY_PATH) + 1);
    if (sc3(SYS_bind, lfd, &addr, sizeof addr) < 0
        || sc2(SYS_listen, lfd, 4) < 0) {
        note("[ccacd] FATAL: relay bind/listen failed\n");
        sc1(SYS_exit_group, 1);
    }
    note("[ccacd] listening\n");

    for (;;) {
        long cfd = sc3(SYS_accept, lfd, 0, 0);

        if (cfd < 0)
            continue;
        /* one connection carries requests until the peer
         * goes away: svcd caches the connection for this
         * component's whole life and reopens it only when
         * a relay fails, so closing after one request
         * would strand every later intent on a dead
         * socket */
        for (;;) {
            struct cca_relay_req req;
            struct cca_relay_rsp rsp;
            struct tinycsvc_desc d;

            if (cca_read_full((int)cfd, &req, sizeof req) != 0)
                break;
            svc_memset(&d, 0, sizeof d);
            d.op = req.op;
            d.handle = req.handle;
            d.aux = req.aux;
            svc_memcpy(d.path, req.path, 80);
            ccacd_handle(&cca_ops, &d);
            svc_memset(&rsp, 0, sizeof rsp);
            rsp.status = d.status;
            rsp.handle = d.handle;
            rsp.length = d.length;
            rsp.aux = d.aux;
            rsp.flags = d.flags;
            if (cca_write_full((int)cfd, &rsp, sizeof rsp) != 0)
                break;
        }
        sc1(SYS_close, cfd);
    }
}
