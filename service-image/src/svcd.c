/* svcd.c - the service daemon: the userland half of the
 * service component inside the service Linux.
 *
 * Init starts it (as root - the service work includes
 * mounts, network configuration and raw device access, and
 * the security boundary of this component is the VM
 * boundary and the framework's channel checks, not a
 * privilege split inside the service Linux) and restarts it
 * when it exits.  The daemon is the channel's broker: it
 * takes whole operation intents off the submission ring,
 * executes each one as a local sequence of system calls
 * against the assigned devices, and posts completions.
 * Data never travels inside a descriptor - reads and writes
 * move bytes through the shared window's data area, which
 * the daemon has mapped.
 *
 * Filesystem roots: the flat side's namespace is the FAT
 * volume at /fat; "//ext4/..." and "//ntfs/..." name the
 * other two mounts.  Dot entries are not presented.
 *
 * The OPEN of "//svc/kill" is the lifecycle test trigger:
 * the daemon exits without answering it, init restarts it,
 * and the framework sees a new session - a daemon death and
 * its recovery, on demand.  The exit itself is orderly on
 * the inside: the daemon syncs and unmounts its filesystems
 * first (see the mount registry below), so the death the
 * framework sees never leaves the disks in a state the next
 * life - or an outside reader - cannot use.
 */
#include "svc-sys.h"
#include "tinycsvc-proto.h"
#include "tinycsvc-peer.h" /* the ledger, for the boot
                            * decision section */
#include "tinycsvc-snap.h" /* snapshot management (shared
                            * with the first boot stage) */
#include "sev-relay.h"
#include "cca-relay.h"

#include "tdx-relay.h"
#include "cove-relay.h"


static int chan_fd = -1;
static volatile uint8_t *win;
static volatile struct tinycsvc_hdr *hdr;
static uint8_t *data_area;

static uint32_t caps;
static struct tinycsvc_net_config netcfg;
static int have_netcfg;

static void note(const char *s) { svc_puts(1, s); }

static void note_hex(const char *tag, uint64_t v)
{
    char buf[20];
    int i = 19;
    buf[i] = 0;
    if (!v)
        buf[--i] = '0';
    while (v) {
        unsigned d = (unsigned)(v & 0xf);
        buf[--i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v >>= 4;
    }
    svc_puts(1, tag);
    svc_puts(1, buf + i);
    svc_puts(1, "\n");
}

/* decimal, no trailing newline: the caller composes the
 * line out of pieces, the way note() is used */
static void note_dec(const char *tag, uint64_t v)
{
    char buf[24];
    int i = 23;
    buf[i] = 0;
    if (!v)
        buf[--i] = '0';
    while (v) {
        buf[--i] = (char)('0' + v % 10);
        v /= 10;
    }
    svc_puts(1, tag);
    svc_puts(1, buf + i);
}

/* an IPv4 address in the wire packing the net_config
 * struct and the sock intents use (SVC_IP: the first
 * octet is the least significant byte of the value) */
static void note_ip(const char *tag, uint32_t ip)
{
    int part;
    svc_puts(1, tag);
    for (part = 0; part < 4; part++) {
        if (part)
            svc_puts(1, ".");
        note_dec("", (ip >> (8 * part)) & 0xff);
    }
}

/* ---------------------------------------------------------- */
/* Filesystem roots                                            */
/* ---------------------------------------------------------- */

static int path_exists(const char *p)
{
    struct svc_stat st;
    return sc4(SYS_newfstatat, AT_FDCWD, p, &st, 0) == 0;
}

static void wait_for(const char *p, int tries)
{
    struct svc_timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = 100 * 1000 * 1000;
    while (tries-- > 0) {
        if (path_exists(p))
            return;
        sc2(SYS_nanosleep, &ts, 0);
    }
}

static int try_mount(const char *dev, const char *dir,
                     const char *type, uint32_t cap)
{
    long rc;
    rc = sc5(SYS_mount, dev, dir, type, 0, "");
    if (rc < 0)
        return 0;

    note("[svcd] mounted ");
    svc_puts(1, dir);
    note("\n");
    return cap;
}

/* Mount the filesystem of the given type on dir, from
 * whichever device carries it.  Two distinct orderings
 * are outside this daemon's control, and both are
 * handled here rather than by naming one device:
 *
 * - the disks reach this daemon through the kernel's
 *   asynchronous PCI/NVMe probing, whose completion is
 *   not ordered against this process starting: a device
 *   node can legitimately appear well after the daemon
 *   is running.  The caller waits for the disk nodes
 *   themselves first (200 tries, the way the resource
 *   worker waits for the channel device); each
 *   candidate below then gets a short wait of its own
 *   for its partition node to follow its disk in.
 *
 * - the two controllers' probes also race each other,
 *   so which disk the kernel numbers nvme0 and which
 *   nvme1 varies from boot to boot (measured in the
 *   peer seat: the partitioned disk came up as nvme0
 *   on one boot and as nvme1 on the next, and every
 *   mount named for the other numbering then failed
 *   for the daemon's whole life - caps=0 with all
 *   disks present and healthy).  The disks are told
 *   apart by what they carry, not by the number the
 *   kernel happened to give them: try each candidate
 *   device for the filesystem it is meant to hold. */
/* Is dir already a mount point?  Its device then differs
 * from the root filesystem's. */
static int already_mounted(const char *dir)
{
    struct svc_stat st_dir, st_root;
    if (sc4(SYS_newfstatat, AT_FDCWD, dir, &st_dir, 0) < 0)
        return 0;
    if (sc4(SYS_newfstatat, AT_FDCWD, "/", &st_root, 0) < 0)
        return 0;
    return st_dir.st_dev != st_root.st_dev;
}

static int try_mount_any(const char *const *devs, int ndevs,
                         const char *dir, const char *type,
                         uint32_t cap)
{
    int i;

    /* A previous life of this daemon may have made this
     * mount already: mounts live in the kernel's mount
     * table, not in the daemon process, and init restarts
     * the daemon in the same namespace - the filesystem is
     * still there and serving, and mounting the same
     * device on the same point again is refused, which
     * the first version of this restart path read as "no
     * filesystem" and answered the new handshake with
     * caps=0 for a fully working set (measured in the peer
     * seat's daemon-kill leg).  A live mount counts. */
    if (already_mounted(dir)) {
        note("[svcd] already mounted ");
        svc_puts(1, dir);
        note("\n");
        return cap;
    }
    for (i = 0; i < ndevs; i++) {
        int rc;
        wait_for(devs[i], 20);
        if (!path_exists(devs[i]))
            continue;
        rc = try_mount(devs[i], dir, type, cap);
        if (rc)
            return rc;
    }
    note("[svcd] mount failed: ");
    svc_puts(1, dir);
    note("\n");
    return 0;
}

/* ---------------------------------------------------------- */
/* Mount registry: periodic syncfs, shutdown unmount           */
/* ---------------------------------------------------------- */

/* Every filesystem this daemon mounts is registered here,
 * with an open descriptor on its root held for the daemon's
 * whole life.  Two duties hang off the registry, and both
 * apply to all three data filesystems alike (the sysfs
 * mount in find_nic is a kernel pseudo-filesystem with no
 * on-disk state and is not registered):
 *
 * - the main loop calls syncfs on every registered root
 *   once per turn (and the idle watchdog turn comes at
 *   least once a second), so the on-disk state converges
 *   continuously: filesystem metadata and journals are
 *   written back without waiting for an unmount that, in
 *   the peer seat, never comes - the machine is simply
 *   powered off.  Per-write fdatasync does not do this
 *   part (it never reaches, e.g., ntfs3's $MFTMirr, which
 *   only ntfs_sync_fs updates), and an outside reader of a
 *   never-unmounted volume is refused for exactly that
 *   divergence.
 *
 * - the daemon's own ordered exits unmount every
 *   registered filesystem before exiting
 *   (shutdown_filesystems, below the handle table). */
#define MAX_MOUNTS 3
struct svc_mount {
    const char *dir;
    int root_fd;
};
static struct svc_mount svc_mounts[MAX_MOUNTS];
static int svc_nmounts;

static void register_mount(const char *dir)
{
    long fd;
    if (svc_nmounts >= MAX_MOUNTS)
        return;
    fd = sc3(SYS_openat, AT_FDCWD, dir, 0 /* O_RDONLY */);
    svc_mounts[svc_nmounts].dir = dir;
    svc_mounts[svc_nmounts].root_fd = (int)fd;
    svc_nmounts++;
}

static int mount_and_register(const char *const *devs, int ndevs,
                              const char *dir, const char *type,
                              uint32_t cap)
{
    int rc = try_mount_any(devs, ndevs, dir, type, cap);
    if (rc)
        register_mount(dir);
    return rc;
}

static void syncfs_all(void)
{
    int i;
    for (i = 0; i < svc_nmounts; i++)
        if (svc_mounts[i].root_fd >= 0)
            sc1(SYS_syncfs, svc_mounts[i].root_fd);
}


/* ---------------------------------------------------------- */
/* Handles                                                     */
/* ---------------------------------------------------------- */

#define MAX_HANDLES 32
struct handle {
    int used;
    int fd;
    int is_sock;
};
static struct handle handles[MAX_HANDLES];

static int handle_new(int fd, int is_sock)
{
    int i;
    for (i = 0; i < MAX_HANDLES; i++)
        if (!handles[i].used) {
            handles[i].used = 1;
            handles[i].fd = fd;
            handles[i].is_sock = is_sock;
            return i + 1;
        }
    return -SVC_EMFILE;
}

static struct handle *handle_get(uint64_t h)
{
    if (h == 0 || h > MAX_HANDLES || !handles[h - 1].used)
        return 0;
    return &handles[h - 1];
}

/* The daemon's ordered way out, run by its two kill paths
 * (the OP_KILL intent and the "//svc/kill" open) just
 * before exit_group: close every open handle, then unmount
 * every registered filesystem in reverse mount order.  A
 * plain unmount can be refused EBUSY - the helper
 * components (sevcd, tdxcd, ccacd) may hold files open on
 * the same mounts - so a refused unmount is retried as a
 * lazy detach, which still leaves the volume fully synced
 * and consistent on disk.  Exits that cannot run this -
 * fatal signals, SIGKILL, whole-kernel restarts - are
 * covered by the main loop's per-turn syncfs instead: the
 * stale window they can leave is one turn of requests. */
#define SVC_MNT_DETACH 2
static void shutdown_filesystems(void)
{
    int i;
    for (i = 0; i < MAX_HANDLES; i++)
        if (handles[i].used) {
            sc1(SYS_close, handles[i].fd);
            handles[i].used = 0;
        }
    for (i = svc_nmounts - 1; i >= 0; i--) {
        const char *dir = svc_mounts[i].dir;
        if (svc_mounts[i].root_fd >= 0) {
            sc1(SYS_close, svc_mounts[i].root_fd);
            svc_mounts[i].root_fd = -1;
        }
        if (sc2(SYS_umount2, dir, 0) < 0
            && sc2(SYS_umount2, dir, SVC_MNT_DETACH) < 0)
            continue;
        note("[svcd] unmounted ");
        svc_puts(1, dir);
        note("\n");
    }
}

/* ---------------------------------------------------------- */
/* Path resolution                                             */
/* ---------------------------------------------------------- */

/* returns 1 for the kill trigger; otherwise fills buf with
 * the local path (static storage, requests are serial) */
static char resolved[256];
static int resolve_path(const char *path)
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
        } else if (path[2] == 's' && path[3] == 'v'
                   && path[4] == 'c' && path[5] == '/'
                   && svc_streq(path, "//svc/kill")) {
            return 1;
        }
    }
    {
        unsigned i = 0, j = 0, k = 0;
        while (root[i] && j < 250)
            resolved[j++] = root[i++];
        if (!rest[0])
            resolved[j++] = '/';
        while (rest[k] && j < 250)
            resolved[j++] = rest[k++];
        resolved[j] = 0;
    }
    return 0;
}

