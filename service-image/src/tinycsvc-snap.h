/* tinycsvc-snap.h - the service Linux's snapshot management,
 * shared by the two programs that practice it: the daemon
 * (svcd.c, which takes snapshots) and the first boot stage's
 * agent (snapstage.c, which reports the recorded snapshot
 * and restores it).  Everything about a snapshot lives on
 * the service side: the reserved area is a partition on one
 * of the service's own disks, found by its type; the header
 * that describes the snapshot is the area's first sector;
 * the image stream the kernel's hibernation machinery
 * produces or consumes follows it.  No snapshot byte ever
 * crosses the co-residency channel - the flat side's part
 * is the decision and the take request, never the bytes.
 *
 * The reserved area's place and size are the service
 * image's own business (the deployment gives the service a
 * disk with a swap-typed partition for it; the size is the
 * partition's).  Nothing here is in the flat side's
 * contract.
 *
 * A snapshot carries no secret and no machine identity: it
 * is the service kernel's memory, and the service holds no
 * keys and no credentials - its identity and network are
 * the flat program's configuration, applied after the
 * snapshot point on every life, and its entropy is
 * reseeded the same way.
 *
 * Raw-syscall environment: the includer includes svc-sys.h
 * first (scN wrappers and SYS_* numbers) and links
 * tinycsha384.c.
 */
#ifndef TINYCSVC_SNAP_H
#define TINYCSVC_SNAP_H

#include <stdint.h>
#include "tinycsvc-proto.h" /* the snapshot information
                             * block and its sizes */
#include "tinycsha384.h"

/* ------------------------------------------------------------------ */
/* the header sector                                                   */
/* ------------------------------------------------------------------ */

#define TINYCSVC_SNAP_MAGIC   0x504E5354u /* "TSNP" */
#define TINYCSVC_SNAP_VERSION 1u
#define TINYCSVC_SNAP_HDR_SIZE 512u       /* one sector */

struct tinycsvc_snap_hdr {
    uint32_t magic;
    uint32_t version;
    uint64_t time;          /* when the snapshot was taken,
                             * seconds since the epoch on the
                             * service's clock */
    uint64_t image_len;     /* the image stream's bytes,
                             * following this sector */
    uint8_t  image_id[TINYCSVC_SNAP_ID_SIZE];   /* the
                             * service image that took it */
    uint8_t  image_hash[TINYCSVC_SNAP_HASH_SIZE]; /* SHA-384
                             * of the whole image stream */
    uint8_t  hdr_hash[TINYCSVC_SNAP_HASH_SIZE];   /* SHA-384
                             * of this sector with this
                             * field zeroed */
    uint8_t  reserved[TINYCSVC_SNAP_HDR_SIZE - 24
                      - 2 * TINYCSVC_SNAP_ID_SIZE
                      - TINYCSVC_SNAP_HASH_SIZE];
};

/* seal a header in place: the caller fills every field but
 * hdr_hash */
static void snap_hdr_seal(struct tinycsvc_snap_hdr *h)
{
    unsigned i;
    for (i = 0; i < TINYCSVC_SNAP_HASH_SIZE; i++)
        h->hdr_hash[i] = 0;
    tinycsha384((const uint8_t *)h, TINYCSVC_SNAP_HDR_SIZE,
                h->hdr_hash);
}

/* 1 when the header is one of ours and its own hash checks
 * out; the image bytes are not looked at here (they are
 * hashed at the restore itself, before any is loaded) */
