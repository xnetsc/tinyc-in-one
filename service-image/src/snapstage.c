/* snapstage.c - the first boot stage's agent: the only
 * program in the stage-1 initramfs, run as PID 1 by a
 * minimal kernel whose whole user layer is this file.
 *
 * The service Linux boots in two stages.  The first stage's
 * kernel carries only what this agent needs - the service
 * disks' drivers, the co-residency channel, the hibernation
 * machinery - and no network, no device enumeration beyond
 * the disks, no other user program.  It comes up to basic
 * I/O and stops here:
 *
 *   1. load the channel module and map the ledger;
 *   2. read the snapshot header from the reserved area on
 *      the service's own disk (tinycsvc-snap.h) and publish
 *      what it says in the ledger's snapshot section;
 *   3. wait for the flat program's decision, which the
 *      ledger carries;
 *   4. CONTINUE: hand over to the full service kernel by
 *      kexec (the full kernel and its initramfs ride this
 *      initramfs as /kernel and /initrd.img) and let the
 *      normal boot run.  RESTORE: verify the snapshot
 *      whole - header, source identity against this image's
 *      own, and the recorded hash over every image byte -
 *      then feed the image to the kernel's restore
 *      machinery, which lays it over memory and resumes the
 *      service at its snapshot point.  This process and
 *      this kernel are overwritten by the image; nothing
 *      here runs afterwards, and nothing here tries to
 *      clean up for it.
 *
 * A restore that fails any verification is refused by name
 * in the ledger's result word and the wait stays open: the
 * flat program is consulted again and may choose the full
 * boot.  Nothing here falls back on its own.
 *
 * The module's parameters and the kexec boot arguments are
 * the image build's business, compiled in the way init.c's
 * and svcwork.c's are (TINYCSVC_MODULE_PARAMS,
 * SNAPSTAGE_BOOTARGS / SNAPSTAGE_CMDLINE).
 */
#include "svc-sys.h"
#include "tinycsvc-proto.h"
#include "tinycsvc-peer.h"
#include "tinycsvc-snap.h"

#ifndef TINYCSVC_MODULE_PARAMS
#define TINYCSVC_MODULE_PARAMS ""
#endif
#ifndef SNAPSTAGE_BOOTARGS
#define SNAPSTAGE_BOOTARGS ""
#endif
#ifndef SNAPSTAGE_CMDLINE
#define SNAPSTAGE_CMDLINE ""
#endif

#define LINUX_REBOOT_MAGIC1   0xfee1dead
#define LINUX_REBOOT_MAGIC2   672274793
#define LINUX_REBOOT_CMD_KEXEC 0x45584543

static void note(const char *s) { svc_puts(1, s); }

static void note_num(const char *tag, long v)
{
    char buf[28];
    int i = 27, neg = 0;
    unsigned long u;
    buf[i] = 0;
    if (v < 0) {
        neg = 1;
        u = (unsigned long)(-(v + 1)) + 1;
    } else
        u = (unsigned long)v;
    if (!u)
        buf[--i] = '0';
    while (u) {
        buf[--i] = (char)('0' + (u % 10));
        u /= 10;
    }
    if (neg)
        buf[--i] = '-';
    svc_puts(1, tag);
    svc_puts(1, buf + i);
    svc_puts(1, "\n");
}

static void die(const char *what)
{
    static struct svc_timespec minute = { 60, 0 };
    note("[snapstage] FATAL: ");
    note(what);
    note("\n");
    for (;;)
        sc2(SYS_nanosleep, &minute, 0);
}

static volatile struct tinycsvc_ledger *led;

static void led_lock(void)
{
    while (__atomic_exchange_n((uint32_t *)&led->lock, 1,
                                __ATOMIC_ACQ_REL))
        ;
}
static void led_unlock(void)
{
    __atomic_store_n((uint32_t *)&led->lock, 0,
                     __ATOMIC_RELEASE);
}

static void sleep_ms(long ms)
{
    struct svc_timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000;
    sc2(SYS_nanosleep, &ts, 0);
}

/* ------------------------------------------------------------------ */
/* the handover to the full service kernel                             */
/* ------------------------------------------------------------------ */

