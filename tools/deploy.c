/* deploy.c - implementation of the deployment surface
 * (tinycdeploy.h).
 *
 * Pure byte-layout computation: this file makes no OS
 * calls - it opens, reads and writes no file or disk
 * itself, and every byte it moves flows through the
 * caller's callbacks in struct tinyc_deploy_io.  Its only
 * external references are the freestanding byte functions
 * (memcpy/memset/memcmp), which is the audit surface for
 * the zero-OS-call property: compile this file and the
 * undefined symbols of the object are exactly those.
 *
 * The layout logic is the project's deployment logic,
 * unchanged in behaviour from the form it had as a
 * standalone program (round 154): the same FAT writer,
 * the same placement, the same bounds discipline - every
 * write checked against the partition it belongs to and
 * refused, never clipped, when it would leave it.  What
 * changed is the shape around it: the file IO the program
 * did for itself is now the caller's callbacks, and the
 * process exit paths are now error returns with the same
 * texts.
 *
 * Working state is one file-static context (the header
 * states the one-call-at-a-time property).  Errors are
 * recorded, not thrown: dfail() keeps the first failure
 * and every entry point of the layout engine checks the
 * flag and stops, so a failed deployment unwinds without
 * further writes beyond the failing step.
 */
#include "tinycdeploy.h"
#include <string.h>

/* ================= context & errors ================= */

static struct tinyc_deploy_io *g_io;
static char *g_err;
static size_t g_errcap;
static int g_failed;
static int g_code;

static void err_puts(const char *s)
{
    size_t used, room;
    if (!g_err || g_errcap == 0)
        return;
    used = 0;
    while (used < g_errcap && g_err[used])
        used++;
    if (used >= g_errcap)
        return;
    room = g_errcap - used - 1;
    while (*s && room) {
        g_err[used++] = *s++;
        room--;
    }
    g_err[used] = 0;
}

static void dfail(int code, const char *msg)
{
    if (g_failed)
        return;
    g_failed = 1;
    g_code = code;
    if (g_err && g_errcap) {
        g_err[0] = 0;
        err_puts(msg);
    }
}