/* ---------------------------------------------------------- */
/* Statics for intent execution                                */
/* ---------------------------------------------------------- */

static void fill_stat(struct tinycsvc_stat *out,
                      const struct svc_stat *st)
{
    out->size = (uint64_t)st->st_size;
    out->mtime = (uint64_t)st->st_mtime;
    out->mode = st->st_mode;
    out->carried = TINYCSVC_STAT_CARRIED;
}

static void post_completion(struct tinycsvc_desc *d)
{
    volatile struct tinycsvc_desc *slot =
        &((volatile struct tinycsvc_desc *)(win + TINYCSVC_CMP_OFF))
            [hdr->cmp_head % TINYCSVC_RING_SLOTS];
    unsigned i;
    volatile uint8_t *dst = (volatile uint8_t *)slot;
    const uint8_t *src = (const uint8_t *)d;
    for (i = 0; i < sizeof(*d); i++)
        dst[i] = src[i];
    svc_barrier();
    hdr->cmp_head = hdr->cmp_head + 1;
}

static void ring_bell(void)
{
    char b = 1;
    sc3(SYS_write, chan_fd, &b, 1);
}

/* Post this daemon life's HELLO - at start, and again
 * when the framework asks (TINYCSVC_OP_REHELLO) after
 * detaching and coming back: disable on the peer seats
 * tears down only the framework's own side, so the boot
 * HELLO was consumed by the first enable and no other
 * would ever come.  One rule keeps the ring sound: a
 * HELLO is posted only when the previous one has been
 * consumed - the framework's cmp_tail has passed the
 * index it filled - so an ask that arrives while a
 * HELLO is still outstanding is answered by that HELLO,
 * never by a second one; a session is adopted exactly
 * once per post and the ring never holds two HELLOs of
 * one life.  Returns 1 when it posted. */
static uint32_t hello_index;   /* cmp index the last
                                  HELLO post filled */
static int hello_posted;       /* a HELLO was posted
                                  this life */
/* The peer seats' ledger, mapped best-effort at start.
 * The resource worker announces this kernel's own
 * replacement there (svc_state REBOOTING) before it
 * loads the next kernel, and the REHELLO path below has
 * to respect that announcement.  A seat whose channel
 * device has no ledger page leaves this null and the
 * check inert. */
static volatile struct tinycsvc_ledger *ledger_map;
static int rehello_deferred;   /* an ask arrived while a
                                  kernel self-restart was
                                  announced; it is answered
                                  when the announcement
                                  clears */

static int reboot_announced(void)
{
    return ledger_map
        && ledger_map->magic == TINYCSVC_LEDGER_MAGIC
        && ledger_map->svc_state
               == TINYCSVC_PEER_SVC_REBOOTING;
}
static int post_hello(void)
{
    struct tinycsvc_desc hello;

    if (hello_posted && hdr->cmp_tail <= hello_index)
        return 0;
    svc_memset(&hello, 0, sizeof hello);
    hello.op = TINYCSVC_OP_HELLO;
    hello.token = 0;
    hello.handle = hdr->session;
    hello.aux = caps;
    hello_index = hdr->cmp_head;
    hello_posted = 1;
    post_completion(&hello);
    ring_bell();
    return 1;
}

/* ---------------------------------------------------------- */
/* The SEV relay                                               */
/* ---------------------------------------------------------- */

/* The SEV intents are the SEV image component's (sevcd), not
 * this daemon's: the daemon is the ring's only consumer, so
 * it forwards each one to the component over the relay
 * socket and returns the component's answer as the
 * completion.  The forwarding is mechanical - the daemon
 * holds no image state, interprets no field beyond the op,
 * and caches nothing but the connection itself, which it
 * drops and reopens whenever a relay fails (the component
 * restarts under init like this daemon does, and a fresh
 * connection is how a new component life is met).  Page bytes
 * never pass through here: the component writes fetch
 * batches into the shared data area itself. */
static int sev_sock = -1;

struct sev_sockaddr_un {
    uint16_t sun_family;
    char     sun_path[108];
};

