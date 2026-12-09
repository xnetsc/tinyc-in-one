/* fwenvsvc - the service-Linux half of the round-178
 * construction rig: a freestanding /init that owns the
 * firmware files and serves their bytes over the shared
 * channel window to the constructor in the other machine.
 *
 * This is the "service Linux reads the firmware out of its
 * storage" leg of the design, in miniature: the files live
 * in this side's initramfs (its storage), the flat side
 * has no filesystem at all, and the only thing that
 * crosses is bytes through the window - the same STAT /
 * READ shape the platform's service channel uses.
 *
 * Protocol (shared header at the window base):
 *   the client posts {op, comp, offset, want} with a fresh
 *   req_seq; the server answers with resp_seq = req_seq,
 *   result (0 ok) and resp_len; READ bytes sit at
 *   window + 0x1000.  op 1 = STAT (resp_len = file size),
 *   op 2 = READ, op 3 = DONE (answered, then this side
 *   raises done_flag in the window and powers its own
 *   machine off).
 *
 * The window itself is an ivshmem shared-memory device:
 * this side finds its BAR through sysfs and maps it via
 * /dev/mem; the constructor side assigns the BAR itself
 * through PCI config space.  The two halves run in two
 * QEMU instances sharing one memory backend file.
 *
 * Single-machine shape (run_fwenv_single.sh): this same
 * /init runs on the second CPU of the constructor's own
 * machine; there is no ivshmem device, and the window is
 * a reserved DRAM range at a fixed physical address
 * (CHAN_FIXED_ADDR below), mapped via /dev/mem the same
 * way.  The protocol over the window is unchanged.
 *

 * Built freestanding with the cross compiler; raw syscalls
 * only.
 */

typedef unsigned long u64;
typedef long i64;

static i64 syscall4(u64 n, u64 a, u64 b, u64 c, u64 d)
{
    register u64 x0 __asm__("x0") = a;
    register u64 x1 __asm__("x1") = b;
    register u64 x2 __asm__("x2") = c;
    register u64 x3 __asm__("x3") = d;
    register u64 x8 __asm__("x8") = n;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x8)
                     : "memory");
    return (i64)x0;
}

static i64 syscall6(u64 n, u64 a, u64 b, u64 c, u64 d, u64 e, u64 f)
{
    register u64 x0 __asm__("x0") = a;
    register u64 x1 __asm__("x1") = b;
    register u64 x2 __asm__("x2") = c;
    register u64 x3 __asm__("x3") = d;
    register u64 x4 __asm__("x4") = e;
    register u64 x5 __asm__("x5") = f;
    register u64 x8 __asm__("x8") = n;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4),
                       "r"(x5), "r"(x8)
                     : "memory");
    return (i64)x0;
}

#define SYS_openat  56
#define SYS_close   57
#define SYS_getdents64 61
#define SYS_lseek   62
#define SYS_read    63
#define SYS_write   64
#define SYS_pread64 67
#define SYS_pwrite64 68
#define SYS_mount   40
#define SYS_mmap    222
#define SYS_reboot  142

#define AT_FDCWD    (-100)

static u64 slen(const char *s)
{
    u64 n = 0;
    while (s[n]) n++;
    return n;
}

static void say(const char *s)
{
    syscall4(SYS_write, 1, (u64)s, slen(s), 0);
}

static void say_dec(u64 v)
{
    char buf[24];
    int i = 24;
    if (v == 0) {
        say("0");
        return;
    }
    while (v) {
        buf[--i] = (char)('0' + (v % 10));
        v /= 10;
    }
    syscall4(SYS_write, 1, (u64)(buf + i), (u64)(24 - i), 0);
}

static void spin(void)
{
    for (;;) __asm__ volatile("yield");
}

/* --- ivshmem BAR discovery through sysfs --- */

static i64 read_text(const char *path, char *buf, u64 cap)
{
    i64 fd = syscall4(SYS_openat, (u64)AT_FDCWD, (u64)path, 0, 0);
    i64 n;
    if (fd < 0) return -1;
    n = syscall4(SYS_read, (u64)fd, (u64)buf, cap - 1, 0);
    syscall4(SYS_close, (u64)fd, 0, 0, 0);
    if (n < 0) return -1;
    buf[n] = 0;
    return n;
}

static int text_is(const char *buf, const char *want)
{
    u64 i = 0;
    while (want[i]) {
        if (buf[i] != want[i]) return 0;
        i++;
    }
    return 1;
}