/* scratch for value-bearing messages */
static char g_scratch[256];
static void scratch_reset(void) { g_scratch[0] = 0; }
static void scratch_puts(const char *s)
{
    size_t u = 0, r;
    while (g_scratch[u])
        u++;
    r = sizeof g_scratch - u - 1;
    while (*s && r) {
        g_scratch[u++] = *s++;
        r--;
    }
    g_scratch[u] = 0;
}
static void scratch_putu(uint64_t v)
{
    char tmp[20];
    int i = 0;
    if (v == 0) {
        scratch_puts("0");
        return;
    }
    while (v) {
        tmp[i++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (i > 0) {
        char c[2];
        c[0] = tmp[--i];
        c[1] = 0;
        scratch_puts(c);
    }
}

static void ctx_begin(struct tinyc_deploy_io *io, char *err,
                      size_t errcap)
{
    g_io = io;
    g_err = err;
    g_errcap = errcap;
    g_failed = 0;
    g_code = TINYC_DEPLOY_OK;
    if (g_err && g_errcap)
        g_err[0] = 0;
}

static int ctx_end(void)
{
    if (!g_failed && g_io && g_io->target_flush) {
        if (g_io->target_flush(g_io->ctx) != 0)
            dfail(TINYC_DEPLOY_E_IO,
                  "the flush callback failed: the target "
                  "could not make the deployment durable");
    }
    return g_failed ? g_code : TINYC_DEPLOY_OK;
}

/* ================= byte helpers ================= */

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static void wr64(uint8_t *p, uint64_t v)
{
    wr32(p, (uint32_t)v);
    wr32(p + 4, (uint32_t)(v >> 32));
}

/* ================= callback plumbing ================= */

/* absolute target access, straight through the callbacks */
static void tgt_rd(uint64_t off, void *buf, size_t n)
{
    if (g_failed)
        return;
    if (!g_io->target_read ||
        g_io->target_read(g_io->ctx, off, buf, n) != 0)
        dfail(TINYC_DEPLOY_E_IO,
              "the target read callback failed");
}
static void tgt_wr(uint64_t off, const void *buf, size_t n)
{
    if (g_failed)
        return;
    if (!g_io->target_write ||
        g_io->target_write(g_io->ctx, off, buf, n) != 0)
        dfail(TINYC_DEPLOY_E_IO,
              "the target write callback failed");
}

/* the current volume window: a partition-sized region of
 * the target, [g_vol_base, g_vol_base + g_vol_len).  Every
 * volume write is bounds-checked against it: a write that
 * would leave the volume is refused, never clipped - the
 * deployment's core discipline. */
static uint64_t g_vol_base, g_vol_len;

static void vol_rd(uint64_t rel, void *buf, size_t n)
{
    if (g_failed)
        return;
    if (rel > g_vol_len || n > g_vol_len - rel) {
        dfail(TINYC_DEPLOY_E_RANGE,
              "internal placement left the partition bounds");
        return;
    }
    tgt_rd(g_vol_base + rel, buf, n);
}
static void vol_wr(uint64_t rel, const void *buf, size_t n)
{
    if (g_failed)
        return;
    if (rel > g_vol_len || n > g_vol_len - rel) {
        dfail(TINYC_DEPLOY_E_RANGE,
              "a write would leave the target partition: "
              "refused, nothing clipped");
        return;
    }
    tgt_wr(g_vol_base + rel, buf, n);
}

/* write n zero bytes at volume offset rel, in chunks */
static void vol_zero(uint64_t rel, uint64_t n)
{
    static const uint8_t zeros[512] = { 0 };
    while (n && !g_failed) {
        size_t c = n > sizeof zeros ? sizeof zeros
                                    : (size_t)n;
        vol_wr(rel, zeros, c);
        rel += c;
        n -= c;
    }
}

/* source access */
static uint64_t src_size(int src)
{
    uint64_t v = 0;
    if (g_failed)
        return 0;
    if (!g_io->source_size ||
        g_io->source_size(g_io->ctx, src, &v) != 0)
        dfail(TINYC_DEPLOY_E_IO,
              "the source size callback failed");
    return v;
}
static void src_rd(int src, uint64_t off, void *buf,
                   size_t n)
{
    if (g_failed)
        return;
    if (!g_io->source_read ||
        g_io->source_read(g_io->ctx, src, off, buf, n) != 0)
        dfail(TINYC_DEPLOY_E_IO,
              "the source read callback failed");
}

/* stream src[off..off+n) to volume offset rel, in chunks */
static void vol_copy_src(uint64_t rel, int src, uint64_t off,
                         uint64_t n)
{
    uint8_t bounce[8192];
    while (n && !g_failed) {
        size_t c = n > sizeof bounce ? sizeof bounce
                                     : (size_t)n;
        src_rd(src, off, bounce, c);
        vol_wr(rel, bounce, c);
        rel += c;
        off += c;
        n -= c;
    }
}

/* ================= CRC32 (GPT) ================= */

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    static uint32_t tab[256];
    static int tab_done = 0;
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    if (!tab_done) {
        uint32_t i2;
        int k;
        for (i2 = 0; i2 < 256; i2++) {
            uint32_t v = i2;
            for (k = 0; k < 8; k++)
                v = (v & 1) ? (0xEDB88320u ^ (v >> 1))
                            : (v >> 1);
            tab[i2] = v;
        }
        tab_done = 1;
    }
    for (i = 0; i < n; i++)
        c = tab[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

/* Deterministic GUIDs: fixed derivations from fixed
 * labels (FNV-1a expanded), so an image's identity fields
 * are the same on every host and every run - the property
 * that makes image bytes a function of the inputs only. */
static void derive_guid(const char *label, uint8_t out[16])
{
    uint64_t h = 1469598103934665603ULL;
    int i;
    for (i = 0; i < 16; i++) {
        const char *s = label;
        h ^= (uint64_t)(uint8_t)i;
        h *= 1099511628211ULL;
        while (*s) {
            h ^= (uint8_t)*s++;
            h *= 1099511628211ULL;
        }
        out[i] = (uint8_t)(h >> 56);
    }
    out[6] = (uint8_t)((out[6] & 0x0F) | 0x40);
    out[8] = (uint8_t)((out[8] & 0x3F) | 0x80);
}

/* unix time -> FAT date/time words (UTC), pure arithmetic */
static void unix_to_dos(uint32_t t, uint16_t *date,
                        uint16_t *time_)
{
    uint32_t days = t / 86400, secs = t % 86400;
    int64_t z = (int64_t)days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 -
                    doe / 146096) / 365;
    int64_t y = (int64_t)yoe + era * 400;
    uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint32_t mp = (5 * doy + 2) / 153;
    uint32_t d = doy - (153 * mp + 2) / 5 + 1;
    uint32_t m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2)
        y += 1;
    if (y < 1980) {
        *date = (uint16_t)((0 << 9) | (1 << 5) | 1);
        *time_ = 0;
        return;
    }
    *date = (uint16_t)(((uint32_t)(y - 1980) << 9) |
                       (m << 5) | d);
    *time_ = (uint16_t)(((secs / 3600) << 11) |
                        (((secs / 60) % 60) << 5) |
                        ((secs % 60) / 2));
}

/* ================= minimal FAT16/32 writer =================
 * Migrated from the round-154 tool with behaviour intact:
 * fixed 8.3 uppercase names, create/replace/rename only,
 * the exact subset the deployment needs.  Differences
 * from the tool form: IO goes through the volume window
 * (the caller's callbacks under it), inputs stream from
 * the source callbacks instead of memory buffers the tool
 * had read itself, and die() is dfail(). */

static uint32_t f_bps, f_spc, f_rsvd, f_nfats, f_rootent,
    f_fatsz, f_fat_off, f_root_off, f_data_off, f_nclusters;
static int f_is32;

/* the allocation cursor: where fat_alloc() starts its
 * search.  The invariant is that no free cluster sits
 * below it: fat_alloc() advances the cursor past each
 * cluster it hands out, and fat_free_chain() lowers it
 * to the lowest cluster it frees.  Under that invariant
 * the cursor's first hit is the same cluster a scan
 * from the head of the FAT would return, on every call,
 * so the bytes a deployment produces are unchanged -
 * only the search is shorter.  (Measured before the
 * change, round 243: a BIOS deployment into the
 * 63,518-cluster fixture volume made 62,155,674
 * fat_get() calls, every one of them the old scan
 * re-walking the allocated prefix from cluster 2.) */
static uint32_t f_hint;

static void fat_init(void)
{
    uint8_t b[512];
    if (g_failed)
        return;
    vol_rd(0, b, 512);
    if (g_failed)
        return;
    if (b[510] != 0x55 || b[511] != 0xAA) {
        dfail(TINYC_DEPLOY_E_FORMAT,
              "the target partition has no boot sector "
              "signature (expected 55 AA at offset 510): it "
              "is not a FAT partition this deployment can "
              "write into");
        return;
    }
    f_bps = rd16(b + 11);
    f_spc = b[13];
    f_rsvd = rd16(b + 14);
    f_nfats = b[16];
    f_rootent = rd16(b + 17);
    f_fatsz = rd16(b + 22);
    if (f_bps != 512 || f_spc == 0) {
        dfail(TINYC_DEPLOY_E_FORMAT,
              "unsupported FAT geometry in the target "
              "partition (expected 512-byte sectors and a "
              "nonzero cluster size)");
        return;
    }
    f_is32 = (f_fatsz == 0);
    if (f_is32) {
        f_fatsz = rd32(b + 36);
        f_root_off = 0; /* cluster-addressed */
    }
    f_fat_off = f_rsvd * f_bps;
    f_root_off = f_fat_off + f_nfats * f_fatsz * f_bps;
    f_data_off = f_root_off +
        (f_is32 ? 0 : f_rootent * 32);
    f_nclusters = (uint32_t)((g_vol_len - f_data_off) /
                             (f_spc * f_bps));
    f_hint = 2; /* a fresh volume view: nothing handed
                 * out yet, the cursor starts at the
                 * first data cluster */
}

static uint64_t clus_off(uint32_t c)
{
    if (f_is32 && c == 0)
        return f_root_off; /* unused */
    return f_data_off +
           (uint64_t)(c - 2) * f_spc * f_bps;
}

static uint32_t fat_get(uint32_t c)
{
    uint8_t b[4];
    uint64_t off;
    if (g_failed)
        return 0;
    if (f_is32) {
        off = f_fat_off + (uint64_t)c * 4;
        vol_rd(off, b, 4);
        return rd32(b) & 0x0FFFFFFF;
    }
    off = f_fat_off + (uint64_t)c * 2;
    vol_rd(off, b, 2);
    return rd16(b);
}

static void fat_set(uint32_t c, uint32_t v)
{
    uint8_t b[4];
    uint32_t f;
    if (g_failed)
        return;
    for (f = 0; f < f_nfats; f++) {
        uint64_t base = f_fat_off +
            (uint64_t)f * f_fatsz * f_bps;
        if (f_is32) {
            wr32(b, v);
            vol_wr(base + (uint64_t)c * 4, b, 4);
        } else {
            wr16(b, (uint16_t)v);
            vol_wr(base + (uint64_t)c * 2, b, 2);
        }
        if (g_failed)
            return;
    }
}

static uint32_t fat_alloc(void)
{
    uint32_t c;
    if (g_failed)
        return 0;
    /* search from the cursor to the end of the FAT,
     * then wrap once over the part below it.  By the
     * cursor invariant the wrap finds nothing - the
     * space below the cursor holds no free cluster -
     * but it keeps the failure exact: the deployment
     * reports a full partition only when no cluster
     * anywhere is free, as the from-the-head scan did. */
    for (c = f_hint; c < f_nclusters + 2; c++) {
        if (g_failed)
            return 0;
        if (fat_get(c) == 0) {
            fat_set(c, f_is32 ? 0x0FFFFFFF : 0xFFFF);
            f_hint = c + 1;
            return c;
        }
    }
    for (c = 2; c < f_hint; c++) {
        if (g_failed)
            return 0;
        if (fat_get(c) == 0) {
            fat_set(c, f_is32 ? 0x0FFFFFFF : 0xFFFF);
            f_hint = c + 1;
            return c;
        }
    }
    dfail(TINYC_DEPLOY_E_SPACE,
          "the target partition is full");
    return 0;
}

static void fat_free_chain(uint32_t c)
{
    while (c >= 2 && c < f_nclusters + 2 && !g_failed) {
        uint32_t n = fat_get(c);
        /* a freed cluster may sit below the allocation
         * cursor; drop the cursor to the lowest cluster
         * this chain frees, so the cursor invariant (no
         * free cluster below it) survives the free */
        if (c < f_hint)
            f_hint = c;
        fat_set(c, 0);
        if (n >= (f_is32 ? 0x0FFFFFF8u : 0xFFF8u))
            break;
        c = n;
    }
}

/* directory addressing: dir cluster 0 means the fixed
 * root area (FAT12/16); otherwise a cluster chain.
 * dir_slot_off resolves an entry index to a volume
 * offset, or returns -1 when the index runs past the
 * directory (callers decide what that means: not found,
 * grow, or full). */
static int dir_slot_off(uint32_t dir_cluster, uint32_t idx,
                        uint64_t *off_out)
{
    if (!f_is32 && dir_cluster == 0) {
        uint64_t off = f_root_off + (uint64_t)idx * 32;
        if (off + 32 > f_data_off)
            return -1;
        *off_out = off;
        return 0;
    } else {
        uint32_t per = f_spc * f_bps / 32;
        uint32_t c = dir_cluster, hop = idx / per;
        while (hop--) {
            c = fat_get(c);
            if (g_failed ||
                c >= (f_is32 ? 0x0FFFFFF8u : 0xFFF8u))
                return -1;
        }
        *off_out = clus_off(c) + (uint64_t)(idx % per) * 32;
        return 0;
    }
}

static void dir_entry_rel(uint32_t dir_cluster, uint32_t idx,
                          uint8_t e[32], int write)
{
    uint64_t off;
    if (g_failed)
        return;
    if (dir_slot_off(dir_cluster, idx, &off) != 0) {
        dfail(TINYC_DEPLOY_E_SPACE,
              "a directory in the target partition has no "
              "room for the deployment's entries");
        return;
    }
    if (write)
        vol_wr(off, e, 32);
    else
        vol_rd(off, e, 32);
}

static void to83(const char *name, char out[11])
{
    int i = 0, j = 0;
    memset(out, ' ', 11);
    while (name[i] && name[i] != '.' && j < 8) {
        char c = name[i++];
        out[j++] = (char)(c >= 'a' && c <= 'z'
                              ? c - 'a' + 'A' : c);
    }
    while (name[i] && name[i] != '.')
        i++;
    if (name[i] == '.') {
        i++;
        j = 8;
        while (name[i] && j < 11) {
            char c = name[i++];
            out[j++] = (char)(c >= 'a' && c <= 'z'
                                  ? c - 'a' + 'A' : c);
        }
    }
}

static int dir_find(uint32_t dir, const char *name,
                    uint32_t *idx_out)
{
    char want[11];
    uint32_t idx;
    if (g_failed)
        return -1;
    to83(name, want);
    for (idx = 0;; idx++) {
        uint64_t off;
        uint8_t e[32];
        if (dir_slot_off(dir, idx, &off) != 0)
            return -1;
        vol_rd(off, e, 32);
        if (g_failed)
            return -1;
        if (e[0] == 0x00)
            return -1;
        if (e[0] == 0xE5)
            continue;
        if (memcmp(e, want, 11) == 0) {
            *idx_out = idx;
            return 0;
        }
    }
}

/* first free slot in a directory; a cluster-chain
 * directory that is full grows by one zeroed cluster
 * (the tool's behaviour), the fixed root area cannot
 * grow and reports full instead */
static uint32_t dir_free_slot(uint32_t dir)
{
    uint32_t idx;
    if (g_failed)
        return 0;
    for (idx = 0;; idx++) {
        uint64_t off;
        uint8_t first;
        if (dir_slot_off(dir, idx, &off) != 0)
            break;
        vol_rd(off, &first, 1);
        if (g_failed)
            return 0;
        if (first == 0x00 || first == 0xE5)
            return idx;
    }
    if (dir != 0) {
        uint32_t cl = dir, ncl;
        while (!g_failed) {
            uint32_t n = fat_get(cl);
            if (n < 2 || n >= (f_is32 ? 0x0FFFFFF8u : 0xFFF8u))
                break;
            cl = n;
        }
        ncl = fat_alloc();
        if (g_failed)
            return 0;
        fat_set(cl, ncl);
        vol_zero(clus_off(ncl), (uint64_t)f_spc * f_bps);
        return idx;
    }
    dfail(TINYC_DEPLOY_E_SPACE,
          "the root directory of the target partition is "
          "full");
    return 0;
}

/* open a subdirectory of `dir` by single name; when
 * create is set and it is missing, make it (a zeroed
 * cluster with . and .. entries).  Returns its first
 * cluster (0 = the fixed root area). */
static uint32_t open_dir(uint32_t dir, const char *name,
                         int create)
{
    uint32_t idx;
    uint8_t e[32];
    if (g_failed)
        return 0;
    if (dir_find(dir, name, &idx) == 0) {
        dir_entry_rel(dir, idx, e, 0);
        if (g_failed)
            return 0;
        if (!(e[11] & 0x10)) {
            scratch_reset();
            scratch_puts("a file named ");
            scratch_puts(name);
            scratch_puts(" already exists in the target "
                         "partition where a directory is "
                         "needed: remove it or deploy with "
                         "the overwrite policy");
            dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
            return 0;
        }
        {
            uint32_t cl = (uint32_t)rd16(e + 26) |
                          ((uint32_t)rd16(e + 20) << 16);
            if (cl == 0) {
                dfail(TINYC_DEPLOY_E_FORMAT,
                      "a directory in the target partition "
                      "has no cluster");
                return 0;
            }
            return cl;
        }
    }
    if (!create) {
        scratch_reset();
        scratch_puts("directory ");
        scratch_puts(name);
        scratch_puts(" does not exist in the target "
                     "partition and creating it was not "
                     "requested");
        dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
        return 0;
    }
    {
        uint32_t c = fat_alloc();
        uint32_t slot;
        if (g_failed)
            return 0;
        /* a fresh directory is one zeroed cluster holding
         * the "." and ".." entries every FAT directory
         * starts with: "." names the directory's own first
         * cluster, ".." the parent's (0 when the parent is
         * the root area).  They are load-bearing, not
         * decoration: the service kernel's FAT driver
         * derives a directory's link count from its
         * entries and refuses one that lacks them as
         * corrupt - measured on the harness, stat of a
         * directory created without them failed with EIO,
         * the kernel logged "corrupted directory (invalid
         * entries)" and set the filesystem read-only. */
        vol_zero(clus_off(c), (uint64_t)f_spc * f_bps);
        memset(e, 0, 32);
        e[0] = '.';
        memset(e + 1, ' ', 10);
        e[11] = 0x10;
        wr16(e + 26, (uint16_t)c);
        wr16(e + 20, (uint16_t)(c >> 16));
        dir_entry_rel(c, 0, e, 1);
        memset(e, 0, 32);
        e[0] = '.';
        e[1] = '.';
        memset(e + 2, ' ', 9);
        e[11] = 0x10;
        wr16(e + 26, (uint16_t)dir);
        wr16(e + 20, (uint16_t)(dir >> 16));
        dir_entry_rel(c, 1, e, 1);
        if (g_failed)
            return 0;
        memset(e, 0, 32);
        to83(name, (char *)e);
        e[11] = 0x10;
        wr16(e + 26, (uint16_t)c);
        wr16(e + 20, (uint16_t)(c >> 16));
        slot = dir_free_slot(dir);
        if (g_failed)
            return 0;
        dir_entry_rel(dir, slot, e, 1);
        return c;
    }
}

static void delete_entry(uint32_t dir, const char *name);

/* write a file from a source into dir/name, replacing any
 * existing file of that name (the tool's flow: delete the
 * old entry, write the data, then take the first free
 * slot for the new entry).  mtime_unix >= 0 stamps the
 * entry's timestamps (UTC); -1 leaves them zero (the
 * partition-deployment behaviour). */
static void write_file_src(uint32_t dir, const char *name,
                           int src, uint64_t size,
                           int64_t mtime_unix)
{
    uint32_t idx, first = 0, prev = 0;
    uint64_t left = size, off = 0;
    uint8_t e[32];
    if (g_failed)
        return;
    if (dir_find(dir, name, &idx) == 0)
        delete_entry(dir, name);
    if (g_failed)
        return;
    while (left && !g_failed) {
        uint32_t c = fat_alloc();
        uint64_t chunk = left;
        if (g_failed)
            return;
        if (chunk > (uint64_t)f_spc * f_bps)
            chunk = (uint64_t)f_spc * f_bps;
        vol_copy_src(clus_off(c), src, off, chunk);
        /* zero the tail of a partial last cluster, like
         * the tool did: the bytes past the file end in its
         * last cluster are zeros */
        if (chunk < (uint64_t)f_spc * f_bps)
            vol_zero(clus_off(c) + chunk,
                     (uint64_t)f_spc * f_bps - chunk);
        if (!first)
            first = c;
        if (prev)
            fat_set(prev, c);
        prev = c;
        left -= chunk;
        off += chunk;
    }
    if (g_failed)
        return;
    memset(e, 0, 32);
    to83(name, (char *)e);
    e[11] = 0x20;
    wr16(e + 26, (uint16_t)first);
    wr16(e + 20, (uint16_t)(first >> 16));
    wr32(e + 28, (uint32_t)size);
    if (mtime_unix >= 0) {
        uint16_t d, t;
        unix_to_dos((uint32_t)mtime_unix, &d, &t);
        wr16(e + 14, t);  /* creation time */
        wr16(e + 16, d);  /* creation date */
        wr16(e + 18, d);  /* last access date */
        wr16(e + 22, t);  /* write time */
        wr16(e + 24, d);  /* write date */
    }
    idx = dir_free_slot(dir);
    if (g_failed)
        return;
    dir_entry_rel(dir, idx, e, 1);
}

/* delete dir/name: free its cluster chain and mark the
 * entry deleted with the single 0xE5 byte (the tool's
 * exact write) */
static void delete_entry(uint32_t dir, const char *name)
{
    uint32_t idx;
    uint64_t off;
    uint8_t e[32], mark = 0xE5;
    if (g_failed)
        return;
    if (dir_find(dir, name, &idx) != 0)
        return;
    if (dir_slot_off(dir, idx, &off) != 0)
        return;
    vol_rd(off, e, 32);
    if (g_failed)
        return;
    fat_free_chain((uint32_t)rd16(e + 26) |
                   ((uint32_t)rd16(e + 20) << 16));
    if (g_failed)
        return;
    vol_wr(off, &mark, 1);
}

/* rename dir/name to dir/newname: only the entry's 11
 * name bytes are written (the tool's rename) */
static void rename_entry(uint32_t dir, const char *name,
                         const char *newname)
{
    uint32_t idx;
    uint64_t off;
    char n83[11];
    if (g_failed)
        return;
    if (dir_find(dir, name, &idx) != 0)
        return;
    if (dir_slot_off(dir, idx, &off) != 0)
        return;
    to83(newname, n83);
    vol_wr(off, n83, 11);
}

/* write a file into dir/name; if a file of that name
 * exists it is first renamed to <name>.BAK, replacing an
 * older .BAK (the tool's write_with_backup) */
static void write_with_backup(uint32_t dir, const char *name,
                              int src, uint64_t size)
{
    uint32_t idx, bidx;
    if (g_failed)
        return;
    if (dir_find(dir, name, &idx) == 0) {
        char bak[16];
        int i;
        for (i = 0; name[i] && name[i] != '.' && i < 8; i++)
            bak[i] = name[i];
        bak[i++] = '.';
        bak[i++] = 'B';
        bak[i++] = 'A';
        bak[i++] = 'K';
        bak[i] = 0;
        if (dir_find(dir, bak, &bidx) == 0)
            delete_entry(dir, bak);
        rename_entry(dir, name, bak);
    }
    write_file_src(dir, name, src, size, -1);
}

/* ================= FAT16 formatter =================
 * For image construction: lays down a fresh FAT16 volume
 * in the current volume window.  All parameters are
 * fixed or derived from the volume size, so the result
 * depends only on the size and the label. */

static void format_fat16(uint64_t vol_bytes, uint32_t hidden,
                         const char *label11, uint32_t vol_id)
{
    uint8_t b[512];
    uint32_t total_secs, spc = 0, fatsz = 0, data_secs = 0,
        clusters = 0, s;
    static const uint32_t spc_try[7] = { 1, 2, 4, 8, 16, 32, 64 };
    int i;
    if (g_failed)
        return;
    if (vol_bytes % 512 || vol_bytes < 8ull * 1024 * 1024) {
        dfail(TINYC_DEPLOY_E_ARG,
              "a formatted partition must be a whole number "
              "of sectors and at least 8 MiB");
        return;
    }
    total_secs = (uint32_t)(vol_bytes / 512);
    for (i = 0; i < 7; i++) {
        uint32_t f;
        spc = spc_try[i];
        fatsz = 1;
        for (s = 0; s < 4; s++) {
            data_secs = total_secs - 1 - 2 * fatsz - 512 * 32 / 512;
            clusters = data_secs / spc;
            f = (uint32_t)(((uint64_t)(clusters + 2) * 2 +
                             511) / 512);
            if (f == fatsz)
                break;
            fatsz = f;
        }
        if (clusters >= 4085 && clusters < 65525)
            break;
        spc = 0;
    }
    if (!spc) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the partition size has no FAT16 geometry");
        return;
    }
    memset(b, 0, 512);
    b[0] = 0xEB; b[1] = 0x3C; b[2] = 0x90;
    memcpy(b + 3, "TINYCPLT", 8);
    wr16(b + 11, 512);
    b[13] = (uint8_t)spc;
    wr16(b + 14, 1);          /* reserved sectors */
    b[16] = 2;                /* FATs */
    wr16(b + 17, 512);        /* root entries */
    if (total_secs < 65536)
        wr16(b + 19, (uint16_t)total_secs);
    else
        wr32(b + 32, total_secs);
    b[21] = 0xF8;             /* media */
    wr16(b + 22, (uint16_t)fatsz);
    wr16(b + 24, 63);         /* sectors/track */
    wr16(b + 26, 255);        /* heads */
    wr32(b + 28, hidden);
    b[36] = 0x80;             /* drive */
    b[38] = 0x29;             /* extended boot signature */
    wr32(b + 39, vol_id);
    memcpy(b + 43, label11, 11);
    memcpy(b + 54, "FAT16   ", 8);
    b[510] = 0x55; b[511] = 0xAA;
    vol_wr(0, b, 512);
    /* both FATs: first sector carries media + EOC, the
     * rest is zeros */
    for (i = 0; i < 2; i++) {
        uint64_t fat_at = 512 + (uint64_t)i * fatsz * 512;
        uint8_t fb[512];
        memset(fb, 0, 512);
        fb[0] = 0xF8; fb[1] = 0xFF; fb[2] = 0xFF; fb[3] = 0xFF;
        vol_wr(fat_at, fb, 512);
        vol_zero(fat_at + 512, (uint64_t)(fatsz - 1) * 512);
    }
    /* root directory: zeros */
    vol_zero(512 + (uint64_t)2 * fatsz * 512, 512 * 32);
    if (g_failed)
        return;
    /* set the engine's view of this volume */
    g_vol_len = vol_bytes;
    fat_init();
}

/* ================= partition deployment ================= */

/* the boot entry settlement (the "boot entries" section
 * further down) runs at the end of a partition
 * deployment that carries boot options */
static void boot_settle(
    int firmware, int policy, int partition,
    const struct tinyc_deploy_boot_options *bo);

void tinyc_deploy_partition_options_defaults(
    struct tinyc_deploy_partition_options *o)
{
    o->firmware = TINYC_DEPLOY_UEFI;
    o->policy = TINYC_DEPLOY_OVERWRITE;
    o->partition = 1;
    o->boot = 0;
}

