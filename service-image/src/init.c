/* init.c - the service image's init, extended for the SGX +
 * Docker capability rows (round 158).
 *
 * This file replaces service-image/src/init.c at integration
 * (round-154 file is the base; everything the base init did
 * is unchanged - devtmpfs, the channel module, the /fat,
 * /ext4, /ntfs mount points, and the supervise-svcd loop).
 * What the new capability rows add is more supervised
 * children of the same kind, started and restarted by this
 * loop and by nothing else:
 *
 *   - aesmd (the SGX platform software daemon), when the
 *     image carries it: a framework daemon like svcd, not a
 *     user payload.  It runs with its own directory as cwd
 *     and its library path set, in --no-daemon mode so this
 *     loop sees its exits.  On a machine without SGX it
 *     starts, loads its bundles and stays up; enclave
 *     operations fail at the driver, the daemon does not.
 *   - dockerd (the container runtime), when the image
 *     carries it, with the shipped daemon configuration.
 *     Before it starts, this init mounts /proc, /sys and the
 *     cgroup2 hierarchy and creates its data root layout -
 *     the mounts are the runtime's, they exist because the
 *     Docker row of the capability list exists.
 *
 * A third, optional child exists only in acceptance images:
 * /acceptance, run once; when it exits, init powers the
 * machine off.  Shipping images do not carry the file and
 * the branch never triggers there.
 *
 * Respawns are paced by the child's last life (see
 * respawn_delay): a daemon that ran a second or more comes
 * back at the base delay, while a child dying inside a
 * second backs off geometrically to a 3.2 s cap, so one
 * unstartable child cannot spin the supervisor against the
 * service's real work.
 */
#include "svc-sys.h"

#if defined(__x86_64__)
#define SYS_chdir_nr   80
#define SYS_reboot_nr  169
#define SYS_symlinkat_nr 266
#define SYS_getdents64_nr 217
#define SYS_statx_nr   332
#define SYS_chroot_nr  161
#define SYS_readlinkat_nr 267
#define SYS_fchmod_nr  91
#elif defined(__aarch64__) || defined(__riscv)
#define SYS_chdir_nr   49
#define SYS_reboot_nr  142
#define SYS_symlinkat_nr 35
#define SYS_getdents64_nr 61
#define SYS_statx_nr   291
#define SYS_chroot_nr  51
#define SYS_readlinkat_nr 78
#define SYS_fchmod_nr  52
#endif
/* O_DIRECTORY is one of the few open flags whose value is
 * not uniform across architectures: 0200000 (octal) on
 * x86_64 and asm-generic (riscv64), but 040000 on arm64
 * (arch/arm64/include/uapi/asm/fcntl.h).  Passing the x86
 * value on arm64 makes openat fail with EINVAL. */
#if defined(__aarch64__)
#define O_DIRECTORY_VAL 040000
#else
#define O_DIRECTORY_VAL 0200000
#endif
#define LINUX_REBOOT_MAGIC1   0xfee1dead
#define LINUX_REBOOT_MAGIC2   0x28121969
#define LINUX_REBOOT_CMD_POWER_OFF 0x4321fedc

static void note(const char *s)
{
    svc_puts(1, s);
}

static void sleep_ms(long ms)
{
    struct svc_timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000;
    sc2(SYS_nanosleep, &ts, 0);
}

static int exists(const char *p)
{
    long fd = sc3(SYS_openat, AT_FDCWD, p, O_RDONLY);
    if (fd < 0)
        return 0;
    sc1(SYS_close, fd);
    return 1;
}

static void mkdir1(const char *p)
{
    sc3(SYS_mkdirat, AT_FDCWD, p, 0755);
}

struct child {
    const char *path;
    const char *const *argv;
    const char *const *envp;
    const char *cwd;      /* 0: inherit */
    int respawn;          /* daemons: 1; acceptance: 0 */
    long pid;             /* 0: not running */
    int present;
    long born_ms;         /* spawn time, monotonic clock */
    unsigned fast_exits;  /* consecutive sub-second lives */
};

