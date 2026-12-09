/* testfs.c - a tiny flat file system over a RAM image,
 * implementing the file-service operations table
 * (tinycplat-stdio.h) for the stdio acceptance suite.
 *
 * TEST FIXTURE ONLY - see testfs.h.  The format ("TFS") is
 * this suite's own: a header block, a fixed directory of 16
 * entries with contiguous data extents, and a bump allocator.
 * It is deliberately small; the suite's host side builds the
 * initial image (gen_image.py) and verifies the final image
 * byte for byte, so the format is specified in exactly those
 * two places and here.
 *
 * Layout (block = 512 bytes, image = 64 blocks):
 *   block 0      header: magic "TINYCFS1", u32 total_blocks
 *                (@8), u32 next_free (bump pointer, in
 *                blocks, @12), u32 dir_entries (16, @16),
 *                u32 data_start (3, @20)
 *   blocks 1..2  directory: 16 entries x 64 bytes:
 *                char name[40], u8 type (0 free, 1 file,
 *                2 dir) @40, u8 pad[3], u32 start_block @44,
 *                u32 size @48, u32 cap_blocks @52,
 *                u64 mtime @56; an entry's ino is its
 *                index + 1, derived, not stored
 *   blocks 3..   data extents (contiguous per file)
 *
 * The namespace is flat (one root directory).  What the
 * format carries for stat: size, type, mtime, ino - the
 * carried mask says so, and atime / ctime / nlink are
 * reported as not carried.
 */

#include "testfs.h"
#include <errno.h>

#include "tfs_image.inc"

const unsigned testfs_image_size = TFS_IMAGE_SIZE;

#define TFS_BLOCK 512
#define TFS_ENTRIES 16
#define TFS_DIR_OFF 512
#define TFS_ENTRY_SIZE 64

static unsigned tfs_rd32(unsigned off)
{
    return (unsigned)testfs_image[off] |
           ((unsigned)testfs_image[off + 1] << 8) |
           ((unsigned)testfs_image[off + 2] << 16) |
           ((unsigned)testfs_image[off + 3] << 24);
}

static void tfs_wr32(unsigned off, unsigned v)
{
    testfs_image[off] = (unsigned char)v;
    testfs_image[off + 1] = (unsigned char)(v >> 8);
    testfs_image[off + 2] = (unsigned char)(v >> 16);
    testfs_image[off + 3] = (unsigned char)(v >> 24);
}

static unsigned long long tfs_rd64(unsigned off)
{
    return (unsigned long long)tfs_rd32(off) |
           ((unsigned long long)tfs_rd32(off + 4) << 32);
}

static void tfs_wr64(unsigned off, unsigned long long v)
{
    tfs_wr32(off, (unsigned)v);
    tfs_wr32(off + 4, (unsigned)(v >> 32));
}

static unsigned tfs_eoff(int idx)
{
    return TFS_DIR_OFF + (unsigned)idx * TFS_ENTRY_SIZE;
}

static int tfs_name_eq(int idx, const char *name)
{
    unsigned base = tfs_eoff(idx);
    int i;
    for (i = 0; i < 40; i++) {
        char a = (char)testfs_image[base + i];
        char b = name[i];
        if (a != b)
            return 0;
        if (!a)
            return 1;
    }
    return name[40] == 0;
}

/* normalise a path to a bare name: a leading '/' is stripped;
 * "" and "/" name the root.  Returns 1 for the root, 0 for a
 * name, -1 for a path this flat namespace cannot hold */
static int tfs_norm(const char *path, const char **name_out)
{
    const char *p = path;
    if (p[0] == '/')
        p++;
    if (p[0] == 0) {
        *name_out = p;
        return 1;
    }
    {
        const char *q = p;
        while (*q) {
            if (*q == '/')
                return -1;
            q++;
        }
    }
    *name_out = p;
    return 0;
}

static int tfs_find(const char *name)
{
    int i;
    for (i = 0; i < TFS_ENTRIES; i++) {
        if (testfs_image[tfs_eoff(i)] != 0 &&
            tfs_name_eq(i, name))
            return i;
    }
    return -1;
}

static int tfs_free_entry(void)
{
    int i;
    for (i = 0; i < TFS_ENTRIES; i++)
        if (testfs_image[tfs_eoff(i)] == 0)
            return i;
    return -1;
}

/* ------------------------------------------------------------------ */
/* handles                                                             */
/* ------------------------------------------------------------------ */

#define TFS_NHANDLES 6
struct tfs_handle {
    int used;
    int entry;
    unsigned long long cursor;
};
static struct tfs_handle tfs_handles[TFS_NHANDLES];

#define TFS_NDIRS 2
struct tfs_dir {
    int used;
    int next;                   /* next entry index to read */
};
static struct tfs_dir tfs_dirs[TFS_NDIRS];