static int sev_relay(struct tinycsvc_desc *out,
                     const struct tinycsvc_desc *d)
{
    struct sev_relay_req req;
    struct sev_relay_rsp rsp;
    unsigned got, put;

    if (sev_sock < 0) {
        struct sev_sockaddr_un addr;
        long s = sc3(SYS_socket, 1 /* AF_UNIX */,
                     1 /* SOCK_STREAM */, 0);
        if (s < 0)
            return -SVC_EIO;
        svc_memset(&addr, 0, sizeof addr);
        addr.sun_family = 1;
        svc_memcpy(addr.sun_path, SEV_RELAY_PATH,
                   svc_strlen(SEV_RELAY_PATH) + 1);
        if (sc3(SYS_connect, s, &addr, sizeof addr) < 0) {
            sc1(SYS_close, s);
            return -SVC_EIO;
        }
        sev_sock = (int)s;
    }
    svc_memset(&req, 0, sizeof req);
    req.op = d->op;
    req.handle = d->handle;
    req.aux = d->aux;
    svc_memcpy(req.path, d->path, 80);
    put = 0;
    while (put < sizeof req) {
        long rc = sc3(SYS_write, sev_sock,
                      (const uint8_t *)&req + put,
                      sizeof req - put);
        if (rc <= 0)
            goto fail;
        put += (unsigned)rc;
    }
    got = 0;
    while (got < sizeof rsp) {
        long rc = sc3(SYS_read, sev_sock,
                      (uint8_t *)&rsp + got, sizeof rsp - got);
        if (rc <= 0)
            goto fail;
        got += (unsigned)rc;
    }
    out->status = rsp.status;
    out->handle = rsp.handle;
    out->length = rsp.length;
    out->aux = rsp.aux;
    out->flags = rsp.flags;
    return 0;
fail:
    sc1(SYS_close, sev_sock);
    sev_sock = -1;
    return -SVC_EIO;
}

/* ---------------------------------------------------------- */

/* The CCA relay                                               */
/* ---------------------------------------------------------- */

/* The CCA intents are the CCA image component's (ccacd), not
 * this daemon's: the forwarding is the SEV relay's twin -
 * mechanical, field-for-field, the connection the only thing
 * cached, dropped and reopened whenever a relay fails.  Bulk
 * bytes never pass through here either: the component writes
 * fetch batches into the shared data area itself. */
static int cca_sock = -1;

struct cca_sockaddr_un {
    uint16_t sun_family;
    char     sun_path[108];
};

static int cca_relay(struct tinycsvc_desc *out,
                     const struct tinycsvc_desc *d)
{
    struct cca_relay_req req;
    struct cca_relay_rsp rsp;
    unsigned got, put;

    if (cca_sock < 0) {
        struct cca_sockaddr_un addr;
        long s = sc3(SYS_socket, 1 /* AF_UNIX */,
                     1 /* SOCK_STREAM */, 0);
        if (s < 0)
            return -SVC_EIO;
        svc_memset(&addr, 0, sizeof addr);
        addr.sun_family = 1;
        svc_memcpy(addr.sun_path, CCA_RELAY_PATH,
                   svc_strlen(CCA_RELAY_PATH) + 1);
        if (sc3(SYS_connect, s, &addr, sizeof addr) < 0) {
            sc1(SYS_close, s);
            return -SVC_EIO;
        }
        cca_sock = (int)s;
    }
    svc_memset(&req, 0, sizeof req);
    req.op = d->op;
    req.handle = d->handle;
    req.aux = d->aux;
    svc_memcpy(req.path, d->path, 80);
    put = 0;
    while (put < sizeof req) {
        long rc = sc3(SYS_write, cca_sock,
                      (const uint8_t *)&req + put,
                      sizeof req - put);
        if (rc <= 0)
            goto fail;
        put += (unsigned)rc;
    }
    got = 0;
    while (got < sizeof rsp) {
        long rc = sc3(SYS_read, cca_sock,
                      (uint8_t *)&rsp + got, sizeof rsp - got);
        if (rc <= 0)
            goto fail;
        got += (unsigned)rc;
    }
    out->status = rsp.status;
    out->handle = rsp.handle;
    out->length = rsp.length;
    out->aux = rsp.aux;
    out->flags = rsp.flags;
    return 0;
fail:
    sc1(SYS_close, cca_sock);
    cca_sock = -1;
    return -SVC_EIO;
}

/* ---------------------------------------------------------- */

/* The TDX relay                                               */
/* ---------------------------------------------------------- */

/* The TDX intents are the TDX image component's (tdxcd), not
 * this daemon's: the forwarding is the SEV relay's twin -
 * mechanical, field-for-field, the connection the only thing
 * cached, dropped and reopened whenever a relay fails.  Bulk
 * bytes never pass through here either: the component writes
 * the params page, fetch batches and quotes into the shared
 * data area itself, and reads TD reports from it. */
static int tdx_sock = -1;

struct tdx_sockaddr_un {
    uint16_t sun_family;
    char     sun_path[108];
};

static int tdx_relay(struct tinycsvc_desc *out,
                     const struct tinycsvc_desc *d)
{
    struct tdx_relay_req req;
    struct tdx_relay_rsp rsp;
    unsigned got, put;

    if (tdx_sock < 0) {
        struct tdx_sockaddr_un addr;
        long s = sc3(SYS_socket, 1 /* AF_UNIX */,
                     1 /* SOCK_STREAM */, 0);
        if (s < 0)
            return -SVC_EIO;
        svc_memset(&addr, 0, sizeof addr);
        addr.sun_family = 1;
        svc_memcpy(addr.sun_path, TDX_RELAY_PATH,
                   svc_strlen(TDX_RELAY_PATH) + 1);
        if (sc3(SYS_connect, s, &addr, sizeof addr) < 0) {
            sc1(SYS_close, s);
            return -SVC_EIO;
        }
        tdx_sock = (int)s;
    }
    svc_memset(&req, 0, sizeof req);
    req.op = d->op;
    req.handle = d->handle;
    req.aux = d->aux;
    svc_memcpy(req.path, d->path, 80);
    put = 0;
    while (put < sizeof req) {
        long rc = sc3(SYS_write, tdx_sock,
                      (const uint8_t *)&req + put,
                      sizeof req - put);
        if (rc <= 0)
            goto fail;
        put += (unsigned)rc;
    }
    got = 0;
    while (got < sizeof rsp) {
        long rc = sc3(SYS_read, tdx_sock,
                      (uint8_t *)&rsp + got, sizeof rsp - got);
        if (rc <= 0)
            goto fail;
        got += (unsigned)rc;
    }
    out->status = rsp.status;
    out->handle = rsp.handle;
    out->length = rsp.length;
    out->aux = rsp.aux;
    out->flags = rsp.flags;
    return 0;
fail:
    sc1(SYS_close, tdx_sock);
    tdx_sock = -1;
    return -SVC_EIO;
}

/* ---------------------------------------------------------- */

/* The CoVE relay                                              */
/* ---------------------------------------------------------- */

/* The CoVE intents are the CoVE image component's (coved),
 * not this daemon's: the forwarding is the SEV relay's twin -
 * mechanical, field-for-field, the connection the only thing
 * cached, dropped and reopened whenever a relay fails.  Bulk
 * bytes never pass through here either: the component writes
 * fetch batches into the shared data area itself. */
static int cove_sock = -1;

struct cove_sockaddr_un {
    uint16_t sun_family;
    char     sun_path[108];
};

static int cove_relay(struct tinycsvc_desc *out,
                      const struct tinycsvc_desc *d)
{
    struct cove_relay_req req;
    struct cove_relay_rsp rsp;
    unsigned got, put;

    if (cove_sock < 0) {
        struct cove_sockaddr_un addr;
        long s = sc3(SYS_socket, 1 /* AF_UNIX */,
                     1 /* SOCK_STREAM */, 0);
        if (s < 0)
            return -SVC_EIO;
        svc_memset(&addr, 0, sizeof addr);
        addr.sun_family = 1;
        svc_memcpy(addr.sun_path, COVE_RELAY_PATH,
                   svc_strlen(COVE_RELAY_PATH) + 1);
        if (sc3(SYS_connect, s, &addr, sizeof addr) < 0) {
            sc1(SYS_close, s);
            return -SVC_EIO;
        }
        cove_sock = (int)s;
    }
    svc_memset(&req, 0, sizeof req);
    req.op = d->op;
    req.handle = d->handle;
    req.aux = d->aux;
    svc_memcpy(req.path, d->path, 80);
    put = 0;
    while (put < sizeof req) {
        long rc = sc3(SYS_write, cove_sock,
                      (const uint8_t *)&req + put,
                      sizeof req - put);
        if (rc <= 0)
            goto fail;
        put += (unsigned)rc;
    }
    got = 0;
    while (got < sizeof rsp) {
        long rc = sc3(SYS_read, cove_sock,
                      (uint8_t *)&rsp + got, sizeof rsp - got);
        if (rc <= 0)
            goto fail;
        got += (unsigned)rc;
    }
    out->status = rsp.status;
    out->handle = rsp.handle;
    out->length = rsp.length;
    out->aux = rsp.aux;
    out->flags = rsp.flags;
    return 0;
fail:
    sc1(SYS_close, cove_sock);
    cove_sock = -1;
    return -SVC_EIO;
}

