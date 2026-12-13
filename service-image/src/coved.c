/* coved.c - the CoVE image component: a raw-syscall
 * program (no libc) that binds coved-core to its seat.
 * The core is bound two ways, chosen at build time,
 * because the component runs in two seats whose channel
 * reaches differ:
 *
 * - The combined service image (COVED_RELAY_BINDING, the
 *   peer seat): the sevcd/ccacd shape.  The component maps
 *   the channel window's data area from the channel device
 *   (/dev/tinycsvc) and takes its intents from the relay
 *   socket the daemon forwards CoVE intents over
 *   (cove-relay.h): the daemon is the window's only ring
 *   consumer, so no second component may attach to the
 *   rings or say HELLO on them.
 *
 * - The standalone CoVE rig (tests/covepeer): there the
 *   service runs beside the flat program under the TSM,
 *   and the window the flat side claims sits in the TSM
 *   host's RAM at a physical address no device tree hands
 *   this side, so the component finds the window itself:
 *   it scans the flat span's 2 MiB blocks through /dev/mem
 *   for the window header the flat side lays down when it
 *   claims the channel, waiting and rescanning until the
 *   header appears, answers the component's own intents
 *   (PING / CONFIG, the service component's handshake half)
 *   in line, and rings completions back on the flat hart's
 *   IMSIC guest file, that seat's doorbell - a seteipnum
 *   write through /dev/mem.  If the window is ever
 *   re-claimed (its daemon fields zeroed under this
 *   component), the component says HELLO again: the
 *   handshake belongs to the channel's life, not to this
 *   process's.
 *
 * The component reads neither the TVM nor the TSM - its
 * world is image files under the service root and the
 * channel.
 */
#include <stdint.h>
#include "tinycsvc-proto.h"
#include "coved-core.h"
#include "cove-relay.h"

/* defined at the bottom of this file (the compiler's
 * runtime expectations); declared here for the relay
 * binding's use */
void *memcpy(void *dst, const void *src, unsigned long n);
void *memset(void *dst, int c, unsigned long n);

#define SYS_openat    56
#define SYS_close     57
#define SYS_read      63
#define SYS_write     64
#define SYS_fstat     80
#define SYS_exit_group 94
#define SYS_nanosleep 101
#define SYS_mmap      222
#define SYS_munmap    215
#ifdef COVED_RELAY_BINDING
#define SYS_unlinkat  35
#define SYS_rt_sigaction 134
#define SYS_socket    198
#define SYS_bind      200
#define SYS_listen    201
#define SYS_accept    202
#endif

#define AT_FDCWD      (-100)
#define O_RDONLY      0
#define O_RDWR        2
#define O_SYNC        0x101000
#define PROT_READ     1
#define PROT_RW       3        /* PROT_READ|PROT_WRITE */
#define MAP_SHARED    1

#ifndef COVED_RELAY_BINDING
/* the window scan: the flat span's 2 MiB blocks, from
 * just above the firmware's own span (closed to this
 * side's reads) to the span's end */
#define SCAN_LO       0x80060000ul
#define SCAN_HI       0xE0000000ul
#define SCAN_STEP     0x200000ul
/* the flat hart's IMSIC guest file 0 (seteipnum at its
 * base): hart 0's block in the S-level IMSIC, the
 * supervisor file first, guest files after it */
#define BELL_GPA      0x28001000ul
#define BELL_ID       200u
#define COVED_SESSION 0x175C0DE1u
#endif

static long sc0(long n)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0");
    __asm__ volatile("ecall" : "=r"(a0) : "r"(a7) : "memory");
    return a0;
}

static long sc1(long n, long x)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = x;
    __asm__ volatile("ecall" : "=r"(a0) : "r"(a7), "r"(a0) : "memory");
    return a0;
}

static long sc2(long n, long x, long y)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = x;
    register long a1 __asm__("a1") = y;
    __asm__ volatile("ecall" : "=r"(a0)
                     : "r"(a7), "r"(a0), "r"(a1) : "memory");
    return a0;
}

