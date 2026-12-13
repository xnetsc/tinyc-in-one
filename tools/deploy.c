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

void tinyc_deploy_partition_options_defaults(
    struct tinyc_deploy_partition_options *o)
{
    o->firmware = TINYC_DEPLOY_UEFI;
    o->policy = TINYC_DEPLOY_OVERWRITE;
    o->partition = 1;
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
    return ctx_end();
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
