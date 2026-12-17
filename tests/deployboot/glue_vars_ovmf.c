/* glue_vars_ovmf.c - the variable callbacks over an
 * OVMF variable-store file.  See glue_vars.h for the
 * format notes.  Every mutation rewrites the whole
 * file: the store is a few megabytes and the suite
 * makes a handful of calls. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glue_vars.h"

#define VE_HDR 60        /* entry header bytes */
#define VE_LIVE 0x3F
#define VE_DEAD 0x3C

static uint16_t ve_rd16(const unsigned char *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t ve_rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void ve_wr16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void ve_wr32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static int ve_load(struct vars_ovmf_ctx *c)
{
    FILE *f;
    long n;
    /* the variable store header's signature is the
     * authenticated variable GUID
     * (AAF32C78-947B-439A-A180-2E144EC37792), not the
     * global variable GUID the entries use */
    static const unsigned char store_guid[16] = {
        0x78, 0x2C, 0xF3, 0xAA, 0x7B, 0x94, 0x9A, 0x43,
        0xA1, 0x80, 0x2E, 0x14, 0x4E, 0xC3, 0x77, 0x92
    };
    if (c->loaded)
        return 0;
    f = fopen(c->vars_path, "rb");
    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) {
        fclose(f);
        return -1;
    }
    c->store = malloc((size_t)n);
    if (!c->store) {
        fclose(f);
        return -1;
    }
    if (fread(c->store, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        return -1;
    }
    fclose(f);
    c->store_len = (size_t)n;
    /* the firmware volume header: "_FVH" at 40, its
     * length at 48; the variable store header follows
     * it (GUID, Size, Format, State, ...) */
    if (c->store_len < 0x100 ||
        memcmp(c->store + 40, "_FVH", 4) != 0)
        return -1;
    {
        size_t sh = ve_rd16(c->store + 48);
        uint32_t ssize;
        if (sh + 28 > c->store_len ||
            memcmp(c->store + sh, store_guid, 16) != 0)
            return -1;
        ssize = ve_rd32(c->store + sh + 16);
        c->entries_off = sh + 28;
        c->store_end = sh + ssize;
        if (c->store_end > c->store_len)
            return -1;
    }
    c->loaded = 1;
    return 0;
}

static int ve_flush(struct vars_ovmf_ctx *c)
{
    FILE *f = fopen(c->vars_path, "wb");
    if (!f)
        return -1;
    if (fwrite(c->store, 1, c->store_len, f) !=
        c->store_len) {
        fclose(f);
        return -1;
    }
    if (fclose(f) != 0)
        return -1;
    return 0;
}

/* one entry's geometry; returns 0 when off does not
 * start an entry (free space) */
static int ve_entry(struct vars_ovmf_ctx *c, size_t off,
                    size_t *total, uint32_t *nsize,
                    uint32_t *dsize)
{
    const unsigned char *e;
    if (off + VE_HDR > c->store_end)
        return 0;
    e = c->store + off;
    if (ve_rd16(e) != 0x55AA)
        return 0;
    *nsize = ve_rd32(e + 36);
    *dsize = ve_rd32(e + 40);
    *total = (VE_HDR + *nsize + *dsize + 3) & ~(size_t)3;
    if (off + *total > c->store_end)
        return 0;
    return 1;
}

/* name equality: the stored UCS-2 name against the
 * ASCII name the library passes */
static int ve_name_eq(const unsigned char *e,
                      uint32_t nsize, const char *name)
{
    size_t i, want = strlen(name);
    if (nsize != (want + 1) * 2)
        return 0;
    for (i = 0; i < want; i++)
        if (e[VE_HDR + 2 * i] != (unsigned char)name[i] ||
            e[VE_HDR + 2 * i + 1] != 0)
            return 0;
    return e[VE_HDR + 2 * want] == 0 &&
           e[VE_HDR + 2 * want + 1] == 0;
}

/* find the live entry for (guid, name): offset or -1 */
static long ve_find(struct vars_ovmf_ctx *c,
                    const uint8_t guid[16],
                    const char *name)
{
    size_t off = c->entries_off;
    long found = -1;
    for (;;) {
        size_t total;
        uint32_t ns, ds;
        const unsigned char *e;
        if (!ve_entry(c, off, &total, &ns, &ds))
            break;
        e = c->store + off;
        if (e[2] == VE_LIVE &&
            memcmp(e + 44, guid, 16) == 0 &&
            ve_name_eq(e, ns, name))
            found = (long)off;   /* the last live one
                                  * is the current one */
        off += total;
    }
    return found;
}

static int ve_get(void *ctx, const uint8_t guid[16],
                  const char *name, uint32_t *attrs_out,
                  void *buf, size_t *size_io)
{
    struct vars_ovmf_ctx *c = ctx;
    long off;
    const unsigned char *e;
    uint32_t ds;
    if (ve_load(c) != 0)
        return -1;
    off = ve_find(c, guid, name);
    if (off < 0)
        return 1;
    e = c->store + off;
    ds = ve_rd32(e + 40);
    if (attrs_out)
        *attrs_out = ve_rd32(e + 4);
    if (!buf) {
        *size_io = ds;
        return 0;
    }
    if (*size_io < ds) {
        *size_io = ds;
        return -1;
    }
    memcpy(buf, e + VE_HDR + ve_rd32(e + 36), ds);
    *size_io = ds;
    return 0;
}

static int ve_set(void *ctx, const uint8_t guid[16],
                  const char *name, uint32_t attrs,
                  const void *buf, size_t size)
{
    struct vars_ovmf_ctx *c = ctx;
    long old;
    size_t off, total, nsize, need;
    unsigned char *e;
    size_t i;
    if (ve_load(c) != 0)
        return -1;
    old = ve_find(c, guid, name);
    if (old >= 0)
        c->store[old + 2] = VE_DEAD;
    /* the append point: the first offset that does not
     * start an entry */
    off = c->entries_off;
    for (;;) {
        size_t t;
        uint32_t ns, ds;
        if (!ve_entry(c, off, &t, &ns, &ds))
            break;
        off += t;
    }
    nsize = (strlen(name) + 1) * 2;
    need = (VE_HDR + nsize + size + 3) & ~(size_t)3;
    if (off + need > c->store_end)
        return -1;
    e = c->store + off;
    total = need;
    memset(e, 0xFF, total);
    ve_wr16(e, 0x55AA);
    e[2] = VE_LIVE;
    e[3] = 0;
    ve_wr32(e + 4, attrs);
    /* MonotonicCount (8) and TimeStamp (16) stay zero,
     * PubKeyIndex (32) zero: the offline-editor shape */
    ve_wr32(e + 36, (uint32_t)nsize);
    ve_wr32(e + 40, (uint32_t)size);
    memcpy(e + 44, guid, 16);
    for (i = 0; name[i]; i++) {
        e[VE_HDR + 2 * i] = (unsigned char)name[i];
        e[VE_HDR + 2 * i + 1] = 0;
    }
    e[VE_HDR + 2 * i] = 0;
    e[VE_HDR + 2 * i + 1] = 0;
    if (size)
        memcpy(e + VE_HDR + nsize, buf, size);
    return ve_flush(c);
}

static int ve_delete(void *ctx, const uint8_t guid[16],
                     const char *name)
{
    struct vars_ovmf_ctx *c = ctx;
    long off;
    if (ve_load(c) != 0)
        return -1;
    off = ve_find(c, guid, name);
    if (off < 0)
        return 1;
    c->store[off + 2] = VE_DEAD;
    return ve_flush(c);
}

static int ve_next(void *ctx, const uint8_t guid[16],
                   char *name, size_t cap)
{
    struct vars_ovmf_ctx *c = ctx;
    size_t off;
    int past = (name[0] == 0);
    if (ve_load(c) != 0)
        return -1;
    off = c->entries_off;
    for (;;) {
        size_t total;
        uint32_t ns, ds, i;
        const unsigned char *e;
        char cur[64];
        if (!ve_entry(c, off, &total, &ns, &ds))
            break;
        e = c->store + off;
        off += total;
        if (e[2] != VE_LIVE ||
            memcmp(e + 44, guid, 16) != 0)
            continue;
        if (ns / 2 >= sizeof cur)
            continue;
        for (i = 0; i < ns / 2; i++) {
            uint16_t ch = ve_rd16(e + VE_HDR + 2 * i);
            cur[i] = ch < 0x80 ? (char)ch : '?';
        }
        cur[ns / 2] = 0;   /* the stored name's own
                            * NUL ends the string */
        if (!past) {
            if (strcmp(cur, name) == 0)
                past = 1;
            continue;
        }
        if (strlen(cur) + 1 > cap)
            return -1;
        strcpy(name, cur);
        return 0;
    }
    return 1;
}

static int ve_backup_path(struct vars_ovmf_ctx *c,
                          const char *name, char *out,
                          size_t cap)
{
    size_t a = strlen(c->backup_dir), b = strlen(name);
    if (a + 1 + b + 1 > cap)
        return -1;
    memcpy(out, c->backup_dir, a);
    out[a] = '/';
    memcpy(out + a + 1, name, b + 1);
    return 0;
}

static int ve_backup_write(void *ctx, const char *name,
                           const void *buf,
                           size_t size)
{
    struct vars_ovmf_ctx *c = ctx;
    char path[1024];
    FILE *f;
    if (ve_backup_path(c, name, path, sizeof path) != 0)
        return -1;
    f = fopen(path, "wb");
    if (!f)
        return -1;
    if (size && fwrite(buf, 1, size, f) != size) {
        fclose(f);
        return -1;
    }
    return fclose(f) == 0 ? 0 : -1;
}

static int ve_backup_read(void *ctx, const char *name,
                          void *buf, size_t *size_io)
{
    struct vars_ovmf_ctx *c = ctx;
    char path[1024];
    FILE *f;
    long n;
    if (ve_backup_path(c, name, path, sizeof path) != 0)
        return -1;
    f = fopen(path, "rb");
    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) {
        fclose(f);
        return -1;
    }
    if (!buf) {
        *size_io = (size_t)n;
        fclose(f);
        return 0;
    }
    if (*size_io < (size_t)n) {
        *size_io = (size_t)n;
        fclose(f);
        return -1;
    }
    if (n && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        return -1;
    }
    fclose(f);
    *size_io = (size_t)n;
    return 0;
}

void glue_vars_fill(struct vars_ovmf_ctx *c,
                    struct tinyc_deploy_vars *v)
{
    memset(v, 0, sizeof *v);
    v->ctx = c;
    v->var_get = ve_get;
    v->var_set = ve_set;
    v->var_delete = ve_delete;
    v->var_next = ve_next;
    v->backup_write = ve_backup_write;
    v->backup_read = ve_backup_read;
}