/* ---------------------------------------------------------- */

/* Network configuration (the CONFIG intent)                   */
/* ---------------------------------------------------------- */

struct ifreq_addr {
    char name[16];
    uint16_t family;
    uint16_t port;
    uint32_t addr;
    uint8_t pad[8];
    uint8_t rest[8];
};

#define SIOCSIFFLAGS 0x8914
#define SIOCSIFADDR  0x8916
#define SIOCSIFNETMASK 0x891c
#define SIOCADDRT    0x890B
#define IFF_UP       0x1
#define IFF_RUNNING  0x40

static void name_copy(char *dst, const char *src)
{
    int i = 0;
    while (src[i] && i < 15) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}

/* find the service NIC: the first /sys/class/net entry that
 * is not the loopback */
static char nic_name[16];
static int find_nic(void)
{
    char buf[2048];
    long fd, n;
    sc5(SYS_mount, "sysfs", "/sys", "sysfs", 0, "");
    fd = sc3(SYS_openat, AT_FDCWD, "/sys/class/net", O_RDONLY | O_DIRECTORY);
    if (fd < 0) {
        name_copy(nic_name, "eth0");
        return 0;
    }
    n = sc3(SYS_getdents64, fd, buf, sizeof buf);
    sc1(SYS_close, fd);
    if (n > 0) {
        long off = 0;
        while (off < n) {
            /* linux_dirent64: ino 8, off 8, reclen 2, type 1 */
            uint16_t reclen = *(uint16_t *)(buf + off + 16);
            const char *name = buf + off + 19;
            if (!svc_streq(name, ".") && !svc_streq(name, "..")
                && !svc_streq(name, "lo")) {
                name_copy(nic_name, name);
                return 0;
            }
            off += reclen;
        }
    }
    name_copy(nic_name, "eth0");
    return 0;
}

static int apply_net_config(void)
{
    int fd;
    struct ifreq_addr rq;
    /* struct rtentry, laid out explicitly (96 bytes) */
    uint8_t rt[96];
    long rc;
    const char *step = "socket";

    find_nic();
    fd = (int)sc3(SYS_socket, 2 /* AF_INET */, 2 /* DGRAM */, 0);
    if (fd < 0) {
        rc = fd;
        goto fail_nofd;
    }

    step = "SIOCSIFADDR";
    svc_memset(&rq, 0, sizeof rq);
    name_copy(rq.name, nic_name);
    rq.family = 2;
    rq.addr = netcfg.ip;
    rc = sc3(SYS_ioctl, fd, SIOCSIFADDR, &rq);
    if (rc < 0)
        goto fail;
    step = "SIOCSIFNETMASK";
    svc_memset(&rq, 0, sizeof rq);
    name_copy(rq.name, nic_name);
    rq.family = 2;
    rq.addr = netcfg.netmask;
    rc = sc3(SYS_ioctl, fd, SIOCSIFNETMASK, &rq);
    if (rc < 0)
        goto fail;
    /* flags: a short at name+16 */
    step = "SIOCSIFFLAGS";
    svc_memset(&rq, 0, sizeof rq);
    name_copy(rq.name, nic_name);
    *(uint16_t *)((uint8_t *)&rq + 16) = IFF_UP | IFF_RUNNING;
    rc = sc3(SYS_ioctl, fd, SIOCSIFFLAGS, &rq);
    if (rc < 0)
        goto fail;
    /* default route via the gateway */
    step = "SIOCADDRT";
    svc_memset(rt, 0, sizeof rt);
    *(uint16_t *)(rt + 8) = 2;                 /* rt_dst family */
    *(uint32_t *)(rt + 12) = 0;                /* rt_dst 0.0.0.0 */
    *(uint16_t *)(rt + 24) = 2;                /* rt_gateway family */
    *(uint32_t *)(rt + 28) = netcfg.gateway;
    *(uint16_t *)(rt + 40) = 2;                /* rt_genmask family */
    *(uint32_t *)(rt + 44) = 0;
    *(uint16_t *)(rt + 56) = 0x1 | 0x2;        /* RTF_UP|RTF_GATEWAY */
    rc = sc3(SYS_ioctl, fd, SIOCADDRT, rt);
    if (rc < 0 && rc != -SVC_EEXIST)
        goto fail;
    sc1(SYS_close, fd);
    note("[svcd] network configured on ");
    svc_puts(1, nic_name);
    note("\n");
    note("[svcd] net");
    note_ip(" ip=", netcfg.ip);
    note_ip(" mask=", netcfg.netmask);
    note_ip(" gw=", netcfg.gateway);
    note("\n");
    return 0;
fail:
    sc1(SYS_close, fd);
fail_nofd:
    note("[svcd] network configuration failed: ");
    note(step);
    note_dec(" errno=", (uint64_t)(rc < 0 ? -rc : rc));
    note("\n");
    return -SVC_EIO;
}

/* ---------------------------------------------------------- */
/* DNS (over the service's own network)                        */
/* ---------------------------------------------------------- */

static int dns_resolve(const char *name, uint32_t *out_be)
{
    uint8_t pkt[512];
    uint8_t resp[1024];
    unsigned nlen = svc_strlen(name);
    unsigned pos = 12, i;
    int fd;
    long rc;
    struct {
        uint16_t family, port;
        uint32_t addr;
        uint8_t zero[8];
    } sa;
    struct svc_pollfd pfd;
    struct svc_timespec ts;

    if (nlen == 0 || nlen > 200)
        return -SVC_EINVAL;
    svc_memset(pkt, 0, sizeof pkt);
    pkt[0] = 0x54; pkt[1] = 0x32;              /* id */
    pkt[2] = 0x01;                             /* RD */
    pkt[5] = 0x01;                             /* QDCOUNT 1 */
    /* qname: dot-separated labels */
    {
        unsigned start = 0;
        for (i = 0; i <= nlen; i++) {
            if (name[i] == '.' || name[i] == 0) {
                unsigned lab = i - start;
                if (lab == 0 || lab > 63 || pos + lab + 1 > 480)
                    return -SVC_EINVAL;
                pkt[pos++] = (uint8_t)lab;
                svc_memcpy(pkt + pos, name + start, lab);
                pos += lab;
                start = i + 1;
            }
        }
    }
    pkt[pos++] = 0;
    pkt[pos++] = 0; pkt[pos++] = 1;            /* A */
    pkt[pos++] = 0; pkt[pos++] = 1;            /* IN */

    fd = (int)sc3(SYS_socket, 2, 2, 0);
    if (fd < 0)
        return -SVC_EIO;
    svc_memset(&sa, 0, sizeof sa);
    sa.family = 2;
    sa.port = netcfg.dns_port;                 /* already network order */
    sa.addr = netcfg.dns_ip;
    rc = sc6(SYS_sendto, fd, pkt, pos, 0, &sa, 16);
    if (rc < 0) {
        sc1(SYS_close, fd);
        return -SVC_EIO;
    }
    pfd.fd = fd;
    pfd.events = SVC_POLLIN;
    pfd.revents = 0;
    ts.tv_sec = 3;
    ts.tv_nsec = 0;
    rc = sc5(SYS_ppoll, &pfd, 1, &ts, 0, 0);
    if (rc <= 0) {
        sc1(SYS_close, fd);
        return -SVC_EIO;
    }
    rc = sc6(SYS_recvfrom, fd, resp, sizeof resp, 0, 0, 0);
    sc1(SYS_close, fd);
    if (rc < 30)
        return -SVC_EIO;
    if (resp[0] != pkt[0] || resp[1] != pkt[1])
        return -SVC_EIO;
    {
        unsigned an = ((unsigned)resp[6] << 8) | resp[7];
        unsigned qd = ((unsigned)resp[4] << 8) | resp[5];
        unsigned p = 12;
        unsigned qi;
        if (an == 0)
            return -SVC_EIO;
        for (qi = 0; qi < qd; qi++) {
            while (p < (unsigned)rc && resp[p]) {
                if ((resp[p] & 0xC0) == 0xC0) {
                    p += 2;
                    goto question_done;
                }
                p += 1 + resp[p];
            }
            p += 1;
        question_done:
            p += 4;
        }
        while (an-- > 0) {
            unsigned type, rdlen;
            if (p + 12 > (unsigned)rc)
                return -SVC_EIO;
            if ((resp[p] & 0xC0) == 0xC0)
                p += 2;
            else {
                while (p < (unsigned)rc && resp[p])
                    p += 1 + resp[p];
                p += 1;
            }
            if (p + 10 > (unsigned)rc)
                return -SVC_EIO;
            type = ((unsigned)resp[p] << 8) | resp[p + 1];
            rdlen = ((unsigned)resp[p + 8] << 8) | resp[p + 9];
            p += 10;
            if (type == 1 && rdlen == 4
                && p + 4 <= (unsigned)rc) {
                svc_memcpy(out_be, resp + p, 4);
                return 0;
            }
            p += rdlen;
        }
    }
    return -SVC_EIO;
}