static long sc3(long n, long x, long y, long z)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = x;
    register long a1 __asm__("a1") = y;
    register long a2 __asm__("a2") = z;
    __asm__ volatile("ecall" : "=r"(a0)
                     : "r"(a7), "r"(a0), "r"(a1), "r"(a2)
                     : "memory");
    return a0;
}

static long sc4(long n, long x, long y, long z, long w)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = x;
    register long a1 __asm__("a1") = y;
    register long a2 __asm__("a2") = z;
    register long a3 __asm__("a3") = w;
    __asm__ volatile("ecall" : "=r"(a0)
                     : "r"(a7), "r"(a0), "r"(a1), "r"(a2),
                       "r"(a3) : "memory");
    return a0;
}

static long sc6(long n, long a, long b, long c, long d, long e,
                long f)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = a;
    register long a1 __asm__("a1") = b;
    register long a2 __asm__("a2") = c;
    register long a3 __asm__("a3") = d;
    register long a4 __asm__("a4") = e;
    register long a5 __asm__("a5") = f;
    __asm__ volatile("ecall" : "=r"(a0)
                     : "r"(a7), "r"(a0), "r"(a1), "r"(a2),
                       "r"(a3), "r"(a4), "r"(a5) : "memory");
    return a0;
}

/* ------------------------------------------------------------ */
/* Console lines (fd 1)                                         */
/* ------------------------------------------------------------ */