static const char *const svcd_argv[] = { "/svcd", 0 };
static const char *const sevcd_argv[] = { "/sevcd", 0 };
static const char *const sevcd_envp[] = { 0 };
static const char *const tdxcd_argv[] = { "/tdxcd", 0 };
static const char *const tdxcd_envp[] = { 0 };
static const char *const ccacd_argv[] = { "/ccacd", 0 };
static const char *const ccacd_envp[] = { 0 };
static const char *const coved_argv[] = { "/coved", 0 };
static const char *const coved_envp[] = { 0 };
static const char *const svcwork_argv[] = { "/svcwork", 0 };
static const char *const svcwork_envp[] = { 0 };
static const char *const svcd_envp[] = { 0 };
static const char *const aesm_argv[] = {
    "/opt/intel/sgx-aesm-service/aesm/aesm_service",
    "--no-daemon", 0
};
static const char *const aesm_envp[] = {
    "LD_LIBRARY_PATH=/opt/intel/sgx-aesm-service/aesm:"
    "/usr/lib/x86_64-linux-gnu",
    "AESM_PATH=/opt/intel/sgx-aesm-service/aesm",
    0
};
static const char *const dockerd_argv[] = {
    "/usr/bin/dockerd",
    "--config-file", "/etc/docker/daemon.json", 0
};
static const char *const dockerd_envp[] = {
    "PATH=/usr/bin:/usr/sbin:/bin",
    "HOME=/root",
    0
};
static const char *const acceptance_argv[] = { "/acceptance", 0 };
static const char *const acceptance_envp[] = {
    "PATH=/usr/bin:/bin", 0
};

static struct child children[] = {
    { "/sevcd", sevcd_argv, sevcd_envp, 0, 1, 0, 0 },
    { "/tdxcd", tdxcd_argv, tdxcd_envp, 0, 1, 0, 0 },
    { "/ccacd", ccacd_argv, ccacd_envp, 0, 1, 0, 0 },
    { "/coved", coved_argv, coved_envp, 0, 1, 0, 0 },
    { "/svcd", svcd_argv, svcd_envp, 0, 1, 0, 1 },
    { "/svcwork", svcwork_argv, svcwork_envp, 0, 1, 0, 0 },
    { "/opt/intel/sgx-aesm-service/aesm/aesm_service",
      aesm_argv, aesm_envp,
      "/opt/intel/sgx-aesm-service/aesm", 1, 0, 0 },
    { "/usr/bin/dockerd", dockerd_argv, dockerd_envp, 0, 1, 0, 0 },
    { "/acceptance", acceptance_argv, acceptance_envp,
      0, 0, 0, 0 },
};
#define NCHILDREN (sizeof(children) / sizeof(children[0]))

/* --- root move ------------------------------------------------
 * The image boots on the kernel's initial rootfs, whose
 * mount is its own parent - and pivot_root refuses
 * (EINVAL, "not attached") while the caller's root mount
 * has no parent.  Container runtimes jail their processes
 * with pivot_root, so before anything else runs, the
 * image's content is copied onto a tmpfs and that mount is
 * moved over / (the switch_root arrangement): the new
 * root's parent is the old rootfs, and pivot_root works
 * for every process below.  The old rootfs stays mounted
 * underneath as the parent, but once the move completes
 * its content is released (see release_old_root below):
 * the parentage pivot_root needs is the mount itself,
 * not the files on it, and an unreleased copy of the
 * whole image in RAM is what the snapshot machinery's
 * preallocation later fails against.  Mount points
 * created before the move (devtmpfs) and after it
 * (proc/sys/cgroup) are not copied; their directories
 * are re-created empty and re-mounted by the caller. */