static void *tfs_open(const char *path, unsigned flags, int *err)
{
    const char *name;
    int kind = tfs_norm(path, &name);
    int idx, i;
    struct tfs_handle *h = 0;

    if (kind != 0) {
        *err = kind == 1 ? EISDIR : ENOENT;
        return 0;
    }
    idx = tfs_find(name);
    if (idx < 0) {
        if (!(flags & TINYCPLAT_STDIO_FS_CREATE)) {
            *err = ENOENT;
            return 0;
        }
        idx = tfs_free_entry();
        if (idx < 0) {
            *err = ENOSPC;
            return 0;
        }
        {
            unsigned base = tfs_eoff(idx);
            unsigned j;
            for (j = 0; j < TFS_ENTRY_SIZE; j++)
                testfs_image[base + j] = 0;
            for (j = 0; name[j] && j < 39; j++)
                testfs_image[base + j] = (unsigned char)name[j];
            testfs_image[base + 40] = 1;    /* file */
            tfs_wr32(base + 44, tfs_rd32(12)); /* start = next_free */
            tfs_wr32(base + 48, 0);            /* size */
            tfs_wr32(base + 52, 0);            /* cap blocks */
            tfs_wr64(base + 56, 0);            /* mtime: no clock */
        }
    } else {
        if ((flags & (TINYCPLAT_STDIO_FS_CREATE |
                      TINYCPLAT_STDIO_FS_EXCL)) ==
            (TINYCPLAT_STDIO_FS_CREATE |
             TINYCPLAT_STDIO_FS_EXCL)) {
            *err = EEXIST;
            return 0;
        }
        if (testfs_image[tfs_eoff(idx) + 40] == 2) {
            *err = EISDIR;
            return 0;
        }
        if (flags & TINYCPLAT_STDIO_FS_TRUNC)
            tfs_wr32(tfs_eoff(idx) + 48, 0);
    }
    for (i = 0; i < TFS_NHANDLES; i++)
        if (!tfs_handles[i].used) {
            h = &tfs_handles[i];
            break;
        }
    if (!h) {
        *err = EMFILE;
        return 0;
    }
    h->used = 1;
    h->entry = idx;
    h->cursor = (flags & TINYCPLAT_STDIO_FS_APPEND)
                ? tfs_rd32(tfs_eoff(idx) + 48) : 0;
    return h;
}

static long tfs_read(void *vh, void *buf, unsigned long n)
{
    struct tfs_handle *h = (struct tfs_handle *)vh;
    unsigned base = tfs_eoff(h->entry);
    unsigned size = tfs_rd32(base + 48);
    unsigned start = tfs_rd32(base + 44);
    unsigned long avail, take, i;
    unsigned char *out = (unsigned char *)buf;
    if (h->cursor >= size)
        return 0;
    avail = size - (unsigned long)h->cursor;
    take = n < avail ? n : avail;
    for (i = 0; i < take; i++)
        out[i] = testfs_image[start * TFS_BLOCK +
                              (unsigned)h->cursor + i];
    h->cursor += take;
    return (long)take;
}

/* grow the entry's extent to hold `need` bytes; the new
 * extent comes from the bump pointer and the old one leaks
 * (a fixture-grade allocator, named as such) */
static int tfs_grow(int idx, unsigned need)
{
    unsigned base = tfs_eoff(idx);
    unsigned cap = tfs_rd32(base + 52);
    unsigned size = tfs_rd32(base + 48);
    unsigned start = tfs_rd32(base + 44);
    unsigned need_blocks = (need + TFS_BLOCK - 1) / TFS_BLOCK;
    unsigned newcap = cap ? cap : 1;
    unsigned next_free, i;
    while (newcap < need_blocks)
        newcap *= 2;
    if (newcap == cap)
        return 0;
    next_free = tfs_rd32(12);
    if (next_free + newcap > (unsigned)TFS_IMAGE_BLOCKS)
        return -1;
    for (i = 0; i < size; i++)
        testfs_image[(next_free * TFS_BLOCK) + i] =
            testfs_image[(start * TFS_BLOCK) + i];
    for (i = size; i < newcap * TFS_BLOCK; i++)
        testfs_image[(next_free * TFS_BLOCK) + i] = 0;
    tfs_wr32(base + 44, next_free);
    tfs_wr32(base + 52, newcap);
    tfs_wr32(12, next_free + newcap);
    return 0;
}

static long tfs_write(void *vh, const void *buf, unsigned long n)
{
    struct tfs_handle *h = (struct tfs_handle *)vh;
    unsigned base = tfs_eoff(h->entry);
    unsigned size = tfs_rd32(base + 48);
    unsigned start;
    unsigned long i;
    const unsigned char *in = (const unsigned char *)buf;
    if (h->cursor + n > 0xFFFFFFFFULL)
        return -1;
    if (tfs_grow(h->entry, (unsigned)(h->cursor + n)) != 0)
        return -1;
    start = tfs_rd32(base + 44);
    for (i = 0; i < n; i++)
        testfs_image[start * TFS_BLOCK + (unsigned)h->cursor + i] =
            in[i];
    h->cursor += n;
    if (h->cursor > size)
        tfs_wr32(base + 48, (unsigned)h->cursor);
    return (long)n;
}

