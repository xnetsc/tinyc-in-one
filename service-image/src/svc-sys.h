/* svc-sys.h - raw system calls for the service image's
 * userland (init and the service daemon): no libc exists in
 * the image, so the two programs speak to the kernel
 * directly.  aarch64 and riscv64 share the asm-generic
 * numbering; x86_64 has its own.
 */
#ifndef SVC_SYS_H
#define SVC_SYS_H

#include <stdint.h>
#include <stddef.h>

#if defined(__aarch64__) || defined(__riscv)
#define SYS_read          63
#define SYS_write         64
#define SYS_close         57
#define SYS_lseek         62
#define SYS_pread64       67
#define SYS_pwrite64      68
#define SYS_fdatasync     83
#define SYS_openat        56
#define SYS_mkdirat       34
#define SYS_unlinkat      35
#define SYS_getdents64    61
#define SYS_newfstatat    79
#define SYS_fstat         80
#define SYS_ioctl         29
#define SYS_mount         40
#define SYS_umount2       39
#define SYS_exit          93
#define SYS_exit_group    94
#define SYS_nanosleep     101
#define SYS_clock_gettime 113
#define SYS_kill          129
#define SYS_rt_sigaction  134
#define SYS_getpid        172
#define SYS_socket        198
#define SYS_bind          200
#define SYS_listen        201
#define SYS_accept        202
#define SYS_connect       203
#define SYS_sendto        206
#define SYS_recvfrom      207
#define SYS_setsockopt    208
#define SYS_clone         220
#define SYS_execve        221
#define SYS_mmap          222
#define SYS_munmap        215
#define SYS_ppoll         73
#define SYS_wait4         260
#define SYS_syncfs        267
#define SYS_finit_module  273
#define SYS_sync          162
#define SYS_reboot        142
#define SYS_kexec_file_load 294
#define SYS_syslog        116
#elif defined(__x86_64__)
#define SYS_read          0
#define SYS_write         1
#define SYS_close         3
#define SYS_fstat         5
#define SYS_lseek         8
#define SYS_mmap          9
#define SYS_munmap        11
#define SYS_ioctl         16
#define SYS_pread64       17
#define SYS_pwrite64      18
#define SYS_fdatasync     75
#define SYS_nanosleep     35
#define SYS_getpid        39
#define SYS_munmap        11
#define SYS_socket        41
#define SYS_connect       42
#define SYS_accept        43
#define SYS_bind          49
#define SYS_listen        50
#define SYS_sendto        44
#define SYS_recvfrom      45
#define SYS_setsockopt    54
#define SYS_clone         57
#define SYS_execve        59
#define SYS_exit          60
#define SYS_wait4         61
#define SYS_mount         165
#define SYS_umount2       166
#define SYS_getdents64    217
#define SYS_clock_gettime 228
#define SYS_exit_group    231
#define SYS_openat        257
#define SYS_mkdirat       258
#define SYS_newfstatat    262
#define SYS_unlinkat      263
#define SYS_ppoll         271
#define SYS_syncfs        306
#define SYS_finit_module  313
#define SYS_kill          62
#define SYS_rt_sigaction  13
#define SYS_sync          162
#define SYS_reboot        169
#define SYS_kexec_file_load 320
#define SYS_syslog        103
#else
#error "svc-sys.h: no syscall table for this architecture"
#endif

/* a full memory barrier: shared-window contents must be
 * visible to the other side before the index that publishes
 * them moves */
#if defined(__aarch64__)
#define svc_barrier() __asm__ volatile("dsb sy" ::: "memory")
#elif defined(__x86_64__)
#define svc_barrier() __asm__ volatile("mfence" ::: "memory")
#elif defined(__riscv)
#define svc_barrier() __asm__ volatile("fence" ::: "memory")
#endif

#if defined(__aarch64__)
static inline long svc_sc(long n, long a, long b, long c,
                          long d, long e, long f)
{
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    __asm__ volatile("svc 0" : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3),
                       "r"(x4), "r"(x5) : "memory");
    return x0;
}
#elif defined(__x86_64__)
static inline long svc_sc(long n, long a, long b, long c,
                          long d, long e, long f)
{
    long r;
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    __asm__ volatile("syscall" : "=a"(r)
                     : "a"(n), "D"(a), "S"(b), "d"(c),
                       "r"(r10), "r"(r8), "r"(r9)
                     : "rcx", "r11", "memory");
    return r;
}
#elif defined(__riscv)
static inline long svc_sc(long n, long a, long b, long c,
                          long d, long e, long f)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = a;
    register long a1 __asm__("a1") = b;
    register long a2 __asm__("a2") = c;
    register long a3 __asm__("a3") = d;
    register long a4 __asm__("a4") = e;
    register long a5 __asm__("a5") = f;
    __asm__ volatile("ecall" : "+r"(a0)
                     : "r"(a7), "r"(a1), "r"(a2), "r"(a3),
                       "r"(a4), "r"(a5) : "memory");
    return a0;
}
#endif