int tinyc_deploy_partition(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_partition_options *o,
    char *err, size_t errcap)
{
    uint8_t mbr[512];
    const uint8_t *pe;
    uint64_t stub_size, payload_size, svc_size, plan_size;

    ctx_begin(io, err, errcap);
    if (!io || !io->target_read || !io->target_write ||
        !io->source_size || !io->source_read) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the io callbacks are incomplete: target_read, "
              "target_write, source_size and source_read are "
              "all required");
        return ctx_end();
    }
    if (!o || o->partition < 1 || o->partition > 4) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the partition option must be 1..4 (the disk "
              "uses an MBR partition table)");
        return ctx_end();
    }
    if (o->firmware != TINYC_DEPLOY_UEFI &&
        o->firmware != TINYC_DEPLOY_BIOS) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the firmware option must be "
              "TINYC_DEPLOY_UEFI or TINYC_DEPLOY_BIOS");
        return ctx_end();
    }
    if (o->policy != TINYC_DEPLOY_COEXIST &&
        o->policy != TINYC_DEPLOY_OVERWRITE) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the policy option must be "
              "TINYC_DEPLOY_COEXIST or "
              "TINYC_DEPLOY_OVERWRITE");
        return ctx_end();
    }
    stub_size = src_size(TINYC_DEPLOY_SRC_STUB);
    payload_size = src_size(TINYC_DEPLOY_SRC_PAYLOAD);
    svc_size = src_size(TINYC_DEPLOY_SRC_SVCIMG);
    plan_size = src_size(TINYC_DEPLOY_SRC_PEERPLAN);
    if (g_failed)
        return ctx_end();
    if (stub_size == 0) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the stub source is empty: the deployment "
              "unit needs its boot stub bytes");
        return ctx_end();
    }
    if (payload_size == 0) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the payload source is empty: the deployment "
              "unit needs its flat payload bytes");
        return ctx_end();
    }

    tgt_rd(0, mbr, 512);
    if (g_failed)
        return ctx_end();
    if (mbr[510] != 0x55 || mbr[511] != 0xAA) {
        dfail(TINYC_DEPLOY_E_FORMAT,
              "the target disk has no MBR signature "
              "(expected 55 AA at offset 510): it does not "
              "carry the MBR partition table this "
              "deployment writes into");
        return ctx_end();
    }
    pe = mbr + 446 + (o->partition - 1) * 16;
    if (pe[4] == 0) {
        scratch_reset();
        scratch_puts("partition ");
        scratch_putu((uint64_t)o->partition);
        scratch_puts(" of the target disk is empty (type "
                     "0): create the partition first - this "
                     "deployment writes into an existing "
                     "partition and never touches the "
                     "partition table");
        dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
        return ctx_end();
    }
    g_vol_base = (uint64_t)rd32(pe + 8) * 512;
    g_vol_len = (uint64_t)rd32(pe + 12) * 512;

    fat_init();
    if (g_failed)
        return ctx_end();

    if (o->firmware == TINYC_DEPLOY_UEFI) {
        uint32_t efi, dir;
        efi = open_dir(0, "EFI", 1);
        if (g_failed)
            return ctx_end();
        if (o->policy == TINYC_DEPLOY_OVERWRITE) {
            dir = open_dir(efi, "BOOT", 1);
            if (g_failed)
                return ctx_end();
            /* the overwrite policy renames what it
             * replaces to .BAK - for every file of the
             * unit, as the tool did */
            write_with_backup(dir, "BOOTX64.EFI",
                              TINYC_DEPLOY_SRC_STUB,
                              stub_size);
            write_with_backup(dir, "payload.bin",
                              TINYC_DEPLOY_SRC_PAYLOAD,
                              payload_size);
            if (svc_size)
                write_with_backup(dir, "svcimg.bin",
                                  TINYC_DEPLOY_SRC_SVCIMG,
                                  svc_size);
            if (plan_size)
                write_with_backup(dir, "peerplan.bin",
                                  TINYC_DEPLOY_SRC_PEERPLAN,
                                  plan_size);
        } else {
            dir = open_dir(efi, "TINYC", 1);
            if (g_failed)
                return ctx_end();
            write_file_src(dir, "BOOTX64.EFI",
                           TINYC_DEPLOY_SRC_STUB, stub_size,
                           -1);
            write_file_src(dir, "payload.bin",
                           TINYC_DEPLOY_SRC_PAYLOAD,
                           payload_size, -1);
            if (svc_size)
                write_file_src(dir, "svcimg.bin",
                               TINYC_DEPLOY_SRC_SVCIMG,
                               svc_size, -1);
            if (plan_size)
                write_file_src(dir, "peerplan.bin",
                               TINYC_DEPLOY_SRC_PEERPLAN,
                               plan_size, -1);
        }
    } else {
        /* BIOS: the stub blob is the partition boot
         * stage 1 (512 bytes) followed by stage 2 - the
         * layout the round-140 BIOS stub is built with.
         * Migrated from the tool with its exact writes:
         * stage 1's code area only ([90,420) of the VBR,
         * the jump and the BPB preserved), the stage 2
         * image zero-padded to 16 sectors with its head
         * fields patched (payload sector count at +4,
         * payload byte size at +8), the payload at
         * partition sector 24 - all inside the FAT
         * reserved area, whose size is the bound. */
        uint8_t bs[512];
        uint32_t psec = (uint32_t)((payload_size + 511) / 512);
        if (stub_size < 512) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "the BIOS stub blob has no stage 1 "
                  "sector (it is smaller than 512 bytes)");
            return ctx_end();
        }
        if (stub_size - 512 > 16 * 512) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "the BIOS stage 2 exceeds 16 sectors: "
                  "shrink the stub blob's second stage");
            return ctx_end();
        }
        if (f_rsvd < 24) {
            scratch_reset();
            scratch_puts("the target partition's "
                         "reserved area cannot hold stage "
                         "2 and the payload: it has ");
            scratch_putu(f_rsvd);
            scratch_puts(" reserved sectors, 24 are "
                         "needed - reformat the partition "
                         "with a larger reserved area");
            dfail(TINYC_DEPLOY_E_SPACE, g_scratch);
            return ctx_end();
        }
        if (24 + psec > f_rsvd) {
            dfail(TINYC_DEPLOY_E_SPACE,
                  "the payload exceeds the partition's "
                  "reserved area (it must fit after "
                  "sector 24 of the reserved area)");
            return ctx_end();
        }
        vol_rd(0, bs, 512);
        if (g_failed)
            return ctx_end();
        /* stage 1 code into the VBR, BPB preserved byte
         * for byte: only [90, 420) moves */
        {
            uint8_t s1[512];
            src_rd(TINYC_DEPLOY_SRC_STUB, 0, s1, 512);
            if (g_failed)
                return ctx_end();
            memcpy(bs + 90, s1 + 90, 420 - 90);
        }
        vol_wr(0, bs, 512);
        /* stage 2 at partition sector 8: the full
         * 16-sector image, zero-padded, head patched */
        {
            uint8_t img[16 * 512];
            memset(img, 0, sizeof img);
            if (stub_size > 512)
                src_rd(TINYC_DEPLOY_SRC_STUB, 512, img,
                       (size_t)(stub_size - 512));
            if (g_failed)
                return ctx_end();
            wr16(img + 4, (uint16_t)psec);
            wr32(img + 8, (uint32_t)payload_size);
            vol_wr(8 * 512, img, sizeof img);
        }
        /* the payload at partition sector 24 */
        vol_copy_src(24 * 512, TINYC_DEPLOY_SRC_PAYLOAD, 0,
                     payload_size);
        if (g_failed)
            return ctx_end();
        /* and as plain files in the root, so the unit can
         * also be handled as data */
        write_file_src(0, "payload.bin",
                       TINYC_DEPLOY_SRC_PAYLOAD, payload_size,
                       -1);
        if (svc_size)
            write_file_src(0, "svcimg.bin",
                           TINYC_DEPLOY_SRC_SVCIMG, svc_size,
                           -1);
        if (g_failed)
            return ctx_end();
        if (o->policy == TINYC_DEPLOY_OVERWRITE) {
            /* move the boot pointer: this partition
             * active, the others not - the one named
             * write outside the partition, and only the
             * flag bytes */
            int i;
            for (i = 0; i < 4; i++) {
                uint8_t flag =
                    (i == o->partition - 1) ? 0x80 : 0x00;
                tgt_wr(446 + (uint64_t)i * 16, &flag, 1);
            }
        }
    }
    if (o->boot)
        boot_settle(o->firmware, o->policy, o->partition,
                    o->boot);
    return ctx_end();
}

/* ================= boot entries =================
 * The surface of tinycdeploy.h's "Boot entries" section.
 * Everything here is byte work over two caller channels:
 * the target callbacks (the disk: partition tables and
 * the ESP's FAT tree) and the variable callbacks (the
 * firmware store).  The byte formats - EFI_LOAD_OPTION,
 * device paths, the BootOrder array - are parsed and
 * assembled in this section and nowhere else.
 *
 * Working state is file-static like the rest of the
 * library (one call at a time).  Caps are generous and
 * every one of them fails by name when hit: at most
 * B_MAX_VARS Boot#### variables, one variable's bytes
 * at most B_VAR_CAP, at most B_MAX_FILES bootable files
 * on one ESP. */

#define B_MAX_VARS  256
#define B_MAX_ORDER 256
#define B_MAX_FILES 128
#define B_VAR_CAP   4096

static const uint8_t b_global_guid[16] = {
    0x61, 0xDF, 0xE4, 0x8B, 0xCA, 0x93, 0xD2, 0x11,
    0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C
}; /* 8BE4DF61-93CA-11D2-AA0D-00E098032B8C, wire order */

static const struct tinyc_deploy_vars *g_vars;

/* ---- small local helpers (the file's undefined
 * symbols stay exactly memcmp/memcpy/memset) ---- */

static size_t dp_len(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

static uint64_t dp_rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) |
           ((uint64_t)rd32(p + 4) << 32);
}

static char dp_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a')
                                  : c;
}