/* ---------------------------------------------------------- */
/* Snapshot management (the take, and the resume it implies)   */
/* ---------------------------------------------------------- */

/* The daemon takes snapshots of its own service Linux with
 * the kernel's hibernation machinery (tinycsvc-snap.h has
 * the shared half: the reserved area, the header, the
 * device).  The take freezes the machine's user processes,
 * asks the kernel for the image, streams it into the
 * reserved area and writes the header last - a header only
 * ever stands over a complete image.  The daemon then
 * carries on running: the snapshot is a point the service
 * can be returned to, not an event in its current life.
 * What the service did after the take stays in its current
 * life only; a restore returns its memory to the take's
 * moment, and the files on its disks are untouched either
 * way (they were never part of the image).
 *
 * The resume is the same code path seen from the other
 * side: when the first boot stage restores the image,
 * this process continues inside the CREATE_IMAGE call
 * below.  The session that asked for the snapshot is
 * dead by then - its completion is never posted.  The
 * daemon instead drops every handle (the flat side's
 * handles died with its session), starts a fresh
 * session and posts a new HELLO; the configuration that
 * follows carries the identity, network and entropy in
 * force at the restore, which is why a snapshot needs to
 * hold none of them. */

static volatile struct tinycsvc_ledger *snap_led;
static int snap_no_post;   /* the running intent's answer
                            * must not be posted (the
                            * resume path) */

static void snap_led_lock(void)
{
    while (__atomic_exchange_n((uint32_t *)&snap_led->lock, 1,
                                __ATOMIC_ACQ_REL))
        ;
}
static void snap_led_unlock(void)
{
    __atomic_store_n((uint32_t *)&snap_led->lock, 0,
                     __ATOMIC_RELEASE);
}

/* A full kernel's daemon starting closes any first-stage
 * decision wait: the wait is over on the full-boot path
 * (this daemon is its outcome) and after a restore alike
 * (this daemon's new HELLO is the outcome there).  Best
 * effort: a seat whose channel has no ledger mapping has
 * no section to clear. */
static void snap_clear_wait(void)
{
    if (!snap_led) {
        long m = sc6(SYS_mmap, 0, 4096, 0x1 | 0x2 /* RW */,
                     0x1 /* MAP_SHARED */, chan_fd,
                     TINYCSVC_PEER_MMAP_LEDGER_PGOFF << 12);
        if (m < 0 && m > -4096) {
            snap_led = (volatile struct tinycsvc_ledger *)-1;
            return;
        }
        snap_led = (volatile struct tinycsvc_ledger *)m;
    }
    if (snap_led == (volatile struct tinycsvc_ledger *)-1)
        return;
    snap_led_lock();
    snap_led->snap_state = TINYCSVC_SNAP_ST_NONE;
    snap_led->snap_decision = TINYCSVC_SNAP_DEC_NONE;
    snap_led->snap_decision_seq = 0;
    snap_led->snap_result = 0;
    snap_led_unlock();
}

static void snap_resume_rehello(void)
{
    struct tinycsvc_desc hello;
    struct svc_timespec ts;
    int i;

    for (i = 0; i < MAX_HANDLES; i++) {
        if (handles[i].used) {
            sc1(SYS_close, handles[i].fd);
            handles[i].used = 0;
        }
    }
    snap_clear_wait();
    hdr->daemon_boots = hdr->daemon_boots + 1;
    ts.tv_sec = 0;
    ts.tv_nsec = 0;
    sc2(SYS_clock_gettime, 1 /* MONOTONIC */, &ts);
    hdr->session = ((uint64_t)ts.tv_sec * 1000000000ull
                    + (uint64_t)ts.tv_nsec)
                   ^ ((uint64_t)sc0(SYS_getpid) << 40)
                   ^ (hdr->daemon_boots << 56);
    svc_memset(&hello, 0, sizeof hello);
    hello.op = TINYCSVC_OP_HELLO;
    hello.token = 0;
    hello.handle = hdr->session;
    hello.aux = caps;
    post_completion(&hello);
    ring_bell();
    note("[svcd] resumed from a snapshot: new session, "
         "handles dropped, awaiting configuration\n");
}

static uint8_t snap_buf[65536];

/* Whether the CREATE_IMAGE call in snap_take returned
 * into a restored continuation rather than into the
 * creating daemon.  The kernel's own signal for this -
 * the in_suspend value CREATE_IMAGE writes back - reads
 * 1 on BOTH sides on arm64 (measured on the 6.6.58
 * service kernel: the creating daemon saw in_susp=1 with
 * a readable 31,956,992-byte image behind it), because
 * the architecture's suspend path returns the creator
 * through the same resume point the restore uses.  The
 * ledger's decision section is the sound witness: it
 * lives outside the image, this daemon cleared it when
 * it started, and the only way it can stand at WAITING
 * with a RESTORE decision recorded when CREATE_IMAGE
 * returns is that a first stage published the wait after
 * this daemon's life was frozen into the snapshot and
 * then acted on the decision - which is the restore
 * itself.  In the creating daemon the section stands
 * cleared: no first stage exists while the service is
 * up. */
static int snap_restored(void)
{
    int r = 0;
    if (!snap_led
        || snap_led == (volatile struct tinycsvc_ledger *)-1)
        return 0;
    snap_led_lock();
    if (snap_led->snap_state == TINYCSVC_SNAP_ST_WAITING
        && snap_led->snap_decision == TINYCSVC_SNAP_DEC_RESTORE)
        r = 1;
    snap_led_unlock();
    return r;
}

/* the SNAPSHOT intent's work; returns the completion's
 * status and sets out->length on success.  On the resume
 * path it sets snap_no_post instead - there is no live
 * caller to answer. */