static u64 parse_hex(const char *s)
{
    u64 v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (;;) {
        char c = *s++;
        unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a') + 10;
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A') + 10;
        else break;
        v = v * 16 + d;
    }
    return v;
}

/* The single-machine shape (run_fwenv_single.sh) has no
 * ivshmem device: the channel window is a reserved DRAM
 * range at this fixed physical address, above the memory
 * the kernel's DTB describes, so /dev/mem maps it as
 * device memory.  When no ivshmem device is present the
 * scan below falls back to it. */
#define CHAN_FIXED_ADDR 0x7E000000ul


/* Find the ivshmem device (1af4:1110) and return the start
 * address of its shared-memory BAR (resource line 2). */
static u64 find_chan_bar(void)
{
    static char dents[4096];
    static char path[256];
    static char buf[1024];
    i64 dfd, n, pos;

    syscall6(SYS_mount, (u64)"sysfs", (u64)"/sys",
             (u64)"sysfs", 0, 0, 0);
    dfd = syscall4(SYS_openat, (u64)AT_FDCWD,
                   (u64)"/sys/bus/pci/devices", 0, 0);
    if (dfd < 0) return CHAN_FIXED_ADDR;
    n = syscall4(SYS_getdents64, (u64)dfd, (u64)dents,
                 sizeof(dents), 0);
    syscall4(SYS_close, (u64)dfd, 0, 0, 0);
    if (n <= 0) return CHAN_FIXED_ADDR;


    for (pos = 0; pos < n;) {
        /* dirent64: ino(8) off(8) reclen(2) type(1) name[] */
        unsigned reclen = *(unsigned short *)(dents + pos + 16);
        const char *name = dents + pos + 19;
        u64 i, j;
        if (reclen == 0) break;
        pos += reclen;
        if (name[0] == '.') continue;

        for (i = 0; "/sys/bus/pci/devices/"[i]; i++)
            path[i] = "/sys/bus/pci/devices/"[i];
        for (j = 0; name[j]; j++) path[i + j] = name[j];
        path[i + j] = 0;

        /* append "/vendor" */
        {
            u64 k = i + j;
            const char *sfx = "/vendor";
            u64 t;
            for (t = 0; sfx[t]; t++) path[k + t] = sfx[t];
            path[k + t] = 0;
        }
        if (read_text(path, buf, sizeof(buf)) < 0) continue;
        if (!text_is(buf, "0x1af4")) continue;
        /* replace "/vendor" with "/device" */
        {
            u64 k = slen(path) - 6;
            const char *sfx = "device";
            u64 t;
            for (t = 0; sfx[t]; t++) path[k + t] = sfx[t];
            path[k + t] = 0;
        }
        if (read_text(path, buf, sizeof(buf)) < 0) continue;
        if (!text_is(buf, "0x1110")) continue;
        /* No driver claims this device, so the kernel has
         * assigned the BARs but left Memory Space disabled
         * in the command register: the BAR would decode
         * nothing.  Enable it through the sysfs config
         * file ("/device" -> "/config", same length). */
        {
            u64 k = slen(path) - 6;
            const char *sfx = "config";
            u64 t;
            i64 cfd;
            unsigned short cmd = 0;
            for (t = 0; sfx[t]; t++) path[k + t] = sfx[t];
            path[k + t] = 0;
            cfd = syscall4(SYS_openat, (u64)AT_FDCWD,
                           (u64)path, 2 /* O_RDWR */, 0);
            if (cfd >= 0) {
                syscall4(SYS_pread64, (u64)cfd, (u64)&cmd, 2, 4);
                cmd = (unsigned short)(cmd | 0x2);
                syscall4(SYS_pwrite64, (u64)cfd, (u64)&cmd, 2, 4);
                syscall4(SYS_close, (u64)cfd, 0, 0, 0);
            }
        }
        /* replace "/config" with "/resource", parse line 3 */
        {
            u64 k = slen(path) - 6;
            const char *sfx = "resource";
            u64 t, lines = 0;
            const char *p;
            for (t = 0; sfx[t]; t++) path[k + t] = sfx[t];
            path[k + t] = 0;
            if (read_text(path, buf, sizeof(buf)) < 0) return 0;
            p = buf;
            while (*p && lines < 2) {
                if (*p == '\n') lines++;
                p++;
            }
            return parse_hex(p);
        }
    }
    return CHAN_FIXED_ADDR;        /* no ivshmem in sight:
                                    * the single-machine
                                    * DRAM window */

}