/* case-insensitive ASCII equality */
static int dp_eq_ci(const char *a, const char *b)
{
    while (*a && *b) {
        if (dp_lower(*a) != dp_lower(*b))
            return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static void scratch_putx(uint64_t v)
{
    char tmp[16];
    int i = 0;
    scratch_puts("0x");
    if (v == 0) {
        scratch_puts("0");
        return;
    }
    while (v) {
        int d = (int)(v & 15);
        tmp[i++] = (char)(d < 10 ? '0' + d
                                : 'A' + (d - 10));
        v >>= 4;
    }
    while (i > 0) {
        char c[2];
        c[0] = tmp[--i];
        c[1] = 0;
        scratch_puts(c);
    }
}

/* "Boot" + four hex digits, both ways */
static void boot_name(uint32_t num, char out[9])
{
    static const char hexd[] = "0123456789ABCDEF";
    out[0] = 'B'; out[1] = 'o'; out[2] = 'o'; out[3] = 't';
    out[4] = hexd[(num >> 12) & 15];
    out[5] = hexd[(num >> 8) & 15];
    out[6] = hexd[(num >> 4) & 15];
    out[7] = hexd[num & 15];
    out[8] = 0;
}

static int boot_name_parse(const char *s, uint32_t *num_out)
{
    uint32_t v = 0;
    int i;
    if (s[0] != 'B' || s[1] != 'o' || s[2] != 'o' ||
        s[3] != 't' || !s[4])
        return -1;
    for (i = 0; i < 4; i++) {
        char c = s[4 + i];
        v <<= 4;
        if (c >= '0' && c <= '9')
            v |= (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'F')
            v |= (uint32_t)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f')
            v |= (uint32_t)(c - 'a' + 10);
        else
            return -1;
    }
    if (s[8])
        return -1;
    *num_out = v;
    return 0;
}

/* ---- variable plumbing ----
 * var_read: 0 ok, 1 no such variable, -1 failed (dfail
 * already recorded).  The two-phase get is the
 * callbacks' contract: size first, then bytes. */

static int var_read(const char *name, uint8_t *buf,
                    size_t cap, size_t *size_out,
                    uint32_t *attrs_out)
{
    size_t sz = 0, got;
    uint32_t at = 0;
    int rc;
    if (g_failed)
        return -1;
    rc = g_vars->var_get(g_vars->ctx, b_global_guid, name,
                         &at, NULL, &sz);
    if (rc == 1)
        return 1;
    if (rc != 0) {
        scratch_reset();
        scratch_puts("the variable callback failed to "
                     "report the size of variable ");
        scratch_puts(name);
        dfail(TINYC_DEPLOY_E_IO, g_scratch);
        return -1;
    }
    if (sz > cap) {
        scratch_reset();
        scratch_puts("variable ");
        scratch_puts(name);
        scratch_puts(" is ");
        scratch_putu(sz);
        scratch_puts(" bytes: this library handles at "
                     "most ");
        scratch_putu(cap);
        scratch_puts(" bytes in one boot variable");
        dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
        return -1;
    }
    if (sz) {
        got = cap;
        rc = g_vars->var_get(g_vars->ctx, b_global_guid,
                             name, &at, buf, &got);
        if (rc != 0 || got != sz) {
            scratch_reset();
            scratch_puts("the variable callback "
                         "failed to read variable ");
            scratch_puts(name);
            dfail(TINYC_DEPLOY_E_IO, g_scratch);
            return -1;
        }
    }
    if (size_out)
        *size_out = sz;
    if (attrs_out)
        *attrs_out = at;
    return 0;
}

static void var_write(const char *name, uint32_t attrs,
                      const uint8_t *buf, size_t size)
{
    if (g_failed)
        return;
    if (g_vars->var_set(g_vars->ctx, b_global_guid, name,
                        attrs, buf, size) != 0) {
        scratch_reset();
        scratch_puts("the variable callback failed to "
                     "write variable ");
        scratch_puts(name);
        dfail(TINYC_DEPLOY_E_IO, g_scratch);
    }
}

static void var_remove(const char *name)
{
    if (g_failed)
        return;
    if (g_vars->var_delete(g_vars->ctx, b_global_guid,
                           name) != 0) {
        scratch_reset();
        scratch_puts("the variable callback failed to "
                     "delete variable ");
        scratch_puts(name);
        dfail(TINYC_DEPLOY_E_IO, g_scratch);
    }
}

/* every Boot#### number in the store, in store order */
static uint32_t b_nums[B_MAX_VARS];
static int b_nnums;

static void enum_boot_vars(void)
{
    char name[64];
    if (g_failed)
        return;
    b_nnums = 0;
    name[0] = 0;
    for (;;) {
        uint32_t num;
        int rc = g_vars->var_next(g_vars->ctx,
                                  b_global_guid, name,
                                  sizeof name);
        if (rc == 1)
            return;
        if (rc != 0) {
            dfail(TINYC_DEPLOY_E_IO,
                  "the variable callback failed while "
                  "enumerating the boot variables");
            return;
        }
        if (boot_name_parse(name, &num) == 0) {
            int i, dup = 0;
            for (i = 0; i < b_nnums; i++)
                if (b_nums[i] == num)
                    dup = 1;
            if (dup)
                continue;
            if (b_nnums >= B_MAX_VARS) {
                dfail(TINYC_DEPLOY_E_FORMAT,
                      "the variable store holds more "
                      "than 256 Boot#### variables: "
                      "this library manages at most "
                      "that many");
                return;
            }
            b_nums[b_nnums++] = num;
        }
    }
}

static int num_exists(uint32_t num)
{
    int i;
    for (i = 0; i < b_nnums; i++)
        if (b_nums[i] == num)
            return 1;
    return 0;
}

/* ---- EFI_LOAD_OPTION parsing and building ---- */

struct b_reg {
    uint32_t num;
    uint32_t var_attrs; /* the variable's own attributes */
    int valid;          /* the bytes parsed */
    int active;         /* the load option's ACTIVE flag */
    int has_hd;
    int sig_kind;       /* 1 = MBR signature, 2 = GPT
                           partition GUID */
    uint8_t sig[16];
    uint32_t part_no;   /* the HD node's partition
                           number */
    char label[TINYC_DEPLOY_BOOT_LABEL_MAX];
    char path[TINYC_DEPLOY_BOOT_PATH_MAX];
    int order_pos;
};

static struct b_reg b_regs[B_MAX_VARS];
static int b_nregs;

static uint16_t b_order[B_MAX_ORDER];
static int b_norder;
static uint32_t b_order_attrs;
static int b_order_exists;

/* parse one Boot#### variable's bytes into r (r->num is
 * already set).  A variable that does not parse keeps
 * valid = 0 and empty fields: it cannot be attributed
 * to a disk, which is a fact about it, not an error in
 * the operation reading it. */
static void parse_load_option(struct b_reg *r,
                              const uint8_t *p, size_t n)
{
    uint32_t attrs;
    uint16_t dplen;
    size_t off;

    r->valid = 0;
    r->active = 0;
    r->has_hd = 0;
    r->sig_kind = 0;
    r->part_no = 0;
    r->label[0] = 0;
    r->path[0] = 0;
    if (n < 6)
        return;
    attrs = rd32(p);
    r->active = (attrs & 1) ? 1 : 0;
    dplen = rd16(p + 4);
    /* the description: UCS-2, NUL-terminated */
    off = 6;
    {
        size_t li = 0;
        for (;;) {
            uint16_t c;
            if (off + 2 > n)
                return;         /* no terminator */
            c = rd16(p + off);
            off += 2;
            if (c == 0)
                break;
            if (li + 1 < sizeof r->label)
                r->label[li++] =
                    (c >= 0x20 && c < 0x7F)
                        ? (char)c : '?';
        }
        r->label[li] = 0;
    }
    if (off + dplen > n)
        return;
    /* walk the device path list */
    {
        size_t end = off + dplen, pi = 0;
        while (off + 4 <= end) {
            uint8_t type = p[off], sub = p[off + 1];
            uint16_t len = rd16(p + off + 2);
            if (len < 4 || off + len > end)
                return;         /* a torn node */
            if (type == 0x7F && sub == 0xFF)
                break;          /* the end node */
            if (type == 4 && sub == 1 && len >= 42) {
                /* media HD node */
                const uint8_t *h = p + off;
                r->has_hd = 1;
                r->part_no = rd32(h + 4);
                memcpy(r->sig, h + 24, 16);
                r->sig_kind = (h[41] == 2) ? 2
                              : (h[41] == 1) ? 1 : 0;
                if (r->sig_kind == 0)
                    r->has_hd = 0;
            } else if (type == 4 && sub == 4) {
                /* media file path node: UCS-2 text,
                 * concatenated across nodes */
                size_t ci;
                for (ci = 4; ci + 2 <= len; ci += 2) {
                    uint16_t c = rd16(p + off + ci);
                    if (c == 0)
                        break;
                    if (pi + 1 < sizeof r->path)
                        r->path[pi++] =
                            (c >= 0x20 && c < 0x7F)
                                ? (char)c : '?';
                }
            }
            off += len;
        }
        r->path[pi] = 0;
    }
    r->valid = 1;
}

/* load every Boot#### variable and BootOrder */
static uint8_t b_varbuf[B_VAR_CAP];

static void load_regs(void)
{
    int i;
    if (g_failed)
        return;
    b_nregs = 0;
    for (i = 0; i < b_nnums; i++) {
        char name[9];
        size_t sz = 0;
        uint32_t at = 0;
        struct b_reg *r;
        int rc;
        boot_name(b_nums[i], name);
        r = &b_regs[b_nregs];
        memset(r, 0, sizeof *r);
        r->num = b_nums[i];
        r->order_pos = -1;
        rc = var_read(name, b_varbuf, sizeof b_varbuf,
                      &sz, &at);
        if (g_failed)
            return;
        if (rc != 0)
            continue;   /* vanished mid-pass: not a
                         * fact the operation can use */
        r->var_attrs = at;
        parse_load_option(r, b_varbuf, sz);
        b_nregs++;
    }
    /* BootOrder: an array of u16 numbers */
    b_norder = 0;
    b_order_exists = 0;
    {
        size_t sz = 0;
        uint32_t at = 0;
        int rc = var_read("BootOrder", b_varbuf,
                          sizeof b_varbuf, &sz, &at);
        if (g_failed)
            return;
        if (rc == 0) {
            int k, m;
            if (sz % 2) {
                dfail(TINYC_DEPLOY_E_FORMAT,
                      "variable BootOrder has an odd "
                      "byte count: it is an array of "
                      "16-bit boot numbers and these "
                      "bytes do not form one");
                return;
            }
            if (sz / 2 > B_MAX_ORDER) {
                dfail(TINYC_DEPLOY_E_FORMAT,
                      "variable BootOrder holds more "
                      "than 256 numbers: this library "
                      "handles at most that many");
                return;
            }
            b_order_exists = 1;
            b_order_attrs = at;
            for (k = 0; k < (int)(sz / 2); k++) {
                uint16_t v = rd16(b_varbuf + 2 * k);
                int dup = 0;
                for (m = 0; m < b_norder; m++)
                    if (b_order[m] == v)
                        dup = 1;
                if (!dup)
                    b_order[b_norder++] = v;
            }
        }
    }
    /* positions */
    for (i = 0; i < b_nregs; i++) {
        int k;
        for (k = 0; k < b_norder; k++)
            if (b_order[k] == b_regs[i].num) {
                b_regs[i].order_pos = k;
                break;
            }
    }
}

/* the partition the boot files live on, located from
 * the caller-supplied identity and checked against the
 * disk's own bytes */
struct b_part {
    uint64_t lba, secs;
    uint32_t part_no;   /* MBR number or GPT index + 1 */
    int sig_kind;
    uint8_t sig[16];
    uint64_t vol_base, vol_len;
};

static void locate_partition(
    const struct tinyc_deploy_disk_id *d,
    struct b_part *pi)
{
    if (g_failed)
        return;
    memset(pi, 0, sizeof *pi);
    if (d->kind == TINYC_DEPLOY_DISK_MBR) {
        uint8_t mbr[512];
        const uint8_t *pe;
        uint32_t sig;
        if (d->partition < 1 || d->partition > 4) {
            dfail(TINYC_DEPLOY_E_ARG,
                  "the disk identity names MBR "
                  "partition 0: MBR partitions are "
                  "numbered 1..4 - set the identity's "
                  "partition to the ESP's number");
            return;
        }
        tgt_rd(0, mbr, 512);
        if (g_failed)
            return;
        if (mbr[510] != 0x55 || mbr[511] != 0xAA) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "the target disk has no MBR "
                  "signature (expected 55 AA at offset "
                  "510): it does not carry the MBR "
                  "partition table the identity names");
            return;
        }
        sig = rd32(mbr + 440);
        if (sig != d->disk_signature) {
            scratch_reset();
            scratch_puts("the disk identity gives "
                         "MBR signature ");
            scratch_putx(d->disk_signature);
            scratch_puts(" but the disk's sector 0 "
                         "carries ");
            scratch_putx(sig);
            scratch_puts(": the identity is for a "
                         "different disk - pass the "
                         "signature of the disk being "
                         "deployed to");
            dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
            return;
        }
        pe = mbr + 446 + (d->partition - 1) * 16;
        if (pe[4] == 0) {
            scratch_reset();
            scratch_puts("partition ");
            scratch_putu((uint64_t)d->partition);
            scratch_puts(" of the target disk is "
                         "empty (type 0): the identity "
                         "names a partition that does "
                         "not exist on this disk");
            dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
            return;
        }
        pi->lba = rd32(pe + 8);
        pi->secs = rd32(pe + 12);
        pi->part_no = (uint32_t)d->partition;
        pi->sig_kind = 1;
        memcpy(pi->sig, mbr + 440, 4);
        memset(pi->sig + 4, 0, 12);
    } else if (d->kind == TINYC_DEPLOY_DISK_GPT) {
        uint8_t hdr[512];
        uint64_t elba;
        uint32_t count, esz, i;
        tgt_rd(512, hdr, 512);
        if (g_failed)
            return;
        if (memcmp(hdr, "EFI PART", 8) != 0) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "the disk identity names a GPT "
                  "partition but LBA 1 of the target "
                  "disk holds no GPT header (expected "
                  "the \"EFI PART\" signature): the "
                  "identity is for a different disk, "
                  "or the disk uses an MBR table - "
                  "pass the identity that matches the "
                  "disk");
            return;
        }
        elba = dp_rd64(hdr + 72);
        count = rd32(hdr + 80);
        esz = rd32(hdr + 84);
        if (esz < 128 || count > 1024) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "the target disk's GPT header "
                  "declares an entry geometry this "
                  "library does not read (entry size "
                  "under 128 or over 1024 entries)");
            return;
        }
        for (i = 0; i < count; i++) {
            uint8_t e[128];
            static const uint8_t zero16[16] = { 0 };
            tgt_rd(elba * 512 + (uint64_t)i * esz, e,
                   128);
            if (g_failed)
                return;
            if (memcmp(e, zero16, 16) == 0)
                continue;
            if (memcmp(e + 16, d->part_guid, 16) ==
                0) {
                pi->lba = dp_rd64(e + 32);
                pi->secs = dp_rd64(e + 40) -
                           dp_rd64(e + 32) + 1;
                pi->part_no = i + 1;
                pi->sig_kind = 2;
                memcpy(pi->sig, d->part_guid, 16);
                break;
            }
        }
        if (!pi->sig_kind) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "no partition of the target disk "
                  "carries the unique GUID the disk "
                  "identity gives: the identity is "
                  "for a different disk, or the "
                  "partition is gone - pass the ESP's "
                  "partition GUID as the disk reports "
                  "it");
            return;
        }
    } else {
        dfail(TINYC_DEPLOY_E_ARG,
              "the disk identity's kind must be "
              "TINYC_DEPLOY_DISK_GPT or "
              "TINYC_DEPLOY_DISK_MBR");
        return;
    }
    pi->vol_base = pi->lba * 512;
    pi->vol_len = pi->secs * 512;
}

/* does a parsed entry belong to this partition? */
static int reg_on_part(const struct b_reg *r,
                       const struct b_part *pi)
{
    if (!r->valid || !r->has_hd)
        return 0;
    if (r->sig_kind != pi->sig_kind)
        return 0;
    if (r->sig_kind == 2)
        return memcmp(r->sig, pi->sig, 16) == 0;
    return memcmp(r->sig, pi->sig, 4) == 0 &&
           r->part_no == pi->part_no;
}

/* build a load option for (label, path) on the
 * partition; returns the byte count, 0 when it cannot
 * fit the buffer */
static size_t build_load_option(
    uint8_t *out, size_t cap, const char *label,
    const struct b_part *pi, const char *path)
{
    size_t plen = dp_len(path), llen = dp_len(label);
    size_t dplen = 42 + (4 + 2 * (plen + 1)) + 4;
    size_t total = 6 + 2 * (llen + 1) + dplen;
    uint8_t *w = out;
    size_t i;
    if (total > cap)
        return 0;
    wr32(w, 1);                 /* LOAD_OPTION_ACTIVE */
    wr16(w + 4, (uint16_t)dplen);
    w += 6;
    for (i = 0; i < llen; i++) {
        wr16(w, (uint8_t)label[i]);
        w += 2;
    }
    wr16(w, 0);
    w += 2;
    /* HD node */
    w[0] = 4; w[1] = 1;
    wr16(w + 2, 42);
    wr32(w + 4, pi->part_no);
    wr64(w + 8, pi->lba);
    wr64(w + 16, pi->secs);
    memcpy(w + 24, pi->sig, 16);
    w[40] = (uint8_t)(pi->sig_kind == 2 ? 2 : 1);
    w[41] = (uint8_t)(pi->sig_kind == 2 ? 2 : 1);
    w += 42;
    /* file path node */
    w[0] = 4; w[1] = 4;
    wr16(w + 2, (uint16_t)(4 + 2 * (plen + 1)));
    w += 4;
    for (i = 0; i < plen; i++) {
        wr16(w, (uint8_t)path[i]);
        w += 2;
    }
    wr16(w, 0);
    w += 2;
    /* end node */
    w[0] = 0x7F; w[1] = 0xFF;
    wr16(w + 2, 4);
    w += 4;
    return (size_t)(w - out);
}

/* ---- the ESP file walk ----
 * Every .EFI file under \EFI on the located partition,
 * as backslash paths.  Long names are assembled from
 * LFN entries; a file whose assembled path cannot fit
 * the interface's path field, or a directory tree that
 * does not terminate, fails by name - the walk never
 * hands back a silently shortened list. */

static char b_files[B_MAX_FILES][TINYC_DEPLOY_BOOT_PATH_MAX];
static int b_nfiles;

static void walk_fail_path(const char *name)
{
    scratch_reset();
    scratch_puts("the ESP holds a bootable file "
                 "whose path (");
    scratch_puts(name);
    scratch_puts(") does not fit this interface's ");
    scratch_putu(TINYC_DEPLOY_BOOT_PATH_MAX - 1);
    scratch_puts("-character path field");
    dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
}