/* 0 when the full kernel is loaded and the jump is under
 * way (the reboot call does not return on success); a
 * negative errno otherwise.  The mechanics are svcwork's
 * restart mechanics, pointed at the full kernel instead of
 * a fresh copy of the running one. */
static long do_continue(void)
{
    long kfd, ifd, rc;

    kfd = sc3(SYS_openat, AT_FDCWD, "/kernel", 0 /* O_RDONLY */);
    ifd = sc3(SYS_openat, AT_FDCWD, "/initrd.img", 0);
    if (kfd < 0 || ifd < 0) {
        note("[snapstage] continue: the full kernel's parts "
             "are missing from this image\n");
        if (kfd >= 0)
            sc1(SYS_close, kfd);
        if (ifd >= 0)
            sc1(SYS_close, ifd);
        return -SVC_ENOENT;
    }
#if defined(__x86_64__)
    {
        unsigned long clen = 0;
        while (SNAPSTAGE_CMDLINE[clen])
            clen++;
        rc = sc5(SYS_kexec_file_load, kfd, ifd,
                 clen + 1, SNAPSTAGE_CMDLINE, 0);
    }
#else
    /* the boot arguments go in explicitly, with their
     * terminating NUL counted: a NULL command line would
     * make the file loader delete bootargs from the FDT it
     * builds (svcwork's restart carries the measured
     * account of both failures) */
    rc = sc5(SYS_kexec_file_load, kfd, ifd,
             sizeof(SNAPSTAGE_BOOTARGS), SNAPSTAGE_BOOTARGS, 0);
#endif
    sc1(SYS_close, kfd);
    sc1(SYS_close, ifd);
    if (rc < 0) {
        note_num("[snapstage] continue: kexec_file_load "
                 "failed rc", rc);
        return rc;
    }
    note("[snapstage] full service kernel loaded, jumping\n");
    /* the reboot path's own printks would wait forever in
     * the virtio console's send path once PCI shutdown
     * clears bus mastering (svcwork's measured account);
     * drop the console to emergency-only for the jump */
    sc3(SYS_syslog, 8 /* SYSLOG_ACTION_CONSOLE_LEVEL */, 0, 1);
    sc0(SYS_sync);
    sc4(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
        LINUX_REBOOT_CMD_KEXEC, 0);
    note("[snapstage] continue: the kexec reboot call "
         "failed\n");
    return -SVC_EIO;
}

/* ------------------------------------------------------------------ */
/* the restore                                                         */
/* ------------------------------------------------------------------ */

static uint8_t iobuf[65536];

/* Verify the recorded snapshot whole and restore it.  On
 * success this does not return (the image overwrites this
 * process and this kernel, and the service resumes at its
 * snapshot point).  On any refusal it returns the named
 * TINYCSVC_SNAP_E_* and nothing has been loaded. */