#define sc0(n)          svc_sc(n, 0, 0, 0, 0, 0, 0)
#define sc1(n, a)       svc_sc(n, (long)(a), 0, 0, 0, 0, 0)
#define sc2(n, a, b)    svc_sc(n, (long)(a), (long)(b), 0, 0, 0, 0)
#define sc3(n, a, b, c) svc_sc(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)
#define sc4(n, a, b, c, d) \
    svc_sc(n, (long)(a), (long)(b), (long)(c), (long)(d), 0, 0)
#define sc5(n, a, b, c, d, e) \
    svc_sc(n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), 0)
#define sc6(n, a, b, c, d, e, f) \
    svc_sc(n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))

/* Writing to a socket whose peer has gone away must fail
 * with EPIPE, not kill the writer: both ends of a relay
 * connection in this image handle a dead peer by dropping
 * the connection and carrying on, which only works if the
 * write returns an error.  Every relay participant calls
 * this once at startup. */
static inline void svc_ignore_sigpipe(void)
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
    sc4(SYS_rt_sigaction, 13 /* SIGPIPE */, &sa, 0, 8);
}

/* small freestanding helpers */
static inline unsigned svc_strlen(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}
static inline void svc_memcpy(void *dst, const void *src, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
}
static inline void svc_memset(void *dst, int c, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = (uint8_t)c;
}
static inline int svc_streq(const char *a, const char *b)
{
    unsigned i = 0;
    while (a[i] && a[i] == b[i])
        i++;
    return a[i] == b[i];
}
static inline void svc_puts(int fd, const char *s)
{
    sc3(SYS_write, fd, s, svc_strlen(s));
}

/* errno values used below (identical on the three targets) */
#define SVC_EPERM   1
#define SVC_ENOENT  2
#define SVC_EIO     5
#define SVC_EBADF   9
#define SVC_EAGAIN  11
#define SVC_ENOMEM  12
#define SVC_EACCES  13
#define SVC_EEXIST  17
#define SVC_ENODEV  19
#define SVC_ENOTDIR 20
#define SVC_EISDIR  21
#define SVC_EINVAL  22
#define SVC_EMFILE  24
#define SVC_ENOSPC  28
#define SVC_EROFS   30
#define SVC_ENAMETOOLONG 36
#define SVC_ENOSYS  38
#define SVC_ENOTEMPTY 39
#define SVC_ELOOP   40
#define SVC_ECONNRESET 104
#define SVC_ENOTCONN   107
#define SVC_ETIMEDOUT  110

#define AT_FDCWD (-100)
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  0x40
#define O_EXCL   0x80
#define O_TRUNC  0x200
#define O_APPEND 0x400
/* O_DIRECTORY is one of the few open flags whose value is
 * not the same on every target: the asm-generic value
 * (0200000, 0x10000 - also x86_64's) is O_DIRECT on
 * aarch64, whose own uapi header (arch/arm64/include/
 * uapi/asm/fcntl.h) numbers O_DIRECTORY 040000 (0x4000)
 * and O_DIRECT 0200000.  This block previously carried
 * the generic value for all targets, so on aarch64 every
 * directory open asked for O_DIRECT instead and the
 * kernel answered EINVAL for vfat/ext4/ntfs directories
 * alike (measured in round 182: openat with the bit set
 * failed -22 on all three filesystems, without it the
 * same opens succeeded; the failure sat behind the
 * stdio leg's earlier checks and no seat had ever
 * exercised a directory listing on aarch64). */
#if defined(__aarch64__)
#define O_DIRECTORY 0x4000
#else
#define O_DIRECTORY 0x10000
#endif
#define O_CLOEXEC   0x80000

#if defined(__x86_64__)
struct svc_stat {
    uint64_t st_dev, st_ino, st_nlink;
    uint32_t st_mode, st_uid, st_gid, st_pad0;
    uint64_t st_rdev, st_size, st_blksize, st_blocks;
    uint64_t st_atime, st_atimensec, st_mtime, st_mtimensec,
             st_ctime, st_ctimensec;
    int64_t __reserved[3];
};
#else /* the asm-generic layout (aarch64, riscv64) */
struct svc_stat {
    uint64_t st_dev, st_ino;
    uint32_t st_mode, st_nlink, st_uid, st_gid;
    uint64_t st_rdev, __pad1;
    int64_t  st_size;
    int32_t  st_blksize, __pad2;
    int64_t  st_blocks;
    int64_t  st_atime;
    uint64_t st_atimensec;
    int64_t  st_mtime;
    uint64_t st_mtimensec;
    int64_t  st_ctime;
    uint64_t st_ctimensec;
    int32_t  __unused[2];
};
#endif

struct svc_timespec {
    int64_t tv_sec, tv_nsec;
};

struct svc_pollfd {
    int fd;
    short events, revents;
};
#define SVC_POLLIN 0x1

#endif /* SVC_SYS_H */