static void walk_dir(uint32_t dir_cluster,
                     const char *prefix, int depth,
                     uint32_t *budget)
{
    char lfn[TINYC_DEPLOY_BOOT_PATH_MAX];
    int lfn_parts = 0, lfn_have = 0;
    uint32_t idx;
    if (g_failed)
        return;
    if (depth > 6) {
        dfail(TINYC_DEPLOY_E_FORMAT,
              "the ESP's \\EFI directory tree is "
              "deeper than 6 levels: this interface "
              "walks at most that deep for bootable "
              "files");
        return;
    }
    for (idx = 0;; idx++) {
        uint64_t off;
        uint8_t e[32];
        if (dir_slot_off(dir_cluster, idx, &off) != 0)
            return;             /* end of the chain */
        vol_rd(off, e, 32);
        if (g_failed)
            return;
        if (e[0] == 0x00)
            return;             /* end of the entries */
        if (*budget == 0) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "the ESP's \\EFI directory tree "
                  "does not terminate within 8192 "
                  "entries: the volume's directories "
                  "are not a tree this interface can "
                  "walk");
            return;
        }
        (*budget)--;
        if (e[0] == 0xE5) {
            lfn_have = 0;
            lfn_parts = 0;
            continue;
        }
        if (e[11] == 0x0F) {
            /* an LFN entry: 13 UCS-2 characters at
             * fixed offsets, sequence in the low 5
             * bits of the first byte, the last part
             * flagged with 0x40 */
            int seq = e[0] & 0x1F, k, base;
            static const int loff[13] = {
                1, 3, 5, 7, 9, 14, 16, 18, 20, 22,
                24, 28, 30
            };
            if (e[0] & 0x40) {
                lfn_parts = seq;
                lfn_have = 1;
                memset(lfn, 0, sizeof lfn);
                if (seq * 13 >=
                    (int)sizeof lfn) {
                    /* the name alone cannot fit
                     * the path field: the entry
                     * using it fails by name
                     * below */
                    lfn_parts = -seq;
                }
            }
            if (!lfn_have || seq < 1 || seq > 20) {
                lfn_have = 0;
                continue;
            }
            base = (seq - 1) * 13;
            for (k = 0; k < 13; k++) {
                uint16_t c = rd16(e + loff[k]);
                if (base + k <
                    (int)sizeof lfn - 1)
                    lfn[base + k] =
                        (c >= 0x20 && c < 0x7F)
                            ? (char)c
                            : (c == 0 ? 0 : '?');
            }
            continue;
        }
        {
            char name[TINYC_DEPLOY_BOOT_PATH_MAX];
            char full[TINYC_DEPLOY_BOOT_PATH_MAX];
            size_t nl = 0, pl;
            int is_dir = (e[11] & 0x10) != 0;
            if (lfn_have && lfn_parts < 0) {
                walk_fail_path("<long name>");
                return;
            }
            if (lfn_have && lfn_parts) {
                /* trim at the first NUL the parts
                 * left: the name is the assembled
                 * characters up to it */
                while (lfn[nl])
                    nl++;
                if (nl >= sizeof name)
                    nl = sizeof name - 1;
                memcpy(name, lfn, nl);
                name[nl] = 0;
            } else {
                /* the 8.3 name as stored */
                int bi, ei;
                for (bi = 0; bi < 8 && e[bi] != ' ';
                     bi++)
                    name[nl++] = (char)e[bi];
                if (e[8] != ' ') {
                    name[nl++] = '.';
                    for (ei = 0; ei < 3 &&
                         e[8 + ei] != ' '; ei++)
                        name[nl++] =
                            (char)e[8 + ei];
                }
                name[nl] = 0;
            }
            lfn_have = 0;
            lfn_parts = 0;
            if ((name[0] == '.' && name[1] == 0) ||
                (name[0] == '.' && name[1] == '.' &&
                 name[2] == 0))
                continue;       /* "." and ".." */
            pl = dp_len(prefix);
            if (pl + 1 + nl + 1 >
                sizeof full) {
                walk_fail_path(name);
                return;
            }
            memcpy(full, prefix, pl);
            full[pl] = '\\';
            memcpy(full + pl + 1, name, nl + 1);
            if (is_dir) {
                uint32_t cl =
                    (uint32_t)rd16(e + 26) |
                    ((uint32_t)rd16(e + 20) << 16);
                if (cl >= 2)
                    walk_dir(cl, full, depth + 1,
                             budget);
                if (g_failed)
                    return;
            } else {
                size_t fl = pl + 1 + nl;
                if (fl >= 4 &&
                    dp_eq_ci(full + fl - 4,
                             ".EFI")) {
                    if (b_nfiles >= B_MAX_FILES) {
                        dfail(
                            TINYC_DEPLOY_E_FORMAT,
                            "the ESP holds more "
                            "than 128 bootable "
                            "files: this "
                            "interface lists at "
                            "most that many");
                        return;
                    }
                    memcpy(b_files[b_nfiles], full,
                           fl + 1);
                    b_nfiles++;
                }
            }
        }
    }
}

/* walk the located partition's \EFI tree (the volume
 * window must already be set and fat_init done) */
static void walk_esp_files(void)
{
    uint32_t idx, budget = 8192;
    if (g_failed)
        return;
    b_nfiles = 0;
    if (dir_find(0, "EFI", &idx) != 0)
        return;                 /* no \EFI: no files */
    {
        uint32_t efi = open_dir(0, "EFI", 0);
        if (g_failed)
            return;
        walk_dir(efi, "\\EFI", 1, &budget);
    }
}

/* normalize a caller-given path into the interface's
 * form: leading backslash, backslash separators */
static void norm_path(char *out, const char *in)
{
    size_t oi = 0;
    if (in[0] != '\\' && in[0] != '/') {
        if (oi + 1 < TINYC_DEPLOY_BOOT_PATH_MAX)
            out[oi++] = '\\';
    }
    while (*in && oi + 1 < TINYC_DEPLOY_BOOT_PATH_MAX) {
        out[oi++] = (*in == '/') ? '\\' : *in;
        in++;
    }
    out[oi] = 0;
}

/* ---- shared state load for query and apply ---- */

static void boot_load(
    const struct tinyc_deploy_disk_id *disk,
    struct b_part *pi, int with_files)
{
    locate_partition(disk, pi);
    if (g_failed)
        return;
    enum_boot_vars();
    if (g_failed)
        return;
    load_regs();
    if (g_failed)
        return;
    if (with_files) {
        g_vol_base = pi->vol_base;
        g_vol_len = pi->vol_len;
        fat_init();
        if (g_failed)
            return;
        walk_esp_files();
    }
}

/* ---- the query ---- */

void tinyc_deploy_boot_query_options_defaults(
    struct tinyc_deploy_boot_query_options *o)
{
    o->firmware = TINYC_DEPLOY_UEFI;
    memset(&o->disk, 0, sizeof o->disk);
}

void tinyc_deploy_boot_options_defaults(
    struct tinyc_deploy_boot_options *o)
{
    memset(o, 0, sizeof *o);
    o->unit_policy = TINYC_DEPLOY_COEXIST;
    o->mode = TINYC_DEPLOY_BOOT_MULTI;
    o->disposition = TINYC_DEPLOY_BOOT_BACKUP;
}

/* byte-wise path comparison for the deterministic
 * file order (case-insensitive, exact on ties) */
static int dp_cmp_ci(const char *a, const char *b)
{
    for (;;) {
        char ca = dp_lower(*a), cb = dp_lower(*b);
        if (ca != cb)
            return ca < cb ? -1 : 1;
        if (!*a)
            return 0;
        a++;
        b++;
    }
}

int tinyc_deploy_boot_query(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_vars *vars,
    const struct tinyc_deploy_boot_query_options *o,
    struct tinyc_deploy_boot_entry *entries, size_t cap,
    size_t *count_out, char *err, size_t errcap)
{
    struct b_part pi;
    int i, total;

    ctx_begin(io, err, errcap);
    if (count_out)
        *count_out = 0;
    if (!io || !io->target_read || !o || !count_out) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot query needs the io callbacks "
              "(target_read), the options and a count "
              "output");
        return g_code;
    }
    if (o->firmware == TINYC_DEPLOY_BIOS) {
        /* the partition-table view: one entry per
         * present partition, the flagged one the
         * default - the only boot information BIOS
         * keeps */
        uint8_t mbr[512];
        total = 0;
        tgt_rd(0, mbr, 512);
        if (g_failed)
            return g_code;
        if (mbr[510] != 0x55 || mbr[511] != 0xAA) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "the target disk has no MBR "
                  "signature (expected 55 AA at "
                  "offset 510): there is no partition "
                  "table to report boot entries "
                  "from");
            return g_code;
        }
        for (i = 0; i < 4; i++) {
            const uint8_t *pe = mbr + 446 + i * 16;
            struct tinyc_deploy_boot_entry *e;
            if (pe[4] == 0)
                continue;
            if (entries && (size_t)total < cap) {
                e = &entries[total];
                memset(e, 0, sizeof *e);
                e->kind = TINYC_DEPLOY_ENTRY_BIOS_PART;
                e->boot_num = 0xFFFFFFFFu;
                e->partition = i + 1;
                e->is_default = (pe[0] == 0x80);
                e->order_pos = e->is_default ? 0
                                             : -1;
            }
            total++;
        }
        *count_out = (size_t)total;
        if (entries && (size_t)total > cap) {
            scratch_reset();
            scratch_puts("the entry buffer holds ");
            scratch_putu(cap);
            scratch_puts(" but the disk has ");
            scratch_putu((uint64_t)total);
            scratch_puts(" boot entries: pass a "
                         "larger buffer, or NULL "
                         "to count first");
            dfail(TINYC_DEPLOY_E_SPACE, g_scratch);
        }
        return g_failed ? g_code : TINYC_DEPLOY_OK;
    }
    if (o->firmware != TINYC_DEPLOY_UEFI) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the firmware option must be "
              "TINYC_DEPLOY_UEFI or TINYC_DEPLOY_BIOS");
        return g_code;
    }
    if (!vars || !vars->var_get || !vars->var_next) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot query needs the firmware "
              "variable callbacks (var_get and "
              "var_next in struct tinyc_deploy_vars): "
              "the registered half of the list lives "
              "in the variable store, and the query "
              "does not hand back half a list");
        return g_code;
    }
    g_vars = vars;
    boot_load(&o->disk, &pi, 1);
    if (g_failed)
        return g_code;
    /* count: managed registered entries, then the
     * files none of them points at */
    total = 0;
    for (i = 0; i < b_nregs; i++)
        if (reg_on_part(&b_regs[i], &pi))
            total++;
    for (i = 0; i < b_nfiles; i++) {
        int j, pointed = 0;
        for (j = 0; j < b_nregs; j++)
            if (reg_on_part(&b_regs[j], &pi) &&
                dp_eq_ci(b_regs[j].path, b_files[i]))
                pointed = 1;
        if (!pointed)
            total++;
    }
    *count_out = (size_t)total;
    if (entries && (size_t)total > cap) {
        scratch_reset();
        scratch_puts("the entry buffer holds ");
        scratch_putu(cap);
        scratch_puts(" but the disk has ");
        scratch_putu((uint64_t)total);
        scratch_puts(" boot entries: pass a larger "
                     "buffer, or NULL to count "
                     "first");
        dfail(TINYC_DEPLOY_E_SPACE, g_scratch);
        return g_code;
    }
    if (entries) {
        int out = 0;
        /* registered: ordered first by position,
         * then unordered by number (insertion passes
         * over the small arrays) */
        int pass;
        for (pass = 0; pass < 2; pass++) {
            int prev_pos = -1;
            for (;;) {
                int best = -1, k;
                for (k = 0; k < b_nregs; k++) {
                    struct b_reg *r = &b_regs[k];
                    if (!reg_on_part(r, &pi))
                        continue;
                    if (pass == 0) {
                        if (r->order_pos < 0)
                            continue;
                        if (r->order_pos <= prev_pos)
                            continue;
                        if (best < 0 ||
                            r->order_pos <
                                b_regs[best]
                                    .order_pos)
                            best = k;
                    } else {
                        if (r->order_pos >= 0)
                            continue;
                        if (best < 0 ||
                            r->num <
                                b_regs[best].num)
                            best = k;
                    }
                }
                if (best < 0)
                    break;
                {
                    struct b_reg *r = &b_regs[best];
                    struct tinyc_deploy_boot_entry *e =
                        &entries[out++];
                    memset(e, 0, sizeof *e);
                    e->kind =
                        TINYC_DEPLOY_ENTRY_REGISTERED;
                    e->boot_num = r->num;
                    memcpy(e->label, r->label,
                           sizeof e->label);
                    e->active = r->active;
                    memcpy(e->path, r->path,
                           sizeof e->path);
                    e->partition =
                        (int)r->part_no;
                    e->order_pos = r->order_pos;
                    e->is_default =
                        (r->order_pos == 0);
                    if (pass == 0)
                        prev_pos = r->order_pos;
                }
            }
        }
        /* files, by path */
        {
            int done[B_MAX_FILES];
            int left = b_nfiles, k;
            for (k = 0; k < b_nfiles; k++)
                done[k] = 0;
            while (left > 0) {
                int best = -1;
                for (k = 0; k < b_nfiles; k++) {
                    int j, pointed = 0;
                    if (done[k])
                        continue;
                    for (j = 0; j < b_nregs; j++)
                        if (reg_on_part(&b_regs[j],
                                        &pi) &&
                            dp_eq_ci(b_regs[j].path,
                                     b_files[k]))
                            pointed = 1;
                    if (pointed) {
                        done[k] = 1;
                        left--;
                        continue;
                    }
                    if (best < 0 ||
                        dp_cmp_ci(b_files[k],
                                  b_files[best]) <
                            0)
                        best = k;
                }
                if (best < 0)
                    break;
                done[best] = 1;
                left--;
                {
                    struct tinyc_deploy_boot_entry *e =
                        &entries[out++];
                    memset(e, 0, sizeof *e);
                    e->kind = TINYC_DEPLOY_ENTRY_FILE;
                    e->boot_num = 0xFFFFFFFFu;
                    memcpy(e->path, b_files[best],
                           sizeof e->path);
                    e->partition = (int)pi.part_no;
                    e->order_pos = -1;
                }
            }
        }
    }
    return g_failed ? g_code : TINYC_DEPLOY_OK;
}

/* ---- the apply ---- */

#define B_ITEM_REG  0
#define B_ITEM_UNIT 1
#define B_ITEM_FILE 2

struct b_item {
    int what;
    int reg;            /* B_ITEM_REG */
    int file;           /* B_ITEM_FILE */
    uint32_t num;       /* assigned number */
    int used;           /* order resolution mark */
};

static struct b_item b_items[B_MAX_VARS + B_MAX_FILES + 1];
static int b_nitems;

static const char *unit_path_for(int policy)
{
    return policy == TINYC_DEPLOY_COEXIST
               ? "\\EFI\\TINYC\\BOOTX64.EFI"
               : "\\EFI\\BOOT\\BOOTX64.EFI";
}

static void ref_describe(const struct tinyc_deploy_boot_ref *r,
                         char *buf, size_t cap)
{
    /* a short human form of a ref for error text;
     * buf is a caller stack buffer */
    size_t n = 0;
    const char *s;
    buf[0] = 0;
    if (r->kind == TINYC_DEPLOY_REF_BOOTNUM) {
        char nb[9];
        boot_name(r->boot_num, nb);
        s = nb;
        while (*s && n + 1 < cap)
            buf[n++] = *s++;
        buf[n] = 0;
    } else if (r->kind == TINYC_DEPLOY_REF_PATH) {
        while (r->path[n] && n + 1 < cap) {
            buf[n] = r->path[n];
            n++;
        }
        buf[n] = 0;
    } else if (r->kind == TINYC_DEPLOY_REF_UNIT) {
        s = "the deployed unit";
        while (*s && n + 1 < cap)
            buf[n++] = *s++;
        buf[n] = 0;
    } else {
        s = "<invalid reference>";
        while (*s && n + 1 < cap)
            buf[n++] = *s++;
        buf[n] = 0;
    }
}

/* smallest Boot#### number not in use anywhere in the
 * store and not already handed out in this call */
static uint32_t b_handed[B_MAX_VARS + B_MAX_FILES + 1];
static int b_nhanded;

static uint32_t alloc_num(void)
{
    uint32_t n;
    for (n = 0; n < 65536; n++) {
        int i, taken = 0;
        if (num_exists(n))
            continue;
        for (i = 0; i < b_nhanded; i++)
            if (b_handed[i] == n)
                taken = 1;
        if (!taken) {
            b_handed[b_nhanded++] = n;
            return n;
        }
    }
    dfail(TINYC_DEPLOY_E_FORMAT,
          "the variable store has no free Boot#### "
          "number left");
    return 0;
}

/* resolve a ref against the composed item list;
 * returns the item index or -1 */