static int32_t do_restore(const struct tinycsvc_snap_hdr *sh,
                          int have_id,
                          const uint8_t my_id[TINYCSVC_SNAP_ID_SIZE])
{
    long sfd, rc;
    uint64_t off;
    struct tinycsha384 hash;
    uint8_t digest[TINYCSVC_SNAP_HASH_SIZE];

    if (!sh || sh->magic != TINYCSVC_SNAP_MAGIC)
        return TINYCSVC_SNAP_E_NOSNAP;
    if (!snap_hdr_check(sh))
        return TINYCSVC_SNAP_E_BADHDR;
    if (!have_id)
        return TINYCSVC_SNAP_E_NOID;
    if (!snap_id_equal(sh->image_id, my_id))
        return TINYCSVC_SNAP_E_IMAGE;
    if (snap_resv_fd < 0)
        return TINYCSVC_SNAP_E_IO;
    if (sh->image_len + TINYCSVC_SNAP_HDR_SIZE > snap_resv_bytes)
        return TINYCSVC_SNAP_E_HASH;

    /* the whole image is hashed before any of it is fed
     * to the machinery: a refusal must leave the machine
     * exactly as it was */
    tinycsha384_init(&hash);
    off = 0;
    while (off < sh->image_len) {
        uint64_t want = sh->image_len - off;
        if (want > sizeof iobuf)
            want = sizeof iobuf;
        if (snap_read_at(snap_resv_fd, iobuf, (unsigned long)want,
                         snap_resv_off + TINYCSVC_SNAP_HDR_SIZE
                             + off) != 0)
            return TINYCSVC_SNAP_E_IO;
        tinycsha384_update(&hash, iobuf, (unsigned long)want);
        off += want;
    }
    tinycsha384_final(&hash, digest);
    if (!snap_id_equal(digest, sh->image_hash))
        return TINYCSVC_SNAP_E_HASH;
    note("[snapstage] snapshot verified, restoring\n");

    sfd = sc3(SYS_openat, AT_FDCWD, "/dev/snapshot",
              1 /* O_WRONLY */);
    if (sfd < 0)
        return TINYCSVC_SNAP_E_NOHIB;
    rc = sc3(SYS_ioctl, sfd, SNAPSHOT_FREEZE, 0);
    if (rc < 0) {
        sc1(SYS_close, sfd);
        return TINYCSVC_SNAP_E_RESTORE;
    }
    off = 0;
    while (off < sh->image_len) {
        uint64_t want = sh->image_len - off;
        uint64_t done = 0;
        if (want > sizeof iobuf)
            want = sizeof iobuf;
        if (snap_read_at(snap_resv_fd, iobuf, (unsigned long)want,
                         snap_resv_off + TINYCSVC_SNAP_HDR_SIZE
                             + off) != 0) {
            sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
            sc1(SYS_close, sfd);
            return TINYCSVC_SNAP_E_IO;
        }
        while (done < want) {
            long n = sc3(SYS_write, sfd, iobuf + done,
                         want - done);
            if (n <= 0) {
                sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
                sc1(SYS_close, sfd);
                return TINYCSVC_SNAP_E_RESTORE;
            }
            done += (uint64_t)n;
        }
        off += want;
    }
    /* One zero-length write before the restore call.
     * Zero pages are recorded in the image's page
     * directory but carry no page in the stream above;
     * the loader accounts for each of them inside a
     * write_next call, so entries standing after the
     * last stream page in the directory's order are only
     * reached by one more call, which a zero-length
     * write performs without feeding a page.  Without
     * it, an image whose last recorded page is a zero
     * page is refused as not fully loaded even though
     * every stream page was written. */
    sc3(SYS_write, sfd, iobuf, 0);
    rc = sc3(SYS_ioctl, sfd, SNAPSHOT_ATOMIC_RESTORE, 0);
    /* a successful restore never reaches here: the image
     * has replaced this kernel.  Arriving here is the
     * refusal. */
    note_num("[snapstage] restore: ATOMIC_RESTORE returned rc",
             rc);
    sc3(SYS_ioctl, sfd, SNAPSHOT_UNFREEZE, 0);
    sc1(SYS_close, sfd);
    return TINYCSVC_SNAP_E_RESTORE;
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

void _start(void)
{
    long chan_fd, rc;
    struct tinycsvc_snap_hdr sh;
    int have_hdr = 0, have_id = 0;
    uint8_t my_id[TINYCSVC_SNAP_ID_SIZE];
    struct tinycsvc_snap_info info;
    uint32_t my_seq;
    int32_t preset_result = 0;

    note("[snapstage] first stage up\n");

    sc5(SYS_mount, "devtmpfs", "/dev", "devtmpfs", 0, "");

    /* the channel module, the way init loads it in the
     * full kernel */
    {
        long fd = sc3(SYS_openat, AT_FDCWD, "/tinycsvc.ko",
                      0 /* O_RDONLY */);
        if (fd < 0)
            die("the channel module is missing");
        rc = sc3(SYS_finit_module, fd, TINYCSVC_MODULE_PARAMS, 0);
        sc1(SYS_close, fd);
        if (rc < 0)
            die("the channel module did not load");
    }
    chan_fd = sc3(SYS_openat, AT_FDCWD, "/dev/tinycsvc",
                  2 /* O_RDWR */);
    if (chan_fd < 0)
        die("no channel device");
    {
        long m = sc6(SYS_mmap, 0, 4096, 0x1 | 0x2 /* RW */,
                     0x1 /* MAP_SHARED */, chan_fd,
                     TINYCSVC_PEER_MMAP_LEDGER_PGOFF << 12);
        if (m < 0 && m > -4096)
            die("the ledger did not map");
        led = (volatile struct tinycsvc_ledger *)m;
    }
    led_lock();
    if (led->magic != TINYCSVC_LEDGER_MAGIC) {
        led->magic = TINYCSVC_LEDGER_MAGIC;
        led->version = TINYCSVC_LEDGER_VERSION;
    }
    led_unlock();

    /* what the reserved area says */
    svc_memset(&info, 0, sizeof info);
    have_id = snap_read_image_id(my_id) == 0;
    if (!have_id)
        note("[snapstage] this image carries no snapshot "
             "identity\n");
    if (snap_resv_open() != 0) {
        note("[snapstage] no reserved area on the service's "
             "disks\n");
        preset_result = TINYCSVC_SNAP_E_NORESV;
    } else if (snap_read_at(snap_resv_fd, &sh,
                            TINYCSVC_SNAP_HDR_SIZE,
                            snap_resv_off) != 0) {
        note("[snapstage] the reserved area did not read\n");
        preset_result = TINYCSVC_SNAP_E_IO;
    } else if (sh.magic == TINYCSVC_SNAP_MAGIC) {
        have_hdr = 1;
        info.present = 1;
        info.header_ok = snap_hdr_check(&sh) ? 1 : 0;
        info.time = sh.time;
        info.size = sh.image_len;
        svc_memcpy(info.image_id, sh.image_id,
                   TINYCSVC_SNAP_ID_SIZE);
        note("[snapstage] a snapshot is recorded\n");
        note_num("[snapstage] snapshot bytes=",
                 (long)sh.image_len);
        if (!info.header_ok)
            note("[snapstage] its header does not check "
                 "out\n");
    } else {
        note("[snapstage] no snapshot recorded\n");
    }

    /* publish the wait */
    led_lock();
    led->snap_boot_seq = led->snap_boot_seq + 1;
    my_seq = led->snap_boot_seq;
    svc_memcpy((void *)&led->snap_info, &info, sizeof info);
    led->snap_result = preset_result;
    led->snap_decision = TINYCSVC_SNAP_DEC_NONE;
    led->snap_decision_seq = 0;
    led->snap_state = TINYCSVC_SNAP_ST_WAITING;
    led_unlock();
    sc3(SYS_ioctl, chan_fd, TINYCSVC_IOC_PEND_RSRC, 0);
    note("[snapstage] awaiting the boot decision\n");

    for (;;) {
        uint32_t dec, dseq;
        sleep_ms(20);
        led_lock();
        dec = led->snap_decision;
        dseq = led->snap_decision_seq;
        led_unlock();
        if (dseq != my_seq
            || dec == TINYCSVC_SNAP_DEC_NONE)
            continue;
        if (dec == TINYCSVC_SNAP_DEC_CONTINUE) {
            long krc = do_continue();
            /* the jump did not happen: name it and wait
             * for another decision */
            led_lock();
            led->snap_result = TINYCSVC_SNAP_E_KEXEC;
            led->snap_decision = TINYCSVC_SNAP_DEC_NONE;
            led->snap_decision_seq = 0;
            led_unlock();
            note_num("[snapstage] continue refused, kexec "
                     "rc", krc);
            continue;
        }
        if (dec == TINYCSVC_SNAP_DEC_RESTORE) {
            int32_t rr = do_restore(have_hdr ? &sh : 0,
                                    have_id, my_id);
            /* a return is a refusal: the wait stays open */
            led_lock();
            led->snap_result = rr;
            led->snap_decision = TINYCSVC_SNAP_DEC_NONE;
            led->snap_decision_seq = 0;
            led_unlock();
            note_num("[snapstage] restore refused, result",
                     rr);
            continue;
        }
        /* an unknown decision word: clear it and wait */
        led_lock();
        led->snap_decision = TINYCSVC_SNAP_DEC_NONE;
        led->snap_decision_seq = 0;
        led_unlock();
    }
}