struct statx_min {
    /* the kernel's struct statx, exactly 256 bytes: the
     * kernel writes all of it, so a shorter buffer would
     * be overrun on the stack */
    unsigned int mask, blksize;
    unsigned long long attributes;
    unsigned int nlink, uid, gid;
    unsigned short mode;
    unsigned short spare0;
    unsigned long long ino, size, blocks, attributes_mask;
    struct { long long sec; unsigned int ns; int reserved; }
        atime, btime, ctime, mtime;
    unsigned int rdev_major, rdev_minor, dev_major, dev_minor;
    unsigned long long mnt_id;
    unsigned int dio_mem_align, dio_offset_align;
    unsigned long long spare3[12];
};

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int seq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static void scat(char *dst, const char *a, const char *b)
{
    int i = 0, j = 0;
    while (a[i]) { dst[i] = a[i]; i++; }
    if (i && dst[i - 1] != '/' && b[0] != '/') dst[i++] = '/';
    while (b[j]) dst[i++] = b[j++];
    dst[i] = 0;
}

static char copy_buf[65536];

static void copy_tree_d(const char *src, const char *dst, int top, int depth);
static void copy_tree(const char *src, const char *dst, int top)
{
    copy_tree_d(src, dst, top, 0);
}
static void copy_tree_d(const char *src, const char *dst, int top, int depth)
{
    /* per-call buffer: the walk recurses, and a shared
     * buffer would be overwritten by the child call while
     * the parent is still iterating it */
    char dents_buf[16384];
    long fd = sc3(SYS_openat, AT_FDCWD, src,
                  O_DIRECTORY_VAL);
    long n;
    if (fd < 0)
        return;
    for (;;) {
        long off = 0;
        n = sc3(SYS_getdents64_nr, fd, dents_buf, sizeof(dents_buf));
        if (n <= 0)
            break;
        while (off < n) {
            /* linux_dirent64: ino(8) off(8) reclen(2) type(1) name */
            unsigned short reclen = *(unsigned short *)(dents_buf + off + 16);
            unsigned char type = *(unsigned char *)(dents_buf + off + 18);
            const char *name = dents_buf + off + 19;
            char sp[512], dp[512];
            struct statx_min stx;
            off += reclen;
            if (seq(name, ".") || seq(name, ".."))
                continue;
            /* mounts and the move target: create the
             * directory in the new root, do not descend */
            if (top && (seq(name, "newroot") || seq(name, "proc")
                        || seq(name, "sys") || seq(name, "dev"))) {
                scat(dp, dst, name);
                sc3(SYS_mkdirat, AT_FDCWD, dp, 0755);
                continue;
            }
            scat(sp, src, name);
            scat(dp, dst, name);
            if (sc5(SYS_statx_nr, AT_FDCWD, sp, 0, 0x7ff, &stx) < 0)
                continue;
            if (type == 4 /* DT_DIR */) {
                sc3(SYS_mkdirat, AT_FDCWD, dp, 0755);
                copy_tree_d(sp, dp, 0, depth + 1);
            } else if (type == 10 /* DT_LNK */) {
                char tgt[512];
                long m = sc4(SYS_readlinkat_nr, AT_FDCWD, sp,
                             tgt, sizeof(tgt) - 1);
                if (m > 0) {
                    tgt[m] = 0;
                    sc3(SYS_symlinkat_nr, tgt, AT_FDCWD, dp);
                }
            } else if (type == 8 /* DT_REG */) {
                long in = sc3(SYS_openat, AT_FDCWD, sp, 0 /* O_RDONLY */);
                long out;
                if (in < 0)
                    continue;
                out = sc4(SYS_openat, AT_FDCWD, dp,
                          0100 /* O_CREAT */ | 01 /* O_WRONLY */
                          | 01000 /* O_TRUNC */, stx.mode & 07777);
                if (out >= 0) {
                    long r;
                    while ((r = sc3(SYS_read, in, copy_buf,
                                    sizeof(copy_buf))) > 0) {
                        long woff = 0;
                        while (woff < r) {
                            long w = sc3(SYS_write, out,
                                         copy_buf + woff, r - woff);
                            if (w <= 0)
                                break;
                            woff += w;
                        }
                    }
                    sc1(SYS_close, out);
                }
                sc1(SYS_close, in);
            }
            /* anything else (devices, fifos) is not image
             * content: /dev is devtmpfs, recreated by mount */
        }
    }
    sc1(SYS_close, fd);
}