static int item_of_ref(const struct tinyc_deploy_boot_ref *r,
                       const struct b_part *pi,
                       const char *unit_path)
{
    int i;
    if (r->kind == TINYC_DEPLOY_REF_UNIT) {
        for (i = 0; i < b_nitems; i++)
            if (b_items[i].what == B_ITEM_UNIT)
                return i;
        return -1;
    }
    if (r->kind == TINYC_DEPLOY_REF_BOOTNUM) {
        for (i = 0; i < b_nitems; i++) {
            if (b_items[i].what == B_ITEM_REG &&
                b_regs[b_items[i].reg].num ==
                    r->boot_num)
                return i;
            if (b_items[i].what == B_ITEM_UNIT &&
                b_items[i].num == r->boot_num &&
                b_items[i].num != 0xFFFFFFFFu)
                return i;
        }
        return -1;
    }
    if (r->kind == TINYC_DEPLOY_REF_PATH) {
        char np[TINYC_DEPLOY_BOOT_PATH_MAX];
        norm_path(np, r->path);
        if (dp_eq_ci(np, unit_path)) {
            for (i = 0; i < b_nitems; i++)
                if (b_items[i].what == B_ITEM_UNIT)
                    return i;
            return -1;
        }
        for (i = 0; i < b_nitems; i++) {
            if (b_items[i].what == B_ITEM_REG &&
                reg_on_part(&b_regs[b_items[i].reg],
                            pi) &&
                dp_eq_ci(b_regs[b_items[i].reg].path,
                         np))
                return i;
            if (b_items[i].what == B_ITEM_FILE &&
                dp_eq_ci(b_files[b_items[i].file], np))
                return i;
        }
        return -1;
    }
    return -1;
}

/* the label a registered-on-the-spot file gets: the
 * file's base name without the .EFI suffix */
static void file_label(const char *path, char *out)
{
    const char *base = path, *p;
    size_t n = 0;
    for (p = path; *p; p++)
        if (*p == '\\')
            base = p + 1;
    while (base[n] && n + 1 < TINYC_DEPLOY_BOOT_LABEL_MAX) {
        out[n] = base[n];
        n++;
    }
    out[n] = 0;
    if (n >= 4 && dp_eq_ci(out + n - 4, ".EFI"))
        out[n - 4] = 0;
    if (!out[0]) {
        out[0] = 'B'; out[1] = 'o'; out[2] = 'o';
        out[3] = 't'; out[4] = 0;
    }
}

/* ---- the UEFI apply (also the settlement a
 * partition deployment with boot options ends with).
 * expect_partition is the partition being deployed
 * to, or 0 for a standalone apply. ---- */
static void boot_apply_uefi(
    int expect_partition, int expect_policy,
    const struct tinyc_deploy_boot_options *bo)
{
    struct b_part pi;
    const char *unit_path, *unit_label;
    int unit_reg = -1, i, k;
    int kept_reg[B_MAX_VARS];
    int n_dropped = 0;
    int dropped[B_MAX_VARS];
    int default_item = -1;
    uint8_t blob[24 + B_VAR_CAP];

    if (g_failed)
        return;
    /* ---- option values ---- */
    if (bo->unit_policy != TINYC_DEPLOY_COEXIST &&
        bo->unit_policy != TINYC_DEPLOY_OVERWRITE) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options' unit_policy must be "
              "TINYC_DEPLOY_COEXIST or "
              "TINYC_DEPLOY_OVERWRITE");
        return;
    }
    if (bo->mode != TINYC_DEPLOY_BOOT_MULTI &&
        bo->mode != TINYC_DEPLOY_BOOT_SINGLE) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options' mode must be "
              "TINYC_DEPLOY_BOOT_MULTI or "
              "TINYC_DEPLOY_BOOT_SINGLE");
        return;
    }
    if (bo->disposition != TINYC_DEPLOY_BOOT_BACKUP &&
        bo->disposition != TINYC_DEPLOY_BOOT_DELETE) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options' disposition must be "
              "TINYC_DEPLOY_BOOT_BACKUP or "
              "TINYC_DEPLOY_BOOT_DELETE");
        return;
    }
    if (bo->default_partition != 0) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options set "
              "default_partition, which is a "
              "BIOS-only field: under UEFI the "
              "default boot entry is named by "
              "default_entry - clear "
              "default_partition (leave it 0) and "
              "name the entry instead");
        return;
    }
    if (!bo->vars || !bo->vars->var_get ||
        !bo->vars->var_set || !bo->vars->var_delete ||
        !bo->vars->var_next) {
        dfail(TINYC_DEPLOY_E_ARG,
              "boot entry management was requested "
              "but the boot options carry no complete "
              "set of firmware variable callbacks "
              "(var_get, var_set, var_delete and "
              "var_next in struct tinyc_deploy_vars "
              "are all needed): fill them in, or pass "
              "no boot options and no boot entries "
              "are touched");
        return;
    }
    if (expect_partition &&
        bo->unit_policy != expect_policy) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options' unit_policy "
              "disagrees with the partition "
              "deployment's policy: the unit's boot "
              "entry is built for the path the "
              "deployment actually wrote - set "
              "unit_policy to the deployment's "
              "policy");
        return;
    }
    if (expect_partition &&
        bo->disk.kind == TINYC_DEPLOY_DISK_MBR &&
        bo->disk.partition != expect_partition) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options' disk identity names "
              "a different partition than the one "
              "being deployed to: the boot entries "
              "are managed for the deployment's own "
              "partition - point the identity at it");
        return;
    }
    unit_label = bo->unit_label ? bo->unit_label
                                : "Tinyc";
    {
        size_t ln = dp_len(unit_label);
        if (ln == 0 ||
            ln >= TINYC_DEPLOY_BOOT_LABEL_MAX) {
            dfail(TINYC_DEPLOY_E_ARG,
                  "the unit label must be 1..95 "
                  "printable ASCII characters");
            return;
        }
        for (i = 0; unit_label[i]; i++)
            if (unit_label[i] < 0x20 ||
                unit_label[i] > 0x7E) {
                dfail(TINYC_DEPLOY_E_ARG,
                      "the unit label must be "
                      "printable ASCII: boot entry "
                      "labels in this interface are "
                      "single-byte text");
                return;
            }
    }
    if (bo->mode == TINYC_DEPLOY_BOOT_SINGLE &&
        bo->keep_count > 0) {
        dfail(TINYC_DEPLOY_E_ARG,
              "mode is TINYC_DEPLOY_BOOT_SINGLE, "
              "whose result is the deployed unit "
              "alone, but the keep set names entries "
              "to keep: drop the keep set, or use "
              "TINYC_DEPLOY_BOOT_MULTI");
        return;
    }
    unit_path = unit_path_for(bo->unit_policy);
    g_vars = bo->vars;
    boot_load(&bo->disk, &pi, 1);
    if (g_failed)
        return;

    /* ---- the result set ---- */
    for (i = 0; i < b_nregs; i++)
        kept_reg[i] = 0;
    /* the unit's existing slot, if one is registered
     * on this partition at the unit's path */
    for (i = 0; i < b_nregs; i++)
        if (reg_on_part(&b_regs[i], &pi) &&
            dp_eq_ci(b_regs[i].path, unit_path))
            unit_reg = i;
    /* files the keep set registers, in keep order */
    {
        int regfiles[B_MAX_FILES];
        int nrf = 0;
        if (bo->mode == TINYC_DEPLOY_BOOT_MULTI &&
            !bo->keep) {
            for (i = 0; i < b_nregs; i++)
                if (reg_on_part(&b_regs[i], &pi))
                    kept_reg[i] = 1;
        } else if (bo->keep) {
            size_t ri;
            for (ri = 0; ri < bo->keep_count; ri++) {
                const struct tinyc_deploy_boot_ref *r =
                    &bo->keep[ri];
                char what[80];
                if (r->kind == TINYC_DEPLOY_REF_UNIT) {
                    dfail(TINYC_DEPLOY_E_ARG,
                          "the keep set names the "
                          "deployed unit itself: the "
                          "unit is always part of "
                          "the result - remove it "
                          "from the keep set");
                    return;
                }
                if (r->kind ==
                    TINYC_DEPLOY_REF_BOOTNUM) {
                    int found = -1;
                    for (i = 0; i < b_nregs; i++)
                        if (b_regs[i].num ==
                            r->boot_num)
                            found = i;
                    if (found < 0) {
                        ref_describe(r, what,
                                     sizeof what);
                        scratch_reset();
                        scratch_puts("the keep set "
                                     "names ");
                        scratch_puts(what);
                        scratch_puts(", but no "
                                     "such boot "
                                     "variable "
                                     "exists: name "
                                     "an existing "
                                     "entry (query "
                                     "the disk "
                                     "first), or "
                                     "remove it "
                                     "from the "
                                     "keep set");
                        dfail(TINYC_DEPLOY_E_ARG,
                              g_scratch);
                        return;
                    }
                    if (found == unit_reg) {
                        dfail(TINYC_DEPLOY_E_ARG,
                              "the keep set names "
                              "the deployed unit's "
                              "own entry: the unit "
                              "is always part of "
                              "the result - remove "
                              "it from the keep "
                              "set");
                        return;
                    }
                    if (!reg_on_part(&b_regs[found],
                                     &pi)) {
                        ref_describe(r, what,
                                     sizeof what);
                        scratch_reset();
                        scratch_puts("the keep set "
                                     "names ");
                        scratch_puts(what);
                        scratch_puts(", which "
                                     "belongs to a "
                                     "different disk "
                                     "or partition: "
                                     "entries are "
                                     "managed per "
                                     "disk - name "
                                     "entries of "
                                     "this disk, or "
                                     "remove it");
                        dfail(TINYC_DEPLOY_E_ARG,
                              g_scratch);
                        return;
                    }
                    kept_reg[found] = 1;
                } else if (r->kind ==
                           TINYC_DEPLOY_REF_PATH) {
                    char np[TINYC_DEPLOY_BOOT_PATH_MAX];
                    int found = -1, ffound = -1;
                    norm_path(np, r->path);
                    if (dp_eq_ci(np, unit_path)) {
                        dfail(TINYC_DEPLOY_E_ARG,
                              "the keep set names "
                              "the deployed unit's "
                              "own path: the unit "
                              "is always part of "
                              "the result - remove "
                              "it from the keep "
                              "set");
                        return;
                    }
                    for (i = 0; i < b_nregs; i++)
                        if (reg_on_part(&b_regs[i],
                                        &pi) &&
                            dp_eq_ci(b_regs[i].path,
                                     np))
                            found = i;
                    if (found >= 0) {
                        kept_reg[found] = 1;
                        continue;
                    }
                    for (i = 0; i < b_nfiles; i++)
                        if (dp_eq_ci(b_files[i], np))
                            ffound = i;
                    if (ffound < 0) {
                        ref_describe(r, what,
                                     sizeof what);
                        scratch_reset();
                        scratch_puts("the keep set "
                                     "names ");
                        scratch_puts(what);
                        scratch_puts(", but this "
                                     "disk has no "
                                     "such boot "
                                     "entry and no "
                                     "such file on "
                                     "its ESP: name "
                                     "an existing "
                                     "entry or file "
                                     "(query the "
                                     "disk first), "
                                     "or remove it "
                                     "from the "
                                     "keep set");
                        dfail(TINYC_DEPLOY_E_ARG,
                              g_scratch);
                        return;
                    }
                    /* register it: remember which
                     * reg slot index it pairs with
                     * is deferred - reg_file is
                     * indexed by a fresh item
                     * number below */
                    regfiles[nrf++] = ffound;
                } else {
                    dfail(TINYC_DEPLOY_E_ARG,
                          "a reference in the keep "
                          "set has an unknown kind: "
                          "use TINYC_DEPLOY_REF_"
                          "BOOTNUM or "
                          "TINYC_DEPLOY_REF_PATH");
                    return;
                }
            }
        }
        /* compose the item list: kept registered
         * entries (the unit's slot is the unit item),
         * the unit, the files being registered */
        b_nitems = 0;
        for (i = 0; i < b_nregs; i++) {
            if (!reg_on_part(&b_regs[i], &pi))
                continue;
            if (i == unit_reg)
                continue;
            if (kept_reg[i]) {
                struct b_item *it = &b_items[b_nitems++];
                it->what = B_ITEM_REG;
                it->reg = i;
                it->file = -1;
                it->num = b_regs[i].num;
                it->used = 0;
            } else {
                dropped[n_dropped++] = i;
            }
        }
        {
            struct b_item *it = &b_items[b_nitems++];
            it->what = B_ITEM_UNIT;
            it->reg = unit_reg;
            it->file = -1;
            it->num = unit_reg >= 0
                          ? b_regs[unit_reg].num
                          : 0xFFFFFFFFu;
            it->used = 0;
        }
        for (k = 0; k < nrf; k++) {
            struct b_item *it = &b_items[b_nitems++];
            it->what = B_ITEM_FILE;
            it->reg = -1;
            it->file = regfiles[k];
            it->num = 0xFFFFFFFFu;
            it->used = 0;
        }
    }

    /* ---- the order ---- */
    {
        int order_idx[B_MAX_VARS + B_MAX_FILES + 1];
        int norder_out = 0;
        if (bo->order) {
            size_t oi;
            if (bo->order_count != (size_t)b_nitems) {
                scratch_reset();
                scratch_puts("the order table "
                             "names ");
                scratch_putu(bo->order_count);
                scratch_puts(" entries but the "
                             "result on this disk "
                             "has ");
                scratch_putu((uint64_t)b_nitems);
                scratch_puts(": the order must "
                             "name every entry of "
                             "the result exactly "
                             "once - kept entries, "
                             "the unit, and files "
                             "being registered");
                dfail(TINYC_DEPLOY_E_ARG, g_scratch);
                return;
            }
            for (oi = 0; oi < bo->order_count; oi++) {
                int ix = item_of_ref(&bo->order[oi],
                                     &pi, unit_path);
                char what[80];
                if (ix < 0) {
                    ref_describe(&bo->order[oi],
                                 what, sizeof what);
                    scratch_reset();
                    scratch_puts("the order table "
                                 "names ");
                    scratch_puts(what);
                    scratch_puts(", which is not "
                                 "one of the "
                                 "entries that will "
                                 "exist on this "
                                 "disk: order only "
                                 "the result's "
                                 "entries (kept "
                                 "entries, the "
                                 "unit, files being "
                                 "registered)");
                    dfail(TINYC_DEPLOY_E_ARG,
                          g_scratch);
                    return;
                }
                if (b_items[ix].used) {
                    ref_describe(&bo->order[oi],
                                 what, sizeof what);
                    scratch_reset();
                    scratch_puts("the order table "
                                 "names ");
                    scratch_puts(what);
                    scratch_puts(" twice: every "
                                 "entry of the "
                                 "result appears "
                                 "exactly once");
                    dfail(TINYC_DEPLOY_E_ARG,
                          g_scratch);
                    return;
                }
                b_items[ix].used = 1;
                order_idx[norder_out++] = ix;
            }
        }
        /* the default */
        if (bo->default_entry) {
            int ix = item_of_ref(bo->default_entry,
                                 &pi, unit_path);
            char what[80];
            if (ix < 0) {
                ref_describe(bo->default_entry, what,
                             sizeof what);
                scratch_reset();
                scratch_puts("the default entry "
                             "names ");
                scratch_puts(what);
                scratch_puts(", which is not one "
                             "of the entries that "
                             "will exist on this "
                             "disk: name one of the "
                             "result's entries as "
                             "the default");
                dfail(TINYC_DEPLOY_E_ARG, g_scratch);
                return;
            }
            default_item = ix;
            if (bo->order && order_idx[0] != ix) {
                dfail(TINYC_DEPLOY_E_ARG,
                      "the default entry is not "
                      "the first entry of the "
                      "order table: the default is "
                      "the head of the order (that "
                      "is what the firmware boots) "
                      "- put the default first in "
                      "the order, or drop the "
                      "order and name only the "
                      "default");
                return;
            }
        }
        if (!bo->order) {
            /* default first, then the unit if it is
             * new, then the kept entries in their
             * previous relative order, the files
             * being registered last in keep order */
            int head = default_item >= 0 ? default_item
                       : -1;
            int unit_ix = -1, t;
            for (i = 0; i < b_nitems; i++)
                if (b_items[i].what == B_ITEM_UNIT)
                    unit_ix = i;
            if (head < 0)
                head = unit_ix;
            order_idx[norder_out++] = head;
            b_items[head].used = 1;
            if (unit_reg < 0 && unit_ix != head) {
                order_idx[norder_out++] = unit_ix;
                b_items[unit_ix].used = 1;
            }
            /* kept entries by previous position:
             * repeated min-extraction */
            for (;;) {
                int best = -1;
                for (i = 0; i < b_nitems; i++) {
                    int pos;
                    if (b_items[i].used)
                        continue;
                    if (b_items[i].what ==
                        B_ITEM_FILE)
                        continue;
                    pos = b_items[i].what == B_ITEM_REG
                              ? b_regs[b_items[i].reg]
                                    .order_pos
                          : unit_reg >= 0
                              ? b_regs[unit_reg]
                                    .order_pos
                              : -1;
                    if (best < 0) {
                        best = i;
                        continue;
                    }
                    {
                        int bpos =
                            b_items[best].what ==
                                    B_ITEM_REG
                                ? b_regs[b_items[best]
                                             .reg]
                                      .order_pos
                            : unit_reg >= 0
                                ? b_regs[unit_reg]
                                      .order_pos
                                : -1;
                        /* unordered (pos -1) goes
                         * after ordered ones;
                         * among unordered ones
                         * the lower number wins */
                        if (pos >= 0 && bpos < 0)
                            best = i;
                        else if (pos >= 0 &&
                                 pos < bpos)
                            best = i;
                        else if (pos < 0 && bpos < 0) {
                            uint32_t ni =
                                b_items[i].what ==
                                        B_ITEM_REG
                                    ? b_regs[
                                          b_items[i]
                                              .reg]
                                          .num
                                    : b_items[i].num;
                            uint32_t nb =
                                b_items[best].what ==
                                        B_ITEM_REG
                                    ? b_regs[
                                          b_items[best]
                                              .reg]
                                          .num
                                    : b_items[best]
                                          .num;
                            if (ni < nb)
                                best = i;
                        }
                    }
                }
                if (best < 0)
                    break;
                order_idx[norder_out++] = best;
                b_items[best].used = 1;
            }
            /* files in keep order */
            for (i = 0; i < b_nitems; i++) {
                if (b_items[i].used)
                    continue;
                order_idx[norder_out++] = i;
                b_items[i].used = 1;
            }
            (void)t;
        }

        /* ---- numbers for the new entries ---- */
        b_nhanded = 0;
        for (i = 0; i < b_nitems; i++) {
            if (b_items[i].num == 0xFFFFFFFFu) {
                b_items[i].num = alloc_num();
                if (g_failed)
                    return;
            }
        }

        /* ---- backups before any mutation ---- */
        if (n_dropped > 0 &&
            bo->disposition == TINYC_DEPLOY_BOOT_BACKUP) {
            if (!bo->vars->backup_write) {
                dfail(TINYC_DEPLOY_E_ARG,
                      "the disposition is BACKUP "
                      "and entries will be dropped, "
                      "but the variable callbacks "
                      "carry no backup_write: dropped "
                      "entries are backed up before "
                      "anything changes - supply "
                      "backup_write, or choose the "
                      "DELETE disposition");
                return;
            }
            for (k = 0; k < n_dropped; k++) {
                struct b_reg *r = &b_regs[dropped[k]];
                char name[9], bname[16];
                size_t sz = 0;
                uint32_t at = 0;
                int rc;
                boot_name(r->num, name);
                rc = var_read(name, blob + 24,
                              B_VAR_CAP, &sz, &at);
                if (g_failed)
                    return;
                if (rc != 0) {
                    scratch_reset();
                    scratch_puts("entry ");
                    scratch_puts(name);
                    scratch_puts(" vanished "
                                 "before it could "
                                 "be backed up: "
                                 "nothing was "
                                 "changed");
                    dfail(TINYC_DEPLOY_E_IO,
                          g_scratch);
                    return;
                }
                memcpy(blob, "TYCBK01\0", 8);
                wr16(blob + 8, (uint16_t)r->num);
                wr16(blob + 10, 0);
                wr32(blob + 12, at);
                wr32(blob + 16,
                     (uint32_t)r->order_pos);
                wr32(blob + 20, (uint32_t)sz);
                memcpy(bname, "BOOT", 4);
                memcpy(bname + 4, name + 4, 4);
                bname[8] = 0;
                if (bo->vars->backup_write(
                        bo->vars->ctx, bname, blob,
                        24 + sz) != 0) {
                    scratch_reset();
                    scratch_puts("the backup "
                                 "callback failed "
                                 "to store the "
                                 "backup of ");
                    scratch_puts(name);
                    scratch_puts(": nothing was "
                                 "changed");
                    dfail(TINYC_DEPLOY_E_IO,
                          g_scratch);
                    return;
                }
            }
        }

        /* ---- create the new entries, then delete
         * the dropped ones, then write the order:
         * the machine stays bootable at every
         * prefix of this sequence ---- */
        for (i = 0; i < b_nitems; i++) {
            struct b_item *it = &b_items[i];
            char name[9];
            size_t n;
            if (it->what == B_ITEM_REG)
                continue;       /* already exists */
            boot_name(it->num, name);
            if (it->what == B_ITEM_UNIT) {
                uint32_t at = unit_reg >= 0
                                  ? b_regs[unit_reg]
                                        .var_attrs
                                  : 7;
                n = build_load_option(b_varbuf,
                                      sizeof b_varbuf,
                                      unit_label, &pi,
                                      unit_path);
                if (!n) {
                    dfail(TINYC_DEPLOY_E_FORMAT,
                          "the unit's boot entry "
                          "does not fit this "
                          "library's variable "
                          "buffer");
                    return;
                }
                var_write(name, at, b_varbuf, n);
            } else {
                char lab[TINYC_DEPLOY_BOOT_LABEL_MAX];
                file_label(b_files[it->file], lab);
                n = build_load_option(b_varbuf,
                                      sizeof b_varbuf,
                                      lab, &pi,
                                      b_files[it->file]);
                if (!n) {
                    dfail(TINYC_DEPLOY_E_FORMAT,
                          "a boot entry being "
                          "registered does not "
                          "fit this library's "
                          "variable buffer");
                    return;
                }
                var_write(name, 7, b_varbuf, n);
            }
            if (g_failed)
                return;
        }
        for (k = 0; k < n_dropped; k++) {
            char name[9];
            boot_name(b_regs[dropped[k]].num, name);
            var_remove(name);
            if (g_failed)
                return;
        }
        /* the order: the result's entries in the
         * composed order, then the unmanaged
         * numbers in their previous relative order
         * (variables that no longer exist are
         * dropped) */
        {
            uint16_t final_order[B_MAX_ORDER];
            int nf = 0;
            for (i = 0; i < norder_out; i++) {
                if (nf >= B_MAX_ORDER) {
                    dfail(TINYC_DEPLOY_E_FORMAT,
                          "the resulting BootOrder "
                          "would hold more than "
                          "256 numbers: this "
                          "library writes at most "
                          "that many");
                    return;
                }
                final_order[nf++] =
                    (uint16_t)b_items[order_idx[i]]
                        .num;
            }
            for (i = 0; i < b_norder; i++) {
                uint32_t v = b_order[i];
                int in_final = 0, j;
                struct b_reg *r = 0;
                for (j = 0; j < nf; j++)
                    if (final_order[j] == v)
                        in_final = 1;
                if (in_final)
                    continue;
                for (j = 0; j < b_nregs; j++)
                    if (b_regs[j].num == v)
                        r = &b_regs[j];
                if (!r)
                    continue;   /* stale number */
                if (reg_on_part(r, &pi))
                    continue;   /* managed: it was
                                 * dropped */
                if (nf >= B_MAX_ORDER) {
                    dfail(TINYC_DEPLOY_E_FORMAT,
                          "the resulting BootOrder "
                          "would hold more than "
                          "256 numbers: this "
                          "library writes at most "
                          "that many");
                    return;
                }
                final_order[nf++] = (uint16_t)v;
            }
            {
                uint8_t obuf[2 * B_MAX_ORDER];
                for (i = 0; i < nf; i++)
                    wr16(obuf + 2 * i,
                         final_order[i]);
                var_write("BootOrder",
                          b_order_exists
                              ? b_order_attrs
                              : 7,
                          obuf, (size_t)(2 * nf));
                if (g_failed)
                    return;
            }
        }
    }
}