static int64_t snap_take(struct tinycsvc_desc *out)
{
    uint8_t id[TINYCSVC_SNAP_ID_SIZE];
    struct tinycsvc_snap_hdr sh;
    long sfd, rc;
    int in_susp = 0;
    int64_t total = 0;
    uint64_t written = 0;
    struct tinycsha384 hash;

    if (snap_read_image_id(id) != 0) {
        note("[svcd] snapshot refused: this service image "
             "carries no snapshot identity\n");
        return TINYCSVC_SNAP_E_NOID;
    }
    if (snap_resv_open() != 0) {
        note("[svcd] snapshot refused: no reserved area "
             "(no swap-typed partition on the service's "
             "disks)\n");
        return TINYCSVC_SNAP_E_NORESV;
    }
    sfd = sc3(SYS_openat, AT_FDCWD, "/dev/snapshot",
              0 /* O_RDONLY */);
    if (sfd < 0) {
        note("[svcd] snapshot refused: the snapshot device "
             "is absent (the service kernel has no "
             "hibernation machinery)\n");
        return TINYCSVC_SNAP_E_NOHIB;
    }
    rc = sc3(SYS_ioctl, sfd, SNAPSHOT_FREEZE, 0);
    if (rc < 0) {
        note("[svcd] snapshot: freeze refused\n");
        sc1(SYS_close, sfd);
        return TINYCSVC_SNAP_E_IO;
    }
    rc = sc3(SYS_ioctl, sfd, SNAPSHOT_CREATE_IMAGE, &in_susp);
    if (rc < 0) {
        note("[svcd] snapshot: image creation refused\n");
        sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
        sc1(SYS_close, sfd);
        return TINYCSVC_SNAP_E_IO;
    }
    if (snap_restored()) {
        /* this process is the snapshot's continuation:
         * the first stage restored the image around it
         * (see snap_restored for how that is known).  Free
         * the machinery's state, thaw, and re-hello. */
        sc3(SYS_ioctl, sfd, SNAPSHOT_FREE, 0);
        sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
        sc1(SYS_close, sfd);
        snap_resume_rehello();
        snap_no_post = 1;
        return 0;
    }
    rc = sc3(SYS_ioctl, sfd, SNAPSHOT_GET_IMAGE_SIZE, &total);
    if (rc < 0 || total <= 0
        || (uint64_t)total + TINYCSVC_SNAP_HDR_SIZE
               > snap_resv_bytes) {
        note("[svcd] snapshot: the image does not fit the "
             "reserved area\n");
        note_hex("[svcd] snapshot: image bytes=", (uint64_t)total);
        note_hex("[svcd] snapshot: reserved bytes=",
                 snap_resv_bytes);
        sc3(SYS_ioctl, sfd, SNAPSHOT_FREE, 0);
        sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
        sc1(SYS_close, sfd);
        return TINYCSVC_SNAP_E_IO;
    }
    tinycsha384_init(&hash);
    while (written < (uint64_t)total) {
        uint64_t want = (uint64_t)total - written;
        long n;
        if (want > sizeof snap_buf)
            want = sizeof snap_buf;
        n = sc3(SYS_read, sfd, snap_buf, want);
        if (n <= 0) {
            note("[svcd] snapshot: the image stream ended "
                 "early\n");
            sc3(SYS_ioctl, sfd, SNAPSHOT_FREE, 0);
            sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
            sc1(SYS_close, sfd);
            return TINYCSVC_SNAP_E_IO;
        }
        tinycsha384_update(&hash, snap_buf, (unsigned long)n);
        if (snap_write_at(snap_resv_fd, snap_buf,
                          (unsigned long)n,
                          snap_resv_off + TINYCSVC_SNAP_HDR_SIZE
                              + written) != 0) {
            note("[svcd] snapshot: writing the reserved "
                 "area failed\n");
            sc3(SYS_ioctl, sfd, SNAPSHOT_FREE, 0);
            sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
            sc1(SYS_close, sfd);
            return TINYCSVC_SNAP_E_IO;
        }
        written += (uint64_t)n;
    }
    sc3(SYS_ioctl, sfd, SNAPSHOT_FREE, 0);
    sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
    sc1(SYS_close, sfd);

    /* the header goes down last, over the complete image */
    svc_memset(&sh, 0, sizeof sh);
    sh.magic = TINYCSVC_SNAP_MAGIC;
    sh.version = TINYCSVC_SNAP_VERSION;
    {
        struct svc_timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 0;
        sc2(SYS_clock_gettime, 0 /* CLOCK_REALTIME */, &ts);
        sh.time = (uint64_t)ts.tv_sec;
    }
    sh.image_len = written;
    svc_memcpy(sh.image_id, id, TINYCSVC_SNAP_ID_SIZE);
    tinycsha384_final(&hash, sh.image_hash);
    snap_hdr_seal(&sh);
    if (snap_write_at(snap_resv_fd, &sh, TINYCSVC_SNAP_HDR_SIZE,
                      snap_resv_off) != 0
        || sc1(SYS_fdatasync, snap_resv_fd) < 0) {
        note("[svcd] snapshot: writing the header failed\n");
        return TINYCSVC_SNAP_E_IO;
    }
    {
        struct tinycsvc_snap_info info;
        svc_memset(&info, 0, sizeof info);
        info.present = 1;
        info.header_ok = 1;
        info.time = sh.time;
        info.size = sh.image_len;
        svc_memcpy(info.image_id, id, TINYCSVC_SNAP_ID_SIZE);
        svc_memcpy((void *)data_area, &info, sizeof info);
        out->length = sizeof info;
    }
    note("[svcd] snapshot taken and recorded\n");
    note_hex("[svcd] snapshot bytes=", written);
    return 0;
}

/* ---------------------------------------------------------- */
/* Intent execution                                            */
/* ---------------------------------------------------------- */