struct chan_hdr {
    volatile u64 magic;
    volatile u64 req_seq;
    volatile u64 resp_seq;
    volatile u64 op;
    volatile u64 comp;
    volatile u64 offset;
    volatile u64 want;
    volatile u64 result;
    volatile u64 resp_len;
    volatile u64 svc_ready;
    volatile u64 done_flag;
};

#define CHAN_MAGIC 0x4657454Eul

static void barrier(void) { __asm__ volatile("dmb ish" ::: "memory"); }

void _start(void)
{
    static const char *paths[3] = {
        "/fw/bl31.bin", "/fw/rmm.img", "/fw/bl33.bin"
    };
    i64 fds[3];
    u64 sizes[3];
    int i;
    i64 mfd;
    struct chan_hdr *h;
    volatile unsigned char *data;
    u64 seen = 0;

    say("FWENVSVC-UP\n");
    for (i = 0; i < 3; i++) {
        fds[i] = syscall4(SYS_openat, (u64)AT_FDCWD,
                          (u64)paths[i], 0 /* O_RDONLY */, 0);
        if (fds[i] < 0) {
            say("FWENVSVC-NOFILE comp=");
            say_dec((u64)i);
            say("\n");
            spin();
        }
        sizes[i] = (u64)syscall4(SYS_lseek, (u64)fds[i], 0,
                                 2 /* SEEK_END */, 0);
        syscall4(SYS_lseek, (u64)fds[i], 0, 0 /* SEEK_SET */, 0);
        say("FWENVSVC-FILE comp=");
        say_dec((u64)i);
        say(" size=");
        say_dec(sizes[i]);
        say("\n");
    }

    {
        u64 bar = find_chan_bar();
        if (bar == 0) {
            say("FWENVSVC-NOBAR\n");
            spin();
        }
        say("FWENVSVC-BAR addr=");
        say_dec(bar);
        say("\n");
        mfd = syscall4(SYS_openat, (u64)AT_FDCWD, (u64)"/dev/mem",
                       0x101002 /* O_RDWR | O_SYNC */, 0);
        if (mfd < 0) {
            say("FWENVSVC-NODEVMEM\n");
            spin();
        }
        /* The mmap offset is the physical byte address. */
        h = (struct chan_hdr *)syscall6(SYS_mmap, 0, 0x200000,
                                        3 /* PROT_READ|PROT_WRITE */,
                                        1 /* MAP_SHARED */, (u64)mfd,
                                        bar);
        if ((i64)h < 0 && (i64)h > -4096) {
            say("FWENVSVC-NOMMAP\n");
            spin();
        }
    }
    data = (volatile unsigned char *)((char *)h + 0x1000);

    while (h->magic != CHAN_MAGIC) { /* wait for the client */ }
    barrier();
    h->svc_ready = 1;
    barrier();
    say("FWENVSVC-READY\n");

    for (;;) {
        u64 seq, op, comp, offset, want;
        i64 result = 0;
        u64 resp_len = 0;

        while (h->req_seq == seen) { /* poll */ }
        barrier();
        seq = h->req_seq;
        op = h->op;
        comp = h->comp;
        offset = h->offset;
        want = h->want;

        if (op == 1) {             /* STAT */
            if (comp > 2) result = -1;
            else resp_len = sizes[comp];
        } else if (op == 2) {      /* READ */
            if (comp > 2 || want > 0x8000) {
                result = -1;
            } else {
                i64 n = syscall4(SYS_pread64, (u64)fds[comp],
                                 (u64)data, want, offset);
                if (n < 0) result = -1;
                else resp_len = (u64)n;
            }
        } else if (op == 3) {      /* DONE */
            result = 0;
        } else {
            result = -1;
        }

        h->result = (u64)result;
        h->resp_len = resp_len;
        barrier();
        h->resp_seq = seq;
        seen = seq;
        barrier();

        if (op == 3) {
            say("FWENVSVC-DONE\n");
            /* Tell the constructor the service is complete,
             * then power this machine off. */
            barrier();
            h->done_flag = 1;
            barrier();
            syscall4(SYS_reboot, 0xfee1dead, 672274793,
                     0x4321fedc /* POWER_OFF */, 0);
            spin();
        }
    }
}