/* the BIOS settlement: the only boot fact is the
 * active flag, and the only boot option with a BIOS
 * meaning is default_partition */
static void boot_settle_bios(
    const struct tinyc_deploy_boot_options *bo)
{
    if (g_failed)
        return;
    if (bo->vars) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options carry firmware "
              "variable callbacks, but the firmware "
              "is BIOS, which has no variable store: "
              "BIOS keeps no boot entry list - drop "
              "the variable callbacks (the only BIOS "
              "boot option is default_partition)");
        return;
    }
    if (bo->keep || bo->order || bo->default_entry ||
        bo->unit_label) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options name boot entries "
              "(keep, order, default_entry or "
              "unit_label), but BIOS keeps no entry "
              "list: its only boot pointer is the "
              "MBR active flag - drop those fields "
              "(the only BIOS boot option is "
              "default_partition)");
        return;
    }
    if (bo->mode == TINYC_DEPLOY_BOOT_SINGLE) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options ask for a single "
              "boot entry, but BIOS has no entry "
              "list to reduce: every partition "
              "stays in the table - leave the mode "
              "at its default under BIOS");
        return;
    }
    if (bo->disposition == TINYC_DEPLOY_BOOT_DELETE) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot options set the DELETE "
              "disposition, but BIOS drops no "
              "entries - there is no entry list: "
              "leave the disposition at its "
              "default under BIOS");
        return;
    }
    if (bo->default_partition < 0 ||
        bo->default_partition > 4) {
        dfail(TINYC_DEPLOY_E_ARG,
              "default_partition must be 0 (leave "
              "the active flags alone) or a "
              "partition number 1..4");
        return;
    }
    if (bo->default_partition) {
        int i;
        for (i = 0; i < 4; i++) {
            uint8_t flag =
                (i == bo->default_partition - 1)
                    ? 0x80
                    : 0x00;
            tgt_wr(446 + i * 16, &flag, 1);
            if (g_failed)
                return;
        }
    }
}

static void boot_settle(
    int firmware, int policy, int partition,
    const struct tinyc_deploy_boot_options *bo)
{
    if (g_failed)
        return;
    if (firmware == TINYC_DEPLOY_BIOS) {
        boot_settle_bios(bo);
        return;
    }
    boot_apply_uefi(partition, policy, bo);
}

int tinyc_deploy_boot_apply(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_boot_options *o,
    char *err, size_t errcap)
{
    ctx_begin(io, err, errcap);
    if (!io || !io->target_read || !io->target_write ||
        !o) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot apply needs the io callbacks "
              "(target_read and target_write) and "
              "the boot options");
        return g_code;
    }
    boot_apply_uefi(0, o->unit_policy, o);
    return ctx_end();
}

/* ---- restore ---- */

int tinyc_deploy_boot_restore(
    const struct tinyc_deploy_vars *vars,
    const char *backup_name, uint32_t *boot_num_out,
    char *err, size_t errcap)
{
    static uint8_t blob[24 + B_VAR_CAP];
    size_t sz = 0, got;
    uint32_t num, attrs;
    int32_t pos;
    uint32_t vlen;
    char name[9];
    struct b_reg occ;
    int i;

    ctx_begin(0, err, errcap);
    if (!vars || !vars->var_get || !vars->var_set ||
        !vars->var_next || !vars->backup_read ||
        !backup_name || !boot_num_out) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the boot restore needs the variable "
              "callbacks (var_get, var_set, var_next "
              "and backup_read), a backup name and a "
              "number output");
        return g_code;
    }
    g_vars = vars;
    if (vars->backup_read(vars->ctx, backup_name, NULL,
                          &sz) != 0) {
        scratch_reset();
        scratch_puts("the backup callback reports "
                     "no backup named ");
        scratch_puts(backup_name);
        scratch_puts(": restore names a backup "
                     "written earlier under exactly "
                     "this name");
        dfail(TINYC_DEPLOY_E_IO, g_scratch);
        return g_code;
    }
    if (sz < 24 || sz > sizeof blob) {
        dfail(TINYC_DEPLOY_E_FORMAT,
              "the named backup is not a boot entry "
              "backup this library wrote (its size "
              "is outside the backup format's "
              "range)");
        return g_code;
    }
    got = sizeof blob;
    if (vars->backup_read(vars->ctx, backup_name,
                          blob, &got) != 0 ||
        got != sz) {
        dfail(TINYC_DEPLOY_E_IO,
              "the backup callback failed to read "
              "the named backup back");
        return g_code;
    }
    if (memcmp(blob, "TYCBK01\0", 8) != 0) {
        dfail(TINYC_DEPLOY_E_FORMAT,
              "the named backup does not start with "
              "this library's backup mark: it is not "
              "a boot entry backup");
        return g_code;
    }
    num = rd16(blob + 8);
    attrs = rd32(blob + 12);
    pos = (int32_t)rd32(blob + 16);
    vlen = rd32(blob + 20);
    if (24 + (size_t)vlen != sz) {
        dfail(TINYC_DEPLOY_E_FORMAT,
              "the named backup's length does not "
              "match its own header: the backup is "
              "torn");
        return g_code;
    }
    boot_name(num, name);
    enum_boot_vars();
    if (g_failed)
        return g_code;
    load_regs();
    if (g_failed)
        return g_code;
    if (num_exists(num)) {
        /* name the occupant */
        size_t osz = 0;
        uint32_t oat = 0;
        int rc;
        memset(&occ, 0, sizeof occ);
        occ.num = num;
        occ.order_pos = -1;
        rc = var_read(name, b_varbuf, sizeof b_varbuf,
                      &osz, &oat);
        if (g_failed)
            return g_code;
        if (rc == 0)
            parse_load_option(&occ, b_varbuf, osz);
        scratch_reset();
        scratch_puts("backup ");
        scratch_puts(backup_name);
        scratch_puts(" restores ");
        scratch_puts(name);
        scratch_puts(", but that number is taken");
        if (occ.valid && occ.label[0]) {
            scratch_puts(" by the entry \"");
            scratch_puts(occ.label);
            scratch_puts("\"");
        }
        scratch_puts(": delete or renumber the "
                     "occupying entry first - a "
                     "restore never overwrites a "
                     "live entry");
        dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
        return g_code;
    }
    for (i = 0; i < b_norder; i++)
        if (b_order[i] == num) {
            scratch_reset();
            scratch_puts("backup ");
            scratch_puts(backup_name);
            scratch_puts(" restores ");
            scratch_puts(name);
            scratch_puts(", which BootOrder "
                         "already names although "
                         "its variable is gone: the "
                         "store is inconsistent - "
                         "remove the stale number "
                         "from BootOrder first");
            dfail(TINYC_DEPLOY_E_FORMAT, g_scratch);
            return g_code;
        }
    var_write(name, attrs, blob + 24, vlen);
    if (g_failed)
        return g_code;
    /* back into the order at the recorded position
     * (past the end of a shorter order: at the end;
     * no recorded position: at the end) */
    {
        uint16_t no[B_MAX_ORDER + 1];
        int nn = 0, at = b_norder;
        if (pos >= 0 && pos < b_norder)
            at = pos;
        for (i = 0; i < b_norder; i++) {
            if (nn == at)
                no[nn++] = (uint16_t)num;
            no[nn++] = b_order[i];
        }
        if (nn == at)
            no[nn++] = (uint16_t)num;
        if (nn > B_MAX_ORDER) {
            dfail(TINYC_DEPLOY_E_FORMAT,
                  "BootOrder is full (256 numbers): "
                  "the restored entry was written "
                  "but could not be ordered - free a "
                  "number and order it with a "
                  "deployment");
            return g_code;
        }
        {
            uint8_t obuf[2 * (B_MAX_ORDER + 1)];
            for (i = 0; i < nn; i++)
                wr16(obuf + 2 * i, no[i]);
            var_write("BootOrder",
                      b_order_exists ? b_order_attrs
                                     : 7,
                      obuf, (size_t)(2 * nn));
            if (g_failed)
                return g_code;
        }
    }
    *boot_num_out = num;
    return g_failed ? g_code : TINYC_DEPLOY_OK;
}