static void exec_intent(struct tinycsvc_desc *d)
{
    struct tinycsvc_desc out;
    int answered = 0;   /* the case posted its own
                           completion (REHELLO's HELLO) */
    svc_memcpy(&out, d, sizeof out);
    out.status = 0;
    out.length = 0;
    out.aux = 0;

    switch (d->op) {
    case TINYCSVC_OP_PING:
        break;
    case TINYCSVC_OP_KILL:
        shutdown_filesystems();
        sc1(SYS_exit_group, 42);
        break;
    case TINYCSVC_OP_REHELLO:
        /* The framework detached and came back for the
         * session this life is still serving: the answer
         * is the HELLO itself, re-posted by post_hello -
         * or, when the boot HELLO is still unconsumed,
         * no answer beyond this request's own completion
         * below (post_hello's rule), so the ring never
         * holds two HELLOs of one life. */
        if (reboot_announced()) {
            /* Not this case, though: the worker has
             * announced this kernel's own replacement and
             * is loading the next kernel, so this life is
             * not still serving - it is on its way out.
             * Re-posting its HELLO here would tell the
             * framework the service is back before the
             * restart has happened: the framework cannot
             * tell this life's re-post from the new
             * kernel's first HELLO, and the program
             * watching the state sequence would be shown
             * a return that never occurred (measured on
             * the x86_64 peer seat: the re-post landed,
             * the program completed and powered the
             * machine off while the worker was still
             * loading, and no second boot ever ran).
             * Defer the re-post until the announcement
             * clears, which it does only when the restart
             * could not be performed and the worker is
             * serving again.  A performed restart
             * replaces this kernel and this daemon with
             * it, and the new life posts its own HELLO
             * at its start. */
            rehello_deferred = 1;
            break;
        }
        if (post_hello()) {
            note("[svcd] hello re-posted\n");
            answered = 1;
        }
        break;
    case TINYCSVC_OP_CONFIG: {
        struct tinycsvc_net_config cfg;
        svc_memcpy(&cfg, (const void *)data_area, sizeof cfg);
        netcfg = cfg;
        have_netcfg = 1;
        if (apply_net_config() == 0)
            caps |= TINYCSVC_CAP_NET;
        /* the entropy the program offered rides the same
         * configuration: mix it into the kernel's pool.
         * After a snapshot restore this is what reseeds a
         * pool the snapshot carried, exactly as it seeds a
         * fresh boot's. */
        if (cfg.entropy_len
            && cfg.entropy_len <= TINYCSVC_CONFIG_ENTROPY_MAX) {
            long efd = sc3(SYS_openat, AT_FDCWD, "/dev/urandom",
                           1 /* O_WRONLY */);
            if (efd >= 0) {
                sc3(SYS_write, efd, cfg.entropy, cfg.entropy_len);
                sc1(SYS_close, efd);
                note("[svcd] entropy mixed into the kernel pool\n");
            }
        }
        out.aux = caps;
        break;
    }
    case TINYCSVC_OP_OPEN: {
        long fd;
        struct svc_stat st;
        if (resolve_path(d->path)) {
            /* the kill trigger: die without answering */
            shutdown_filesystems();
            sc1(SYS_exit_group, 42);
        }
        fd = sc4(SYS_openat, AT_FDCWD, resolved,
                 (long)d->flags, 0666);
        if (fd < 0) {
            out.status = fd;
            break;
        }
        if (sc2(SYS_fstat, fd, &st) < 0) {
            out.status = -SVC_EIO;
            sc1(SYS_close, fd);
            break;
        }
        {
            int h = handle_new((int)fd, 0);
            if (h < 0) {
                out.status = h;
                sc1(SYS_close, fd);
                break;
            }
            out.handle = (uint64_t)h;
        }
        fill_stat(&out.stat, &st);
        out.aux = (uint64_t)st.st_size;
        break;
    }
    case TINYCSVC_OP_READ: {
        struct handle *h = handle_get(d->handle);
        long rc;
        if (!h) {
            out.status = -SVC_EBADF;
            break;
        }
        if (d->length > TINYCSVC_DATA_SIZE) {
            out.status = -SVC_EINVAL;
            break;
        }
        rc = sc4(SYS_pread64, h->fd, data_area, d->length,
                 d->offset);
        if (rc < 0) {
            out.status = rc;
            break;
        }
        out.length = (uint64_t)rc;
        break;
    }
    case TINYCSVC_OP_WRITE: {
        struct handle *h = handle_get(d->handle);
        long rc;
        if (!h) {
            out.status = -SVC_EBADF;
            break;
        }
        if (d->length > TINYCSVC_DATA_SIZE) {
            out.status = -SVC_EINVAL;
            break;
        }
        rc = sc4(SYS_pwrite64, h->fd, data_area, d->length,
                 d->offset);
        if (rc < 0) {
            out.status = rc;
            break;
        }
        /* a completed WRITE means the bytes are on the
         * disk this service was given: the daemon's host
         * may retire the guest at any moment, and page
         * cache alone would take accepted writes with
         * it */
        {
            long src = sc1(SYS_fdatasync, h->fd);
            if (src < 0) {
                out.status = src;
                break;
            }
        }

        out.length = (uint64_t)rc;
        break;
    }
    case TINYCSVC_OP_STAT_PATH: {
        struct svc_stat st;
        long rc;
        if (resolve_path(d->path)) {
            out.status = -SVC_ENOENT;
            break;
        }
        rc = sc4(SYS_newfstatat, AT_FDCWD, resolved, &st, 0);
        if (rc < 0) {
            out.status = rc;
            break;
        }
        fill_stat(&out.stat, &st);
        out.aux = (uint64_t)st.st_size;
        break;
    }
    case TINYCSVC_OP_STAT_HANDLE: {
        struct handle *h = handle_get(d->handle);
        struct svc_stat st;
        if (!h) {
            out.status = -SVC_EBADF;
            break;
        }
        if (sc2(SYS_fstat, h->fd, &st) < 0) {
            out.status = -SVC_EIO;
            break;
        }
        fill_stat(&out.stat, &st);
        out.aux = (uint64_t)st.st_size;
        break;
    }
    case TINYCSVC_OP_LIST: {
        long fd, n;
        uint32_t count = 0;
        static uint8_t dentbuf[16384];
        if (resolve_path(d->path)) {
            out.status = -SVC_ENOENT;
            break;
        }
        fd = sc3(SYS_openat, AT_FDCWD, resolved,
                 O_RDONLY | O_DIRECTORY);
        if (fd < 0) {
            out.status = fd;
            break;
        }
        for (;;) {
            long off = 0;
            n = sc3(SYS_getdents64, fd, dentbuf, sizeof dentbuf);
            if (n < 0) {
                out.status = n;
                break;
            }
            if (n == 0)
                break;
            while (off < n) {
                uint64_t reclen =
                    *(uint16_t *)(dentbuf + off + 16);
                uint8_t type = dentbuf[off + 18];
                const char *name =
                    (const char *)(dentbuf + off + 19);
                if (!svc_streq(name, ".")
                    && !svc_streq(name, "..")) {
                    struct tinycsvc_dirent *rec =
                        (struct tinycsvc_dirent *)
                        (data_area + (uint64_t)count
                                     * TINYCSVC_DIRENT_SIZE);
                    unsigned ln = svc_strlen(name);
                    if (count >= TINYCSVC_DATA_SIZE
                                     / TINYCSVC_DIRENT_SIZE)
                        break;
                    rec->type = type;
                    rec->name_len = ln;
                    svc_memset(rec->name, 0, sizeof rec->name);
                    if (ln > 55)
                        ln = 55;
                    svc_memcpy(rec->name, name, ln);
                    count++;
                }
                off += (long)reclen;
            }
            if (out.status)
                break;
        }
        sc1(SYS_close, fd);
        out.aux = count;
        break;
    }
    case TINYCSVC_OP_CLOSE: {
        struct handle *h = handle_get(d->handle);
        if (!h) {
            out.status = -SVC_EBADF;
            break;
        }
        sc1(SYS_close, h->fd);
        h->used = 0;
        break;
    }
    case TINYCSVC_OP_SOCK_OPEN: {
        long fd = sc3(SYS_socket, 2,
                      d->aux == TINYCSVC_SOCK_UDP ? 2 : 1, 0);
        int h;
        if (fd < 0) {
            note("[svcd] sock_open failed");
            note_dec(" errno=", (uint64_t)(fd < 0 ? -fd : fd));
            note("\n");
            out.status = fd;
            break;
        }
        h = handle_new((int)fd, 1);
        if (h < 0) {
            out.status = h;
            sc1(SYS_close, fd);
            break;
        }
        out.handle = (uint64_t)h;
        break;
    }
    case TINYCSVC_OP_SOCK_CONNECT: {
        struct handle *h = handle_get(d->handle);
        struct {
            uint16_t family, port;
            uint32_t addr;
            uint8_t zero[8];
        } sa;
        long rc;
        if (!h) {
            out.status = -SVC_EBADF;
            break;
        }
        svc_memset(&sa, 0, sizeof sa);
        sa.family = 2;
        /* the port arrives in host order */
        sa.port = (uint16_t)(((d->length & 0xFF) << 8)
                             | ((d->length >> 8) & 0xFF));
        sa.addr = (uint32_t)d->aux;
        /* the sock path's two bracketing lines: the first
         * shows the intent reached this handler with its
         * target and the daemon's net state, the second
         * shows what the connect syscall itself returned;
         * together they separate "never arrived", "died
         * at the syscall" and "refused by the stack" */
        note("[svcd] sock_connect");
        note_ip(" ip=", sa.addr);
        note_dec(" port=", d->length);
        note_dec(" netcfg=", (uint64_t)have_netcfg);
        note("\n");
        rc = sc3(SYS_connect, h->fd, &sa, 16);
        if (rc < 0) {
            note("[svcd] sock_connect failed");
            note_dec(" errno=", (uint64_t)(-rc));
            note("\n");
            out.status = rc;
        } else {
            note("[svcd] sock_connect ok\n");
        }
        break;
    }
    case TINYCSVC_OP_SOCK_SEND: {
        struct handle *h = handle_get(d->handle);
        long rc;
        if (!h) {
            out.status = -SVC_EBADF;
            break;
        }
        if (d->length > TINYCSVC_DATA_SIZE) {
            out.status = -SVC_EINVAL;
            break;
        }
        rc = sc6(SYS_sendto, h->fd, data_area, d->length, 0, 0, 0);
        if (rc < 0) {
            out.status = rc;
            break;
        }
        out.length = (uint64_t)rc;
        break;
    }
    case TINYCSVC_OP_SOCK_RECV: {
        struct handle *h = handle_get(d->handle);
        struct svc_pollfd pfd;
        struct svc_timespec ts;

        long rc;
        if (!h) {
            out.status = -SVC_EBADF;
            break;
        }
        if (d->length > TINYCSVC_DATA_SIZE) {
            out.status = -SVC_EINVAL;
            break;
        }
        /* The daemon is a single-threaded request loop: a
         * receive with no bound parks the loop itself, and
         * every later intent waits behind one silent peer
         * (measured: a UDP receive whose answer can never
         * arrive held the daemon forever; the client gave
         * up, fell to RESTARTING, and no new HELLO ever
         * came - the channel was dead for the session's
         * life).  Bound the wait the way the DNS receive in
         * this same daemon is bounded; on expiry the op
         * completes with that path's error shape and the
         * loop serves on. */

        pfd.fd = h->fd;
        pfd.events = SVC_POLLIN;
        pfd.revents = 0;
        ts.tv_sec = 3;
        ts.tv_nsec = 0;
        rc = sc5(SYS_ppoll, &pfd, 1, &ts, 0, 0);
        if (rc <= 0) {
            out.status = -SVC_EIO;
            break;
        }

        rc = sc6(SYS_recvfrom, h->fd, data_area, d->length, 0,
                 0, 0);
        if (rc < 0) {
            out.status = rc;
            break;
        }
        out.length = (uint64_t)rc;
        break;
    }
    case TINYCSVC_OP_SOCK_CLOSE: {
        struct handle *h = handle_get(d->handle);
        if (!h) {
            out.status = -SVC_EBADF;
            break;
        }
        sc1(SYS_close, h->fd);
        h->used = 0;
        break;
    }
    case TINYCSVC_OP_DNS: {
        uint32_t ip = 0;
        int rc;
        if (!have_netcfg) {
            out.status = -SVC_ENOTCONN;
            break;
        }
        rc = dns_resolve(d->path, &ip);
        if (rc < 0) {
            out.status = rc;
            break;
        }
        out.aux = ip;
        break;
    }
    case TINYCSVC_OP_SEV_CREATE:
    case TINYCSVC_OP_SEV_FETCH:
    case TINYCSVC_OP_SEV_CLOSE: {
        int rc = sev_relay(&out, d);
        if (rc)
            out.status = rc;
        break;
    }
    case TINYCSVC_OP_CCA_CREATE:
    case TINYCSVC_OP_CCA_FETCH:
    case TINYCSVC_OP_CCA_CLOSE: {
        int rc = cca_relay(&out, d);
        if (rc)
            out.status = rc;
        break;
    }

    case TINYCSVC_OP_TDX_CREATE:
    case TINYCSVC_OP_TDX_FETCH:
    case TINYCSVC_OP_TDX_QUOTE:
    case TINYCSVC_OP_TDX_CLOSE: {
        int rc = tdx_relay(&out, d);
        if (rc)
            out.status = rc;
        break;
    }
    case TINYCSVC_OP_COVE_CREATE:
    case TINYCSVC_OP_COVE_FETCH:
    case TINYCSVC_OP_COVE_CLOSE: {
        int rc = cove_relay(&out, d);
        if (rc)
            out.status = rc;
        break;
    }

    case TINYCSVC_OP_SNAPSHOT: {
        int64_t rc = snap_take(&out);
        if (rc < 0)
            out.status = rc;
        break;
    }

    default:
        out.status = -SVC_EINVAL;
        break;
    }
    if (snap_no_post) {
        /* the resume path ran inside the intent: the new
         * HELLO is the only answer this life gives */
        snap_no_post = 0;
        return;
    }
    if (!answered)
        post_completion(&out);
}