static long long tfs_seek(void *vh, long long off, int whence)
{
    struct tfs_handle *h = (struct tfs_handle *)vh;
    unsigned size = tfs_rd32(tfs_eoff(h->entry) + 48);
    long long target;
    switch (whence) {
    case 0: target = off; break;
    case 1: target = (long long)h->cursor + off; break;
    case 2: target = (long long)size + off; break;
    default: return -1;
    }
    if (target < 0)
        return -1;
    h->cursor = (unsigned long long)target;
    return target;
}

static int tfs_close(void *vh)
{
    struct tfs_handle *h = (struct tfs_handle *)vh;
    h->used = 0;
    return 0;
}

static void tfs_fill_stat(int idx, struct tinycplat_stdio_stat *st)
{
    unsigned base = tfs_eoff(idx);
    st->carried = TINYCPLAT_STDIO_STAT_SIZE |
                  TINYCPLAT_STDIO_STAT_TYPE |
                  TINYCPLAT_STDIO_STAT_MTIME |
                  TINYCPLAT_STDIO_STAT_INO;
    st->size = tfs_rd32(base + 48);
    st->is_dir = testfs_image[base + 40] == 2;
    st->mtime = (long long)tfs_rd64(base + 56);
    st->atime = 0;
    st->ctime = 0;
    st->ino = (unsigned long long)(idx + 1);
    st->nlink = 0;
}

static int tfs_stat(const char *path, struct tinycplat_stdio_stat *st)
{
    const char *name;
    int kind = tfs_norm(path, &name);
    int idx;
    if (kind == 1) {
        st->carried = TINYCPLAT_STDIO_STAT_TYPE;
        st->size = 0;
        st->is_dir = 1;
        st->mtime = 0;
        st->atime = 0;
        st->ctime = 0;
        st->ino = 0;
        st->nlink = 0;
        return 0;
    }
    if (kind < 0)
        return ENOENT;
    idx = tfs_find(name);
    if (idx < 0)
        return ENOENT;
    tfs_fill_stat(idx, st);
    return 0;
}

static int tfs_fstat(void *vh, struct tinycplat_stdio_stat *st)
{
    struct tfs_handle *h = (struct tfs_handle *)vh;
    tfs_fill_stat(h->entry, st);
    return 0;
}

static void *tfs_opendir(const char *path, int *err)
{
    const char *name;
    int kind = tfs_norm(path, &name);
    int i;
    if (kind != 1) {
        *err = kind < 0 ? ENOENT : ENOTDIR;
        return 0;
    }
    for (i = 0; i < TFS_NDIRS; i++)
        if (!tfs_dirs[i].used) {
            tfs_dirs[i].used = 1;
            tfs_dirs[i].next = 0;
            return &tfs_dirs[i];
        }
    *err = EMFILE;
    return 0;
}

static int tfs_readdir(void *vd, struct tinycplat_stdio_dirent *de)
{
    struct tfs_dir *d = (struct tfs_dir *)vd;
    int i;
    for (i = d->next; i < TFS_ENTRIES; i++) {
        unsigned base = tfs_eoff(i);
        int j;
        if (testfs_image[base] == 0)
            continue;
        for (j = 0; j < 40; j++) {
            de->name[j] = (char)testfs_image[base + j];
            if (!de->name[j])
                break;
        }
        de->name[39] = 0;
        de->type = testfs_image[base + 40] == 2
                   ? TINYCPLAT_STDIO_DT_DIR
                   : TINYCPLAT_STDIO_DT_FILE;
        de->ino = (unsigned long long)(i + 1);
        de->cookie = i;
        d->next = i + 1;
        return 1;
    }
    return 0;
}

static long tfs_telldir(void *vd)
{
    struct tfs_dir *d = (struct tfs_dir *)vd;
    return d->next;
}

static int tfs_seekdir(void *vd, long cookie)
{
    struct tfs_dir *d = (struct tfs_dir *)vd;
    if (cookie < 0)
        cookie = 0;
    if (cookie > TFS_ENTRIES)
        cookie = TFS_ENTRIES;
    d->next = (int)cookie;
    return 0;
}

static void tfs_closedir(void *vd)
{
    struct tfs_dir *d = (struct tfs_dir *)vd;
    d->used = 0;
}

const struct tinycplat_stdio_fs_ops testfs_ops = {
    tfs_open, tfs_read, tfs_write, tfs_seek, tfs_close,
    tfs_stat, tfs_fstat,
    tfs_opendir, tfs_readdir, tfs_telldir, tfs_seekdir,
    tfs_closedir
};