static unsigned xstrlen(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

static void print_str(const char *s)
{
    sc3(SYS_write, 1, (long)s, xstrlen(s));
}

static void print_u32(uint32_t v)
{
    char buf[12];
    int i = 11;
    if (!v) {
        print_str("0");
        return;
    }
    buf[i] = 0;
    while (v) {
        buf[--i] = (char)('0' + (v % 10));
        v /= 10;
    }
    print_str(buf + i);
}

static void print_hex32(uint32_t v)
{
    char buf[9];
    int i;
    for (i = 0; i < 8; i++) {
        unsigned nib = (v >> (28 - 4 * i)) & 0xF;
        buf[i] = (char)(nib < 10 ? '0' + nib : 'a' + nib - 10);
    }
    buf[8] = 0;
    print_str(buf);
}

/* ------------------------------------------------------------ */
/* The image binding                                            */
/* ------------------------------------------------------------ */

static uint32_t stat_opens, stat_closes;

static int bind_open_image(void *ctx, const char *path,
                           const uint8_t **base_out,
                           uint64_t *size_out)
{
    uint8_t statbuf[128];
    long fd, rc;
    uint64_t size;
    void *p;

    (void)ctx;
    fd = sc3(SYS_openat, AT_FDCWD, (long)path, O_RDONLY);
    if (fd < 0)
        return (int)fd;                  /* already -errno */
    rc = sc2(SYS_fstat, fd, (long)statbuf);
    if (rc < 0) {
        sc1(SYS_close, fd);
        return (int)rc;
    }
    size = *(const uint64_t *)(statbuf + 48);   /* st_size */
    /* read-only, like the open: the daemon serves the
     * image's pages, it never writes them (a writable
     * shared mapping of a read-only file is -EACCES) */
    p = (void *)sc6(SYS_mmap, 0, (long)size, PROT_READ,
                    MAP_SHARED, fd, 0);
    sc1(SYS_close, fd);
    if ((long)p < 0 && (long)p >= -4095)
        return (int)(long)p;
    *base_out = (const uint8_t *)p;
    *size_out = size;
    stat_opens++;
    print_str("COVED: open ");
    print_str(path);
    print_str(" pages=");
    print_u32((uint32_t)((size - 4096 + 4095) / 4096));
    print_str(" opens=");
    print_u32(stat_opens);
    print_str(" closes=");
    print_u32(stat_closes);
    print_str("\n");
    return 0;
}

static void bind_close_image(void *ctx, const uint8_t *base,
                             uint64_t size)
{
    (void)ctx;
    sc2(SYS_munmap, (long)base, (long)size);
    stat_closes++;
    print_str("COVED: close opens=");
    print_u32(stat_opens);
    print_str(" closes=");
    print_u32(stat_closes);
    print_str("\n");
}

static void bind_barrier(void *ctx)
{
    (void)ctx;
    __asm__ volatile("fence rw,rw" ::: "memory");
}

static void sleep_ms(long ms)
{
    long ts[2];
    ts[0] = ms / 1000;
    ts[1] = (ms % 1000) * 1000000L;
    sc2(SYS_nanosleep, (long)ts, 0);
}

#ifndef COVED_RELAY_BINDING
/* ------------------------------------------------------------ */
/* The channel loop (the standalone rig's binding)              */
/* ------------------------------------------------------------ */

static volatile uint8_t *win;
static volatile uint32_t *bell;

/* Find the channel window: scan the flat span's 2 MiB
 * blocks for the header the flat side lays down when it
 * claims the channel, waiting and rescanning until it
 * appears (the service commonly boots first).  Returns
 * the mapping, kept.
 *
 * The header sits at the window's guest address, which
 * the TSM maps to a host block of the same 2 MiB extent
 * and contiguity - but the block's host address is only
 * page-aligned, not 2 MiB-aligned (measured: markers the
 * flat side wrote at 2 MiB-aligned guest addresses were
 * at no 2 MiB-aligned host address in the span), so the
 * scan checks every page offset inside each block and
 * then maps the window from its own start. */
static void *find_window(long memfd)
{
    unsigned long pa;

    for (;;) {
        for (pa = SCAN_LO; pa < SCAN_HI; pa += SCAN_STEP) {
            uint8_t *w = (uint8_t *)sc6(SYS_mmap, 0,
                                        TINYCSVC_WINDOW_SIZE,
                                        PROT_RW, MAP_SHARED,
                                        memfd, (long)pa);
            unsigned long off;

            if ((long)w < 0 && (long)w >= -4095)
                continue;
            for (off = 0; off < TINYCSVC_WINDOW_SIZE;
                 off += 4096) {
                volatile struct tinycsvc_hdr *h =
                    (volatile struct tinycsvc_hdr *)(w + off);

                if (h->magic == TINYCSVC_MAGIC
                    && h->version == TINYCSVC_PROTO_VER
                    && h->data_off == TINYCSVC_DATA_OFF
                    && h->data_size == TINYCSVC_DATA_SIZE) {
                    void *win;

                    sc2(SYS_munmap, (long)w,
                        TINYCSVC_WINDOW_SIZE);
                    win = (void *)sc6(SYS_mmap, 0,
                                       TINYCSVC_WINDOW_SIZE,
                                       PROT_RW, MAP_SHARED,
                                       memfd, (long)(pa + off));
                    if ((long)win < 0 && (long)win >= -4095)
                        break;
                    return win;
                }
            }
            sc2(SYS_munmap, (long)w, TINYCSVC_WINDOW_SIZE);
        }
        sleep_ms(100);
    }
}

/* Ring the flat side: a seteipnum write to its IMSIC
 * guest file pends the doorbell id there. */
static void ring_bell(void)
{
    *bell = BELL_ID;
    __asm__ volatile("fence rw,rw" ::: "memory");
}

static volatile struct tinycsvc_hdr *whdr(void)
{
    return (volatile struct tinycsvc_hdr *)win;
}

static struct tinycsvc_desc *wdesc(volatile uint8_t *ring,
                                   uint32_t idx)
{
    return (struct tinycsvc_desc *)(ring
        + (idx & (TINYCSVC_RING_SLOTS - 1))
          * sizeof(struct tinycsvc_desc));
}

static void post_completion(const struct tinycsvc_desc *d)
{
    volatile struct tinycsvc_hdr *h = whdr();
    struct tinycsvc_desc *slot = wdesc(win + TINYCSVC_CMP_OFF,
                                       h->cmp_head);
    unsigned i;
    const uint8_t *src = (const uint8_t *)d;
    uint8_t *dst = (uint8_t *)slot;

    for (i = 0; i < sizeof *d; i++)
        dst[i] = src[i];
    __asm__ volatile("fence rw,rw" ::: "memory");
    h->cmp_head += 1;
}

/* Say HELLO on a freshly claimed channel: the daemon's
 * header fields, the HELLO completion, the bell.  The
 * flat side's enable waits on it before it posts CONFIG. */
static void say_hello(void)
{
    struct tinycsvc_desc hello;
    unsigned i;
    uint8_t *p = (uint8_t *)&hello;

    whdr()->session = COVED_SESSION;
    whdr()->daemon_boots += 1;
    __asm__ volatile("fence rw,rw" ::: "memory");
    for (i = 0; i < sizeof hello; i++)
        p[i] = 0;
    hello.op = TINYCSVC_OP_HELLO;
    hello.handle = COVED_SESSION;
    hello.token = 0;
    post_completion(&hello);
    ring_bell();
}

int main(void)
{
    static struct coved_ops ops;
    long memfd;
    void *w, *db;

    memfd = sc3(SYS_openat, AT_FDCWD, (long)"/dev/mem",
                O_RDWR | O_SYNC);
    if (memfd < 0) {
        print_str("COVED: /dev/mem open failed\n");
        return 1;
    }
    w = find_window(memfd);
    db = (void *)sc6(SYS_mmap, 0, 4096, PROT_RW, MAP_SHARED,
                     memfd, (long)BELL_GPA);
    if ((long)db < 0 && (long)db >= -4095) {
        print_str("COVED: doorbell file map failed\n");
        return 1;
    }
    win = (volatile uint8_t *)w;
    bell = (volatile uint32_t *)db;

    ops.ctx = 0;
    ops.open_image = bind_open_image;
    ops.close_image = bind_close_image;
    ops.data = (uint8_t *)win + TINYCSVC_DATA_OFF;
    ops.barrier = bind_barrier;

    say_hello();
    print_str("COVED: ready session=0x");
    print_hex32(COVED_SESSION);
    print_str("\n");

    for (;;) {
        volatile struct tinycsvc_hdr *h = whdr();

        /* a re-claimed channel (its daemon fields zeroed
         * under this component) starts a new handshake */
        if (h->session != COVED_SESSION)
            say_hello();
        if (h->req_tail == h->req_head) {
            sleep_ms(1);
            continue;
        }

        while (h->req_tail != h->req_head) {
            struct tinycsvc_desc *slot = wdesc(
                win + TINYCSVC_REQ_OFF, h->req_tail);
            struct tinycsvc_desc d;
            unsigned i;
            uint8_t *p = (uint8_t *)&d;
            const uint8_t *src = (const uint8_t *)slot;

            for (i = 0; i < sizeof d; i++)
                p[i] = src[i];
            h->req_tail += 1;
            __asm__ volatile("fence r,rw" ::: "memory");
            switch (d.op) {
            case TINYCSVC_OP_PING:
                d.status = 0;
                break;
            case TINYCSVC_OP_CONFIG:
                d.status = 0;
                d.aux = 0;        /* no optional caps claimed */
                print_str("COVED: config ok\n");
                break;
            case TINYCSVC_OP_COVE_CREATE:
            case TINYCSVC_OP_COVE_FETCH:
            case TINYCSVC_OP_COVE_CLOSE:
                coved_handle(&ops, &d);
                break;
            default:
                d.status = -22;   /* EINVAL */
                break;
            }
            post_completion(&d);
        }
        ring_bell();                  /* signal the completions */
    }
    return 0;
}
#endif /* !COVED_RELAY_BINDING */

#ifdef COVED_RELAY_BINDING
/* ------------------------------------------------------------ */
/* The relay binding (the combined service image)               */
/* ------------------------------------------------------------ */

struct cove_sockaddr_un {
    uint16_t sun_family;
    char     sun_path[108];
};

static int relay_read_full(int fd, void *buf, unsigned n)
{
    uint8_t *p = (uint8_t *)buf;
    unsigned got = 0;
    while (got < n) {
        long rc = sc3(SYS_read, fd, (long)(p + got), n - got);
        if (rc <= 0)
            return -1;
        got += (unsigned)rc;
    }
    return 0;
}

static int relay_write_full(int fd, const void *buf, unsigned n)
{
    const uint8_t *p = (const uint8_t *)buf;
    unsigned put = 0;
    while (put < n) {
        long rc = sc3(SYS_write, fd, (long)(p + put), n - put);
        if (rc <= 0)
            return -1;
        put += (unsigned)rc;
    }
    return 0;
}

int main(void)
{
    static struct coved_ops ops;
    struct cove_sockaddr_un addr;
    long chan_fd, lfd;
    uint8_t *winp;

    print_str("COVED: CoVE image component starting\n");

    /* a write to a socket whose peer has gone away must
     * fail with EPIPE, not kill this component: svcd
     * drops and reopens a failed relay connection, which
     * only works if both ends' writes return errors
     * (svc-sys.h's svc_ignore_sigpipe is the same call in
     * the other relay participants) */
    {
        struct {
            uint64_t handler;
            uint64_t flags;
            uint64_t restorer;
            uint64_t mask[2];
        } sa;

        sa.handler = 1; /* SIG_IGN */
        sa.flags = 0;
        sa.restorer = 0;
        sa.mask[0] = 0;
        sa.mask[1] = 0;
        sc4(SYS_rt_sigaction, 13 /* SIGPIPE */, (long)&sa, 0, 8);
    }
    chan_fd = sc3(SYS_openat, AT_FDCWD, (long)"/dev/tinycsvc",
                  O_RDWR);
    if (chan_fd < 0) {
        print_str("COVED: FATAL: no channel device\n");
        return 1;
    }
    winp = (uint8_t *)sc6(SYS_mmap, 0, TINYCSVC_WINDOW_SIZE,
                          PROT_RW, MAP_SHARED, chan_fd, 0);
    if ((long)winp < 0 && (long)winp >= -4095) {
        print_str("COVED: FATAL: channel window mmap failed\n");
        return 1;
    }
    ops.ctx = 0;
    ops.open_image = bind_open_image;
    ops.close_image = bind_close_image;
    ops.data = winp + TINYCSVC_DATA_OFF;
    ops.barrier = bind_barrier;

    sc3(SYS_unlinkat, AT_FDCWD, (long)COVE_RELAY_PATH, 0);
    lfd = sc3(SYS_socket, 1 /* AF_UNIX */, 1 /* SOCK_STREAM */, 0);
    if (lfd < 0) {
        print_str("COVED: FATAL: relay socket failed\n");
        return 1;
    }
    memset(&addr, 0, sizeof addr);
    addr.sun_family = 1;
    memcpy(addr.sun_path, COVE_RELAY_PATH,
           xstrlen(COVE_RELAY_PATH) + 1);
    if (sc3(SYS_bind, lfd, (long)&addr, sizeof addr) < 0
        || sc2(SYS_listen, lfd, 4) < 0) {
        print_str("COVED: FATAL: relay bind/listen failed\n");
        return 1;
    }
    print_str("COVED: relay listening\n");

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
            struct cove_relay_req req;
            struct cove_relay_rsp rsp;
            struct tinycsvc_desc d;

            if (relay_read_full((int)cfd, &req, sizeof req) != 0)
                break;
            memset(&d, 0, sizeof d);
            d.op = req.op;
            d.handle = req.handle;
            d.aux = req.aux;
            memcpy(d.path, req.path, 80);
            coved_handle(&ops, &d);
            memset(&rsp, 0, sizeof rsp);
            rsp.status = d.status;
            rsp.handle = d.handle;
            rsp.length = d.length;
            rsp.aux = d.aux;
            rsp.flags = d.flags;
            if (relay_write_full((int)cfd, &rsp, sizeof rsp) != 0)
                break;
        }
        sc1(SYS_close, cfd);
    }
    return 0;
}
#endif /* COVED_RELAY_BINDING */

__asm__(
    ".option norvc\n"
    ".globl _start\n"
    "_start:\n"
    /* the compiler addresses this binary's small data
     * gp-relative; the kernel enters with gp = 0, so the
     * entry sets it to the linker's value first (without
     * this, the first gp-relative store - the ops block
     * in main - faults at a negative address) */
    "  .option push\n"
    "  .option norelax\n"
    "  la gp, __global_pointer$\n"
    "  .option pop\n"
    "  call main\n"
    "  li a7, 94\n"                   /* exit_group */
    "  ecall\n"
);

/* the compiler's runtime expectations, minimal */
void *memcpy(void *dst, const void *src, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
    return dst;
}

void *memset(void *dst, int c, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = (uint8_t)c;
    return dst;
}