/* ---------------------------------------------------------- */
/* Main                                                        */
/* ---------------------------------------------------------- */

void _start(void)
{
    struct svc_timespec ts;

    note("[svcd] service daemon starting\n");

    svc_ignore_sigpipe();
    chan_fd = (int)sc3(SYS_openat, AT_FDCWD, "/dev/tinycsvc",
                       O_RDWR);
    if (chan_fd < 0) {
        note("[svcd] FATAL: no channel device\n");
        sc1(SYS_exit_group, 1);
    }
    win = (volatile uint8_t *)sc6(SYS_mmap, 0, TINYCSVC_WINDOW_SIZE,
                                  0x1 | 0x2 /* READ|WRITE */,
                                  0x1 /* MAP_SHARED */, chan_fd, 0);
    if ((long)win < 0 && (long)win > -4096) {
        note("[svcd] FATAL: channel window mmap failed\n");
        sc1(SYS_exit_group, 1);
    }
    hdr = (volatile struct tinycsvc_hdr *)win;
    data_area = (uint8_t *)win + TINYCSVC_DATA_OFF;
    {
        /* the peer ledger page, best-effort, for the
         * worker's restart announcement (reboot_announced
         * above); a channel device without that page
         * leaves ledger_map null */
        long m = sc6(SYS_mmap, 0, 4096, 0x1 | 0x2,
                     0x1 /* MAP_SHARED */, chan_fd,
                     (long)TINYCSVC_PEER_MMAP_LEDGER_PGOFF
                         * 4096l);
        if (m >= 0)
            ledger_map =
                (volatile struct tinycsvc_ledger *)m;
    }

    /* a daemon starting under the full kernel closes any
     * first-stage decision wait there was */
    snap_clear_wait();

    caps = 0;
    /* the disks first: the mounts below wait on their
     * partition candidates only briefly, so the long
     * tolerance for late probing lives here, on the
     * disk nodes themselves (see try_mount_any) */
    wait_for("/dev/nvme0n1", 200);
    wait_for("/dev/nvme1n1", 200);
    {
        /* the deployment image's data partition joins the
         * FAT candidates: on a machine whose only disk is
         * the deployment image itself (the cloud shape, a
         * QEMU virt machine), the FAT volume the unit was
         * deployed with is the virtio disk's second
         * partition, not an NVMe fixture disk */
        static const char *const fat_devs[] = {
            "/dev/nvme0n1p1", "/dev/nvme1n1p1", "/dev/vda2"
        };
        static const char *const ext4_devs[] = {
            "/dev/nvme0n1p2", "/dev/nvme1n1p2"
        };
        static const char *const ntfs_devs[] = {
            "/dev/nvme1n1", "/dev/nvme0n1"
        };
        caps |= mount_and_register(fat_devs, 3, "/fat", "vfat",
                                   TINYCSVC_CAP_FS_FAT);
        caps |= mount_and_register(ext4_devs, 2, "/ext4", "ext4",
                                   TINYCSVC_CAP_FS_EXT4);
        caps |= mount_and_register(ntfs_devs, 2, "/ntfs", "ntfs3",
                                   TINYCSVC_CAP_FS_NTFS);
    }


    /* a fresh session for this daemon life */
    hdr->daemon_boots = hdr->daemon_boots + 1;
    ts.tv_sec = 0;
    ts.tv_nsec = 0;
    sc2(SYS_clock_gettime, 1 /* MONOTONIC */, &ts);
    hdr->session = ((uint64_t)ts.tv_sec * 1000000000ull
                    + (uint64_t)ts.tv_nsec)
                   ^ ((uint64_t)sc0(SYS_getpid) << 40)
                   ^ (hdr->daemon_boots << 56);

    post_hello();
    note("[svcd] hello posted, caps=");
    note_hex("", caps);

    for (;;) {
        struct svc_pollfd pfd;
        pfd.fd = chan_fd;
        pfd.events = SVC_POLLIN;
        pfd.revents = 0;
        /* the doorbell interrupt is the wake mechanism; the
         * timeout is only a watchdog re-check of the ring */
        ts.tv_sec = 1;
        ts.tv_nsec = 0;
        sc5(SYS_ppoll, &pfd, 1, &ts, 0, 0);
        while (hdr->req_tail != hdr->req_head) {
            struct tinycsvc_desc d;
            volatile struct tinycsvc_desc *slot =
                &((volatile struct tinycsvc_desc *)
                  (win + TINYCSVC_REQ_OFF))
                    [hdr->req_tail % TINYCSVC_RING_SLOTS];
            unsigned i;
            volatile uint8_t *src = (volatile uint8_t *)slot;
            uint8_t *dst = (uint8_t *)&d;
            for (i = 0; i < sizeof d; i++)
                dst[i] = src[i];
            hdr->req_tail = hdr->req_tail + 1;
            exec_intent(&d);
        }
        ring_bell();
        if (rehello_deferred && !reboot_announced()) {
            /* the announced restart did not happen after
             * all - the worker is serving again: answer
             * the deferred ask now */
            rehello_deferred = 0;
            if (post_hello()) {
                note("[svcd] hello re-posted\n");
                ring_bell();
            }
        }
        /* converge the disks once per turn, after this
         * turn's completions are posted and the bell is
         * rung: no answer waits on it, and any request
         * answered in this turn is on stable storage
         * before the next turn begins */
        syncfs_all();
    }
}