/* ================= image construction ================= */

#define IMG_ALIGN      (2048ull * 512ull)  /* 1 MiB */
#define IMG_ESP_DFLT   (128ull * 1024 * 1024)
#define IMG_DATA_DFLT  (64ull * 1024 * 1024)
#define IMG_ESP_VOLID  0x54594331u  /* 'TYC1' */
#define IMG_DATA_VOLID 0x54594332u  /* 'TYC2' */

struct img_layout {
    uint64_t total;      /* whole image bytes */
    uint64_t esp_lba, esp_bytes;
    uint64_t data_lba, data_bytes;
};

static void img_layout_compute(
    const struct tinyc_deploy_image_options *o,
    struct img_layout *L)
{
    L->esp_bytes = o->esp_bytes ? o->esp_bytes
                                : IMG_ESP_DFLT;
    L->data_bytes = o->data_bytes ? o->data_bytes
                                  : IMG_DATA_DFLT;
    L->esp_lba = IMG_ALIGN / 512;
    L->data_lba = L->esp_lba + L->esp_bytes / 512;
    L->total = (L->data_lba + L->data_bytes / 512) * 512 +
               34ull * 512;
    /* the tail (backup entries + backup header) sits in
     * the final alignment block */
    L->total = (L->total + IMG_ALIGN - 1) / IMG_ALIGN *
               IMG_ALIGN;
}

static void img_validate_options(
    const struct tinyc_deploy_image_options *o)
{
    uint64_t esp = o->esp_bytes ? o->esp_bytes : IMG_ESP_DFLT;
    uint64_t data = o->data_bytes ? o->data_bytes
                                  : IMG_DATA_DFLT;
    size_t i;
    if (g_failed)
        return;
    if (o->arch != TINYC_DEPLOY_AARCH64 &&
        o->arch != TINYC_DEPLOY_X86_64) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the arch option must be "
              "TINYC_DEPLOY_AARCH64 or TINYC_DEPLOY_X86_64");
        return;
    }
    if (esp % IMG_ALIGN || esp < 16ull * 1024 * 1024) {
        dfail(TINYC_DEPLOY_E_ARG,
              "esp_bytes must be a whole number of MiB and "
              "at least 16 MiB (the ESP holds the stub, the "
              "payload and the service image)");
        return;
    }
    if (data % IMG_ALIGN || data < 8ull * 1024 * 1024) {
        dfail(TINYC_DEPLOY_E_ARG,
              "data_bytes must be a whole number of MiB "
              "and at least 8 MiB");
        return;
    }
    for (i = 0; i < o->seed_count; i++) {
        const char *n = o->seeds[i].name;
        size_t k, dot = (size_t)-1, blen, elen;
        int bad = 0;
        if (!n || !n[0])
            bad = 1;
        for (k = 0; n && n[k]; k++) {
            if (n[k] == '.') {
                if (dot != (size_t)-1)
                    bad = 1;    /* a second dot */
                dot = k;
            }
        }
        blen = (dot == (size_t)-1) ? k : dot;
        elen = (dot == (size_t)-1) ? 0 : k - dot - 1;
        if (blen < 1 || blen > 8 || elen > 3)
            bad = 1;
        if (bad) {
            scratch_reset();
            scratch_puts("seed name \"");
            scratch_puts(n ? n : "");
            scratch_puts("\" is not an 8.3 name: the data "
                         "partition is FAT, so seed names "
                         "are 8.3 (up to 8 characters, a "
                         "dot, up to 3)");
            dfail(TINYC_DEPLOY_E_ARG, g_scratch);
            return;
        }
    }
}

void tinyc_deploy_image_options_defaults(
    struct tinyc_deploy_image_options *o)
{
    o->arch = TINYC_DEPLOY_AARCH64;
    o->esp_bytes = 0;
    o->data_bytes = 0;
    o->seeds = 0;
    o->seed_count = 0;
}

int tinyc_deploy_image_size(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_image_options *o,
    uint64_t *bytes_out, char *err, size_t errcap)
{
    struct img_layout L;
    ctx_begin(io, err, errcap);
    if (!io || !o || !bytes_out) {
        dfail(TINYC_DEPLOY_E_ARG,
              "image_size needs the io callbacks, the "
              "options and an output pointer");
        return g_code;
    }
    img_validate_options(o);
    if (g_failed)
        return g_code;
    img_layout_compute(o, &L);
    *bytes_out = L.total;
    return TINYC_DEPLOY_OK;
}

/* one GPT partition entry */
static void gpt_entry(uint8_t e[128], const uint8_t type[16],
                      const char *guid_label, uint64_t first,
                      uint64_t last, const char *name)
{
    int i;
    memset(e, 0, 128);
    memcpy(e, type, 16);
    derive_guid(guid_label, e + 16);
    wr64(e + 32, first);
    wr64(e + 40, last);
    wr64(e + 48, 0); /* attributes */
    for (i = 0; name[i] && i < 36; i++) {
        e[56 + i * 2] = (uint8_t)name[i];
        e[56 + i * 2 + 1] = 0;
    }
}

static void gpt_write(const struct img_layout *L)
{
    /* standard type GUIDs, in GPT byte order */
    static const uint8_t ESP_TYPE[16] = {
        0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
        0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B
    };
    static const uint8_t BASIC_TYPE[16] = {
        0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
        0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7
    };
    uint8_t entries[128 * 128];
    uint8_t hdr[512];
    uint64_t total_secs = L->total / 512;
    uint32_t entries_crc;
    uint8_t disk_guid[16];

    if (g_failed)
        return;
    /* partition entries (primary at LBA 2, backup before
     * the last LBA) */
    memset(entries, 0, sizeof entries);
    gpt_entry(entries, ESP_TYPE, "tinyc-deploy-esp",
              L->esp_lba, L->esp_lba + L->esp_bytes / 512 - 1,
              "TINYC ESP");
    gpt_entry(entries + 128, BASIC_TYPE, "tinyc-deploy-data",
              L->data_lba,
              L->data_lba + L->data_bytes / 512 - 1,
              "TINYC DATA");
    entries_crc = crc32_of(entries, sizeof entries);
    derive_guid("tinyc-deploy-disk", disk_guid);

    /* protective MBR */
    memset(hdr, 0, 512);
    hdr[446 + 0] = 0x00;
    hdr[446 + 1] = 0x00;
    hdr[446 + 2] = 0x02;
    hdr[446 + 3] = 0x00;
    hdr[446 + 4] = 0xEE;
    hdr[446 + 5] = 0xFF;
    hdr[446 + 6] = 0xFF;
    hdr[446 + 7] = 0xFF;
    wr32(hdr + 446 + 8, 1);
    wr32(hdr + 446 + 12,
         total_secs - 1 > 0xFFFFFFFFull ? 0xFFFFFFFFu
                                        : (uint32_t)(total_secs - 1));
    hdr[510] = 0x55;
    hdr[511] = 0xAA;
    tgt_wr(0, hdr, 512);

    /* primary header at LBA 1 */
    memset(hdr, 0, 512);
    memcpy(hdr, "EFI PART", 8);
    wr32(hdr + 8, 0x00010000);        /* revision 1.0 */
    wr32(hdr + 12, 92);               /* header size */
    wr64(hdr + 24, 1);                /* current LBA */
    wr64(hdr + 32, total_secs - 1);   /* backup LBA */
    wr64(hdr + 40, 34);               /* first usable */
    wr64(hdr + 48, total_secs - 34);  /* last usable */
    memcpy(hdr + 56, disk_guid, 16);
    wr64(hdr + 72, 2);                /* entries LBA */
    wr32(hdr + 80, 128);              /* entry count */
    wr32(hdr + 84, 128);              /* entry size */
    wr32(hdr + 88, entries_crc);
    wr32(hdr + 16, crc32_of(hdr, 92));
    tgt_wr(512, hdr, 512);
    tgt_wr(2 * 512, entries, sizeof entries);

    /* backup: entries then header at the last LBA */
    tgt_wr((total_secs - 33) * 512, entries, sizeof entries);
    memset(hdr, 0, 512);
    memcpy(hdr, "EFI PART", 8);
    wr32(hdr + 8, 0x00010000);
    wr32(hdr + 12, 92);
    wr64(hdr + 24, total_secs - 1);
    wr64(hdr + 32, 1);
    wr64(hdr + 40, 34);
    wr64(hdr + 48, total_secs - 34);
    memcpy(hdr + 56, disk_guid, 16);
    wr64(hdr + 72, total_secs - 33);
    wr32(hdr + 80, 128);
    wr32(hdr + 84, 128);
    wr32(hdr + 88, entries_crc);
    wr32(hdr + 16, crc32_of(hdr, 92));
    tgt_wr((total_secs - 1) * 512, hdr, 512);
}

int tinyc_deploy_build_image(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_image_options *o,
    char *err, size_t errcap)
{
    struct img_layout L;
    uint64_t cap = 0, stub_size, payload_size, svc_size,
        plan_size;
    size_t i;

    ctx_begin(io, err, errcap);
    if (!io || !io->target_read || !io->target_write ||
        !io->target_size || !io->source_size ||
        !io->source_read) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the io callbacks are incomplete: "
              "target_read, target_write, target_size, "
              "source_size and source_read are all "
              "required to build an image");
        return ctx_end();
    }
    if (!o) {
        dfail(TINYC_DEPLOY_E_ARG, "options are required");
        return ctx_end();
    }
    img_validate_options(o);
    if (g_failed)
        return ctx_end();
    stub_size = src_size(TINYC_DEPLOY_SRC_STUB);
    payload_size = src_size(TINYC_DEPLOY_SRC_PAYLOAD);
    svc_size = src_size(TINYC_DEPLOY_SRC_SVCIMG);
    plan_size = src_size(TINYC_DEPLOY_SRC_PEERPLAN);
    if (g_failed)
        return ctx_end();
    if (stub_size == 0 || payload_size == 0) {
        dfail(TINYC_DEPLOY_E_ARG,
              "the stub and payload sources must both be "
              "non-empty to build an image");
        return ctx_end();
    }
    img_layout_compute(o, &L);
    if (io->target_size(io->ctx, &cap) != 0) {
        dfail(TINYC_DEPLOY_E_IO,
              "the target size callback failed");
        return ctx_end();
    }
    if (cap < L.total) {
        scratch_reset();
        scratch_puts("the image target offers ");
        scratch_putu(cap);
        scratch_puts(" bytes but this image needs ");
        scratch_putu(L.total);
        scratch_puts(": prepare a fresh target of at "
                     "least the size "
                     "tinyc_deploy_image_size() reports");
        dfail(TINYC_DEPLOY_E_SPACE, g_scratch);
        return ctx_end();
    }

    gpt_write(&L);
    if (g_failed)
        return ctx_end();

    /* ESP: format, then the unit in EFI/BOOT - the stub
     * at the fallback path, the rest beside it */
    g_vol_base = L.esp_lba * 512;
    g_vol_len = L.esp_bytes;
    format_fat16(L.esp_bytes, (uint32_t)L.esp_lba,
                 "TINYC ESP  ", IMG_ESP_VOLID);
    if (g_failed)
        return ctx_end();
    {
        uint32_t efi = open_dir(0, "EFI", 1);
        uint32_t boot;
        if (g_failed)
            return ctx_end();
        boot = open_dir(efi, "BOOT", 1);
        if (g_failed)
            return ctx_end();
        write_file_src(boot,
                       o->arch == TINYC_DEPLOY_AARCH64
                           ? "BOOTAA64.EFI"
                           : "BOOTX64.EFI",
                       TINYC_DEPLOY_SRC_STUB, stub_size, -1);
        write_file_src(boot, "payload.bin",
                       TINYC_DEPLOY_SRC_PAYLOAD, payload_size,
                       -1);
        if (svc_size)
            write_file_src(boot, "svcimg.bin",
                           TINYC_DEPLOY_SRC_SVCIMG, svc_size,
                           -1);
        if (plan_size)
            write_file_src(boot, "peerplan.bin",
                           TINYC_DEPLOY_SRC_PEERPLAN,
                           plan_size, -1);
        if (g_failed)
            return ctx_end();
    }

    /* data partition: format, then the seeds */
    g_vol_base = L.data_lba * 512;
    g_vol_len = L.data_bytes;
    format_fat16(L.data_bytes, (uint32_t)L.data_lba,
                 "TINYC DATA ", IMG_DATA_VOLID);
    if (g_failed)
        return ctx_end();
    for (i = 0; i < o->seed_count; i++) {
        const struct tinyc_deploy_seed *s = &o->seeds[i];
        if (s->is_dir) {
            open_dir(0, s->name, 1);
        } else {
            uint64_t sz = src_size(
                TINYC_DEPLOY_SRC_SEED0 + (int)i);
            if (g_failed)
                return ctx_end();
            write_file_src(0, s->name,
                           TINYC_DEPLOY_SRC_SEED0 + (int)i,
                           sz, (int64_t)s->mtime_unix);
        }
        if (g_failed)
            return ctx_end();
    }
    return ctx_end();
}

/* ================= convenience layer ================= */

int tinyc_deploy_partition_simple(
    struct tinyc_deploy_io *io, int firmware, int policy,
    int partition, char *err, size_t errcap)
{
    struct tinyc_deploy_partition_options o;
    tinyc_deploy_partition_options_defaults(&o);
    o.firmware = firmware;
    o.policy = policy;
    o.partition = partition;
    return tinyc_deploy_partition(io, &o, err, errcap);
}

int tinyc_deploy_image_simple(
    struct tinyc_deploy_io *io, int arch,
    char *err, size_t errcap)
{
    struct tinyc_deploy_image_options o;
    tinyc_deploy_image_options_defaults(&o);
    o.arch = arch;
    return tinyc_deploy_build_image(io, &o, err, errcap);
}