static int snap_hdr_check(const struct tinycsvc_snap_hdr *h)
{
    struct tinycsvc_snap_hdr tmp;
    uint8_t want[TINYCSVC_SNAP_HASH_SIZE];
    unsigned i;
    if (h->magic != TINYCSVC_SNAP_MAGIC
        || h->version != TINYCSVC_SNAP_VERSION)
        return 0;
    for (i = 0; i < TINYCSVC_SNAP_HDR_SIZE; i++)
        ((uint8_t *)&tmp)[i] = ((const uint8_t *)h)[i];
    for (i = 0; i < TINYCSVC_SNAP_HASH_SIZE; i++) {
        want[i] = tmp.hdr_hash[i];
        tmp.hdr_hash[i] = 0;
    }
    tinycsha384((const uint8_t *)&tmp, TINYCSVC_SNAP_HDR_SIZE,
                tmp.hdr_hash);
    for (i = 0; i < TINYCSVC_SNAP_HASH_SIZE; i++)
        if (tmp.hdr_hash[i] != want[i])
            return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* /dev/snapshot, the kernel hibernation machinery's device            */
/* (linux/suspend_ioctls.h; the numbers are arch-independent)          */
/* ------------------------------------------------------------------ */

#define SNAPSHOT_FREEZE         0x3301u        /* _IO('3', 1) */
#define SNAPSHOT_UNFREEZE       0x3302u        /* _IO('3', 2) */
#define SNAPSHOT_ATOMIC_RESTORE 0x3304u        /* _IO('3', 4) */
#define SNAPSHOT_FREE           0x3305u        /* _IO('3', 5) */
#define SNAPSHOT_GET_IMAGE_SIZE 0x8008330eu    /* _IOR('3', 14,
                                                * __kernel_loff_t) */
#define SNAPSHOT_CREATE_IMAGE   0x40043311u    /* _IOW('3', 17,
                                                * int) */

/* ------------------------------------------------------------------ */
/* the reserved area: a swap-typed partition on a service disk         */
/* ------------------------------------------------------------------ */

static int snap_resv_fd = -1;        /* the whole disk's fd */
static uint64_t snap_resv_off;       /* the partition's byte
                                      * offset in the disk */
static uint64_t snap_resv_bytes;     /* the partition's size */

/* the scan's device candidates: the disks a service image
 * is ever given (the daemon's mount scan names the same
 * families) */
static const char *const snap_disks[] = {
    "/dev/nvme0n1", "/dev/nvme1n1", "/dev/nvme2n1",
    "/dev/nvme3n1",
    "/dev/vda", "/dev/vdb", "/dev/vdc", "/dev/vdd",
    "/dev/sda", "/dev/sdb", "/dev/sdc", "/dev/sdd",
    "/dev/mmcblk0", "/dev/mmcblk1",
    0
};

/* the Linux swap partition type GUID, as stored (the GUID's
 * first three fields little-endian):
 * 0657FD6D-A4AB-43C4-84E5-0933C84B4F4F */
static const uint8_t snap_swap_guid[16] = {
    0x6d, 0xfd, 0x57, 0x06, 0xab, 0xa4, 0xc4, 0x43,
    0x84, 0xe5, 0x09, 0x33, 0xc8, 0x4b, 0x4f, 0x4f
};

static uint32_t snap_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t snap_le64(const uint8_t *p)
{
    return (uint64_t)snap_le32(p) | ((uint64_t)snap_le32(p + 4) << 32);
}

/* read exactly n bytes at a byte offset, in sector runs */
static int snap_read_at(int fd, void *buf, unsigned long n,
                        uint64_t off)
{
    uint8_t *p = (uint8_t *)buf;
    while (n) {
        unsigned long chunk = n > 65536ul ? 65536ul : n;
        long rc = sc4(SYS_pread64, fd, p, chunk, off);
        if (rc <= 0)
            return -1;
        p += rc;
        n -= (unsigned long)rc;
        off += (uint64_t)rc;
    }
    return 0;
}
static int snap_write_at(int fd, const void *buf, unsigned long n,
                         uint64_t off)
{
    const uint8_t *p = (const uint8_t *)buf;
    while (n) {
        unsigned long chunk = n > 65536ul ? 65536ul : n;
        long rc = sc4(SYS_pwrite64, fd, p, chunk, off);
        if (rc <= 0)
            return -1;
        p += rc;
        n -= (unsigned long)rc;
        off += (uint64_t)rc;
    }
    return 0;
}

/* parse one disk's partition table for a swap-typed
 * partition; on a hit, fill the area's offset and size.
 * MBR type 0x82, or the GPT type GUID above. */