#define AT_REMOVEDIR_VAL 0x200

/* Release the initial rootfs's content after the root
 * move: every file and directory on the old root mount is
 * unlinked through the dirfd taken before the move, so
 * its RAM goes back to the allocator while the (now
 * empty) mount itself stays in place as the new root's
 * parent.  Two guards keep the walk on the old root's own
 * filesystem: the move target at the top is skipped by
 * name (the live root hangs under it), and a directory
 * whose device differs from the old root's is a mount
 * (devtmpfs on the old /dev, the new root itself) and is
 * never entered.  The walk repeats until a full pass
 * deletes nothing, because unlinking entries while a
 * getdents scan is in flight can move the scan past a
 * neighbour.  init's own executable stays allocated under
 * its unlinked inode until init exits, which is one
 * small binary; everything else on the old root has no
 * opener at this point - every daemon starts afterwards,
 * from the new root. */
static void release_tree(long dirfd, unsigned int dmaj,
                         unsigned int dmin, int top)
{
    /* per-call buffer, as in copy_tree_d: the walk
     * recurses */
    char dents_buf[16384];
    int progress = 1;
    while (progress) {
        long n;
        progress = 0;
        sc3(SYS_lseek, dirfd, 0, 0 /* SEEK_SET */);
        for (;;) {
            long off = 0;
            n = sc3(SYS_getdents64_nr, dirfd, dents_buf,
                    sizeof(dents_buf));
            if (n <= 0)
                break;
            while (off < n) {
                unsigned short reclen =
                    *(unsigned short *)(dents_buf + off + 16);
                unsigned char type =
                    *(unsigned char *)(dents_buf + off + 18);
                const char *name = dents_buf + off + 19;
                struct statx_min stx;
                off += reclen;
                if (seq(name, ".") || seq(name, ".."))
                    continue;
                if (top && seq(name, "newroot"))
                    continue;
                if (type == 4 /* DT_DIR */) {
                    long sub;
                    if (sc5(SYS_statx_nr, dirfd, name, 0,
                            0x7ff, &stx) < 0)
                        continue;
                    if (stx.dev_major != dmaj
                        || stx.dev_minor != dmin)
                        continue;
                    sub = sc3(SYS_openat, dirfd, name,
                              O_RDONLY | O_DIRECTORY_VAL);
                    if (sub < 0)
                        continue;
                    release_tree(sub, dmaj, dmin, 0);
                    sc1(SYS_close, sub);
                    if (sc3(SYS_unlinkat, dirfd, name,
                            AT_REMOVEDIR_VAL) >= 0)
                        progress = 1;
                } else {
                    if (sc3(SYS_unlinkat, dirfd, name, 0)
                            >= 0)
                        progress = 1;
                }
            }
        }
    }
}

static void move_root(void)
{
    /* the old root, taken before the move: after MS_MOVE
     * it is covered by the new root and no path reaches
     * it, but a dirfd held across the move still does.
     * Without the dirfd or its device numbers the release
     * below cannot be guarded, and does not happen. */
    long oldroot = sc3(SYS_openat, AT_FDCWD, "/",
                       O_RDONLY | O_DIRECTORY_VAL);
    struct statx_min rootst;
    int have_root = oldroot >= 0
        && sc5(SYS_statx_nr, AT_FDCWD, "/", 0, 0x7ff,
               &rootst) >= 0;
    mkdir1("/newroot");
    if (sc5(SYS_mount, "tmpfs", "/newroot", "tmpfs", 0, "") < 0) {
        note("[svc-init] root move: tmpfs mount failed, staying on rootfs\n");
        return;
    }
    copy_tree("/", "/newroot", 1);
    sc1(SYS_chdir_nr, "/newroot");
    if (sc5(SYS_mount, "/newroot", "/", "", 8192 /* MS_MOVE */, "") < 0) {
        note("[svc-init] root move: MS_MOVE failed, staying on rootfs\n");
        sc1(SYS_chdir_nr, "/");
        return;
    }
    sc1(SYS_chroot_nr, ".");
    sc1(SYS_chdir_nr, "/");
    note("[svc-init] root moved onto tmpfs\n");
    if (have_root) {
        release_tree(oldroot, rootst.dev_major,
                     rootst.dev_minor, 1);
        note("[svc-init] root move: initial rootfs content "
             "released, its empty mount stays as the new "
             "root's parent\n");
    }
    if (oldroot >= 0)
        sc1(SYS_close, oldroot);
    /* devtmpfs was mounted on the old root; mount it here */
    sc5(SYS_mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
}

#define CLOCK_MONOTONIC 1

static long now_ms(void)
{
    struct svc_timespec ts;

    if (sc2(SYS_clock_gettime, CLOCK_MONOTONIC, &ts) < 0)
        return 0;
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* The delay before a respawned child is started again.
 * A child that lived a second or more is a daemon taking
 * a designed restart (the daemon-replacement path stops
 * svcd on purpose): it comes back at the base delay, as
 * always, and clears the count.  A child that dies inside
 * a second is failing permanently - a missing device, a
 * bad image - and an immediate restart only repeats the
 * failure, so each such fast exit doubles the delay
 * (100 ms base, 3.2 s cap) until a life reaches a second.
 * Without this, one unstartable child is a fork, exec and
 * console loop at full rate forever, and its churn starves
 * the service's real work running beside it. */
static long respawn_delay(struct child *c)
{
    long lived = now_ms() - c->born_ms;

    if (c->born_ms && lived >= 0 && lived < 1000) {
        if (c->fast_exits < 5)
            c->fast_exits++;
        return 100L << c->fast_exits;
    }
    c->fast_exits = 0;
    return 100;
}

static void spawn(struct child *c)
{
    long pid = sc1(SYS_clone, 17 /* SIGCHLD */);
    if (pid == 0) {
        if (c->cwd)
            sc1(SYS_chdir_nr, c->cwd);
        sc3(SYS_execve, c->path, c->argv, c->envp);
        sc1(SYS_exit_group, 127);
    }
    c->pid = pid > 0 ? pid : 0;
    if (pid > 0)
        c->born_ms = now_ms();
    if (pid < 0)
        note("[svc-init] fork failed\n");
}

void _start(void)
{
    long fd;
    unsigned i;
    int acceptance_seen = 0;

    note("[svc-init] service image init\n");

    sc5(SYS_mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);

    fd = sc3(SYS_openat, AT_FDCWD, "/tinycsvc.ko", O_RDONLY);
    if (fd < 0) {
        note("[svc-init] FATAL: no channel module in the image\n");
    } else {
        /* the channel module's parameters travel with
         * the load call: kernel-command-line parameters
         * for a loadable module are collected by the
         * module loader (modprobe's documented role),
         * not by the kernel, and this init is the loader.
         * The image build hands the parameters in at
         * compile time (TINYCSVC_MODULE_PARAMS, from the
         * same partition constants as the command line);
         * a seat whose module reads its facts from a
         * device tree defines none and loads with an
         * empty string, as before. */
#ifndef TINYCSVC_MODULE_PARAMS
#define TINYCSVC_MODULE_PARAMS ""
#endif
        long rc = sc3(SYS_finit_module, fd,
                      TINYCSVC_MODULE_PARAMS, 0);
        if (rc < 0)
            note("[svc-init] FATAL: channel module load failed\n");
        sc1(SYS_close, fd);
    }

    move_root();

    mkdir1("/fat");
    mkdir1("/ext4");
    mkdir1("/ntfs");
    /* the firmware-bytes store of the firmware-environment
     * construction surface: firmware images a caller asks
     * the service side to hold live here, on the service
     * side's own storage */
    mkdir1("/fwenv");

    /* The container runtime's mounts and layout (see the
     * header comment): /proc, /sys, cgroup2, and the data
     * root's parent directories.  The data root itself is
     * prepared by the daemon on the storage the image is
     * configured with. */
    mkdir1("/proc");
    mkdir1("/sys");
    mkdir1("/sys/fs");
    mkdir1("/sys/fs/cgroup");
    mkdir1("/run");
    mkdir1("/var");
    /* /var/run is a symlink to /run, as on stock Linux:
     * the daemons' sockets live under /run (tmpfs) and are
     * reached through both spellings - docker's CLI default
     * socket path is /var/run/docker.sock. */
    sc3(SYS_symlinkat_nr, "/run", AT_FDCWD, "/var/run");
    mkdir1("/var/opt");
    mkdir1("/var/opt/aesmd");
    mkdir1("/var/run/aesmd");
    mkdir1("/var/lib");
    mkdir1("/root");
    /* The kernel mounts the initial rootfs SHARED, and
     * pivot_root refuses (EINVAL) while the root mount's
     * parent chain is shared - container runtimes jail
     * their processes with pivot_root, so the root tree is
     * made private here, the same arrangement a stock init
     * establishes before anything else runs. */
    sc5(SYS_mount, "", "/", "", 16384 | 262144 /* MS_REC|MS_PRIVATE */, "");
    sc5(SYS_mount, "proc", "/proc", "proc", 0, 0);
    sc5(SYS_mount, "sysfs", "/sys", "sysfs", 0, 0);
    sc5(SYS_mount, "cgroup2", "/sys/fs/cgroup", "cgroup2", 0, 0);
    sc5(SYS_mount, "tmpfs", "/run", "tmpfs", 0, "");
    mkdir1("/run/aesmd");
    mkdir1("/var/run/aesmd");

    for (i = 0; i < NCHILDREN; i++) {
        if (seq(children[i].path, "/svcd"))
            continue;               /* svcd: always present */
        if (seq(children[i].path, "/svcwork")) {
            /* the peer seat's resource worker: only an image
             * carrying the /peer marker runs it */
            children[i].present = exists("/peer")
                                  && exists(children[i].path);
            if (children[i].present) {
                note("[svc-init] supervising ");
                note(children[i].path);
                note("\n");
            }
            continue;
        }
        children[i].present = exists(children[i].path);
        if (children[i].present) {
            note("[svc-init] supervising ");
            note(children[i].path);
            note("\n");
        }
    }
    if (children[NCHILDREN - 1].present)
        acceptance_seen = 1;

    for (i = 0; i < NCHILDREN; i++)
        if (children[i].present)
            spawn(&children[i]);

    for (;;) {
        int status = 0;
        long pid = sc4(SYS_wait4, -1, &status, 0, 0);
        if (pid < 0) {
            sleep_ms(200);
            continue;
        }
        for (i = 0; i < NCHILDREN; i++) {
            if (children[i].pid != pid)
                continue;
            children[i].pid = 0;
            if (!children[i].respawn) {
                /* the acceptance child finished: its work
                 * is the last thing this boot does */
                note("[svc-init] acceptance done, powering off\n");
                sc4(SYS_reboot_nr, LINUX_REBOOT_MAGIC1,
                    LINUX_REBOOT_MAGIC2,
                    LINUX_REBOOT_CMD_POWER_OFF, 0);
                for (;;)
                    sleep_ms(1000);
            }
            note("[svc-init] child exited, restarting: ");
            note(children[i].path);
            note("\n");
            sleep_ms(respawn_delay(&children[i]));
            spawn(&children[i]);
            break;
        }
        (void)acceptance_seen;
    }
}