static int snap_scan_disk(int fd)
{
    uint8_t sec[512];
    if (snap_read_at(fd, sec, 512, 0) != 0)
        return -1;
    if (sec[510] != 0x55 || sec[511] != 0xaa)
        return -1;
    int gpt = 0;
    unsigned i;
    for (i = 0; i < 4; i++) {
        const uint8_t *e = sec + 446 + i * 16;
        if (e[4] == 0xee)
            gpt = 1;
        if (e[4] == 0x82 && snap_le32(e + 12)) {
            snap_resv_off = (uint64_t)snap_le32(e + 8) * 512ull;
            snap_resv_bytes = (uint64_t)snap_le32(e + 12) * 512ull;
            return 0;
        }
    }
    if (!gpt)
        return -1;
    {
        uint8_t hdr[512];
        uint64_t lba;
        uint32_t count, esz, k;
        if (snap_read_at(fd, hdr, 512, 512) != 0)
            return -1;
        if (hdr[0] != 'E' || hdr[1] != 'F' || hdr[2] != 'I'
            || hdr[3] != ' ')
            return -1;
        lba = snap_le64(hdr + 72);
        count = snap_le32(hdr + 80);
        esz = snap_le32(hdr + 84);
        if (!lba || !esz || esz < 128 || count > 1024)
            return -1;
        for (k = 0; k < count; k++) {
            uint8_t ent[128];
            unsigned j;
            int match = 1, empty = 1;
            if (snap_read_at(fd, ent, 128,
                             lba * 512ull + (uint64_t)k * esz) != 0)
                return -1;
            for (j = 0; j < 16; j++) {
                if (ent[j] != snap_swap_guid[j])
                    match = 0;
                if (ent[j])
                    empty = 0;
            }
            if (empty)
                continue;
            if (match) {
                uint64_t first = snap_le64(ent + 24);
                uint64_t last = snap_le64(ent + 32);
                if (!first || last < first)
                    return -1;
                snap_resv_off = first * 512ull;
                snap_resv_bytes = (last - first + 1) * 512ull;
                return 0;
            }
        }
    }
    return -1;
}

/* find the reserved area on any of the service's disks and
 * open it (the disk fd, read-write).  0 on success; the
 * area's offset and size are in the globals above. */
static int snap_resv_open(void)
{
    unsigned i;
    if (snap_resv_fd >= 0)
        return 0;
    for (i = 0; snap_disks[i]; i++) {
        long fd = sc3(SYS_openat, -100 /* AT_FDCWD */,
                      snap_disks[i], 2 /* O_RDWR */);
        if (fd < 0)
            continue;
        if (snap_scan_disk((int)fd) == 0) {
            snap_resv_fd = (int)fd;
            return 0;
        }
        sc1(SYS_close, fd);
    }
    return -1;
}

/* read the recorded header: 0 with *hdr filled when a
 * header sector is present at all (its validity is
 * snap_hdr_check's business), -1 when the area cannot be
 * read */
static int snap_resv_read_hdr(struct tinycsvc_snap_hdr *hdr)
{
    if (snap_resv_open() != 0)
        return -1;
    if (snap_read_at(snap_resv_fd, hdr, TINYCSVC_SNAP_HDR_SIZE,
                     snap_resv_off) != 0)
        return -1;
    return 0;
}

/* this service image's identity, from the file the image
 * build stamps into every boot stage's initramfs; 48 raw
 * bytes.  -1 when the image carries none. */
static int snap_read_image_id(uint8_t id[TINYCSVC_SNAP_ID_SIZE])
{
    long fd = sc3(SYS_openat, -100 /* AT_FDCWD */, "/svcimageid",
                  0 /* O_RDONLY */);
    unsigned got = 0;
    if (fd < 0)
        return -1;
    while (got < TINYCSVC_SNAP_ID_SIZE) {
        long rc = sc3(SYS_read, fd, id + got,
                      TINYCSVC_SNAP_ID_SIZE - got);
        if (rc <= 0) {
            sc1(SYS_close, fd);
            return -1;
        }
        got += (unsigned)rc;
    }
    sc1(SYS_close, fd);
    return 0;
}

static int snap_id_equal(const uint8_t *a, const uint8_t *b)
{
    unsigned i;
    for (i = 0; i < TINYCSVC_SNAP_ID_SIZE; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

#endif /* TINYCSVC_SNAP_H */
