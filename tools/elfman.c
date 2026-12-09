/* elfman.c - implementation of tinycelfman.h.
 *
 * One portable C text: no OS calls (no file, disk or
 * directory operation appears here - the undefined-symbol
 * list of this object is part of the round's evidence),
 * no platform conditional compilation.  All input bytes
 * arrive through the caller's callbacks; the only libc
 * surface used is memory, string and formatting helpers.
 * SHA-384 is the tree's one shared implementation
 * (tinycsha384.c), the same source the checker verifies
 * with - three consumers, one place to be wrong.
 */
#include "tinycelfman.h"
#include "tinycsha384.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------ */
/* small helpers                                          */
/* ------------------------------------------------------ */

static void set_err(char *err, size_t errcap, const char *fmt, ...)
{
    va_list ap;
    if (!err || errcap == 0)
        return;
    va_start(ap, fmt);
    vsnprintf(err, errcap, fmt, ap);
    va_end(ap);
}

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p)
        memcpy(p, s, n);
    return p;
}

/* growable string for the searched-paths record */
struct strbuf {
    char *buf;
    size_t len, cap;
};

static int sb_add(struct strbuf *sb, const char *s)
{
    size_t n = strlen(s);
    if (sb->len + n + 1 > sb->cap) {
        size_t nc = sb->cap ? sb->cap * 2 : 256;
        char *nb;
        while (nc < sb->len + n + 1)
            nc *= 2;
        nb = (char *)realloc(sb->buf, nc);
        if (!nb)
            return -1;
        sb->buf = nb;
        sb->cap = nc;
    }
    memcpy(sb->buf + sb->len, s, n + 1);
    sb->len += n;
    return 0;
}

static int sb_addf(struct strbuf *sb, const char *fmt, ...)
{
    char tmp[2200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    return sb_add(sb, tmp);
}

static void sb_free(struct strbuf *sb)
{
    free(sb->buf);
    sb->buf = NULL;
    sb->len = sb->cap = 0;
}

/* ------------------------------------------------------ */
/* target-space path handling (pure text)                 */
/* ------------------------------------------------------ */

/* Lexical normalisation: collapse "." and empty
 * components, resolve ".." against earlier components
 * (kept when a relative path has nothing to pop).
 * Returns a malloc'd string or NULL. */
static char *path_normalize(const char *in)
{
    size_t n = strlen(in), i, top = 0;
    int absolute = (in[0] == '/');
    char *work = xstrdup(in);
    char **comp = (char **)malloc((n / 2 + 2) * sizeof(char *));
    char *out, *w;
    size_t outcap;
    if (!work || !comp) {
        free(work);
        free(comp);
        return NULL;
    }
    /* split in place */
    {
        char *p = work;
        while (*p) {
            char *start;
            while (*p == '/')
                p++;
            if (!*p)
                break;
            start = p;
            while (*p && *p != '/')
                p++;
            if (*p)
                *p++ = '\0';
            if (!strcmp(start, "."))
                continue;
            if (!strcmp(start, "..")) {
                if (top > 0 && strcmp(comp[top - 1], ".."))
                    top--;
                else if (!absolute)
                    comp[top++] = start;
                continue;
            }
            comp[top++] = start;
        }
    }
    outcap = n + 3;
    out = (char *)malloc(outcap);
    if (!out) {
        free(work);
        free(comp);
        return NULL;
    }
    w = out;
    if (absolute)
        *w++ = '/';
    for (i = 0; i < top; i++) {
        size_t cl = strlen(comp[i]);
        if (w != out && w[-1] != '/')
            *w++ = '/';
        memcpy(w, comp[i], cl);
        w += cl;
    }
    if (w == out) {
        if (absolute)
            *w++ = '/';
        else
            *w++ = '.';
    }
    *w = '\0';
    free(work);
    free(comp);
    return out;
}

/* directory part of a path (malloc'd; "." when none,
 * "/" for a root-level name) */
static char *path_dirname(const char *path)
{
    const char *slash = strrchr(path, '/');
    char *out;
    size_t n;
    if (!slash)
        return xstrdup(".");
    if (slash == path)
        return xstrdup("/");
    n = (size_t)(slash - path);
    out = (char *)malloc(n + 1);
    if (!out)
        return NULL;
    memcpy(out, path, n);
    out[n] = '\0';
    return out;
}

/* join dir + name and normalise (malloc'd) */
static char *path_join(const char *dir, const char *name)
{
    char *raw, *out;
    size_t dl, nl;
    if (name[0] == '/')
        return path_normalize(name);
    dl = strlen(dir);
    nl = strlen(name);
    raw = (char *)malloc(dl + 1 + nl + 1);
    if (!raw)
        return NULL;
    memcpy(raw, dir, dl);
    raw[dl] = '/';
    memcpy(raw + dl + 1, name, nl + 1);
    out = path_normalize(raw);
    free(raw);
    return out;
}

/* $ORIGIN / $LIB / $PLATFORM expansion.  origin is the
 * directory of the object the string belongs to.  Other
 * $ sequences are copied literally.  malloc'd result. */
static char *expand_tokens(const char *in, const char *origin,
                           const struct tinyc_elfman_options *o)
{
    struct strbuf sb;
    const char *p = in;
    sb.buf = NULL;
    sb.len = sb.cap = 0;
    while (*p) {
        if (*p != '$') {
            char one[2];
            one[0] = *p++;
            one[1] = '\0';
            if (sb_add(&sb, one) != 0)
                goto oom;
            continue;
        }
        {
            const char *q = p + 1, *name_beg, *name_end, *rep = NULL;
            char name[32];
            size_t nl;
            int braced = 0;
            if (*q == '{') {
                braced = 1;
                name_beg = q + 1;
                name_end = name_beg;
                while (*name_end && *name_end != '}')
                    name_end++;
                if (!*name_end) {
                    /* unterminated: copy the rest literally */
                    if (sb_add(&sb, p) != 0)
                        goto oom;
                    p += strlen(p);
                    break;
                }
                q = name_end + 1;
            } else {
                name_beg = q;
                name_end = q;
                while ((*name_end >= 'A' && *name_end <= 'Z') ||
                       (*name_end >= 'a' && *name_end <= 'z') ||
                       (*name_end >= '0' && *name_end <= '9') ||
                       *name_end == '_')
                    name_end++;
                q = name_end;
            }
            nl = (size_t)(name_end - name_beg);
            if (nl == 0 || nl >= sizeof name) {
                /* not a token: copy '$' and move on */
                if (sb_add(&sb, "$") != 0)
                    goto oom;
                p++;
                continue;
            }
            memcpy(name, name_beg, nl);
            name[nl] = '\0';
            if (!strcmp(name, "ORIGIN"))
                rep = origin;
            else if (!strcmp(name, "LIB"))
                rep = o->lib_token ? o->lib_token : "lib";
            else if (!strcmp(name, "PLATFORM"))
                rep = o->platform_token ? o->platform_token : "";
            if (rep) {
                if (sb_add(&sb, rep) != 0)
                    goto oom;
            } else {
                /* unknown token: literal, braces and all */
                char hold = *q;
                *(char *)q = '\0';
                if (sb_add(&sb, p) != 0) {
                    *(char *)q = hold;
                    goto oom;
                }
                *(char *)q = hold;
                (void)braced;
            }
            p = q;
        }
    }
    if (!sb.buf)
        return xstrdup("");
    return sb.buf;
oom:
    sb_free(&sb);
    return NULL;
}

/* ------------------------------------------------------ */
/* ELF parsing over the callbacks                         */
/* ------------------------------------------------------ */

struct reader {
    struct tinyc_elfman_io *io;
    const char *path;
};

static int read_exact(struct reader *r, uint64_t off, void *buf,
                      size_t n, char *err, size_t errcap)
{
    if (n == 0)
        return TINYC_ELFMAN_OK;
    if (r->io->file_read(r->io->ctx, r->path, off, buf, n) != 0) {
        set_err(err, errcap,
                "cannot read '%s' at offset %llu (%zu bytes) "
                "through the file_read callback",
                r->path, (unsigned long long)off, n);
        return TINYC_ELFMAN_E_IO;
    }
    return TINYC_ELFMAN_OK;
}

static uint16_t rd16(const uint8_t *p, int le)
{
    if (le)
        return (uint16_t)(p[0] | (p[1] << 8));
    return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t rd32(const uint8_t *p, int le)
{
    if (le)
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
               ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t rd64(const uint8_t *p, int le)
{
    uint64_t v = 0;
    int i;
    if (le) {
        for (i = 7; i >= 0; i--)
            v = (v << 8) | p[i];
    } else {
        for (i = 0; i < 8; i++)
            v = (v << 8) | p[i];
    }
    return v;
}

/* one PT_LOAD segment, for vaddr -> offset mapping */
struct seg {
    uint64_t vaddr, offset, filesz;
};

#define MAX_SEGS 256
#define MAX_PHDR_BYTES (4u * 1024u * 1024u)
#define MAX_STRTAB_BYTES (16u * 1024u * 1024u)

static int parse_elf(struct tinyc_elfman_io *io, const char *path,
                     struct tinyc_elfman_object *out,
                     char *err, size_t errcap)
{
    struct reader r;
    uint8_t eh[64];
    int is64, le, rc, i;
    uint64_t phoff = 0, dynoff = 0, dynsz = 0;
    uint32_t phentsize = 0, phnum = 0;
    uint8_t *ph = NULL;
    uint64_t phbytes;
    struct seg segs[MAX_SEGS];
    int nsegs = 0;
    char interp[TINYC_ELFMAN_PATH_MAX];
    interp[0] = '\0';

    r.io = io;
    r.path = path;
    memset(out, 0, sizeof *out);

    rc = read_exact(&r, 0, eh, 16, err, errcap);
    if (rc)
        return rc;
    if (eh[0] != 0x7f || eh[1] != 'E' || eh[2] != 'L' || eh[3] != 'F') {
        set_err(err, errcap,
                "'%s' is not an ELF file (bad magic); this surface "
                "walks ELF objects only", path);
        return TINYC_ELFMAN_E_FORMAT;
    }
    if (eh[4] == 1)
        is64 = 0;
    else if (eh[4] == 2)
        is64 = 1;
    else {
        set_err(err, errcap,
                "'%s' has ELF class %d; expected 1 (32-bit) or "
                "2 (64-bit)", path, eh[4]);
        return TINYC_ELFMAN_E_FORMAT;
    }
    if (eh[5] == 1)
        le = 1;
    else if (eh[5] == 2)
        le = 0;
    else {
        set_err(err, errcap,
                "'%s' has ELF data encoding %d; expected 1 "
                "(little endian) or 2 (big endian)", path, eh[5]);
        return TINYC_ELFMAN_E_FORMAT;
    }
    out->elf_class = is64 ? 64 : 32;
    out->little_endian = le;

    rc = read_exact(&r, 0, eh, is64 ? 64 : 52, err, errcap);
    if (rc)
        return rc;
    if (is64) {
        phoff = rd64(eh + 32, le);
        phentsize = rd16(eh + 54, le);
        phnum = rd16(eh + 56, le);
    } else {
        phoff = rd32(eh + 28, le);
        phentsize = rd16(eh + 42, le);
        phnum = rd16(eh + 44, le);
    }
    if (phnum == 0) {
        /* no program headers: a relocatable or header-only
         * object has no load closure */
        out->has_dynamic = 0;
        return TINYC_ELFMAN_OK;
    }
    if (phnum >= 0xffff) {
        set_err(err, errcap,
                "'%s' uses extended program-header numbering, "
                "which this surface does not walk", path);
        return TINYC_ELFMAN_E_FORMAT;
    }
    if (phentsize < (is64 ? 56u : 32u)) {
        set_err(err, errcap,
                "'%s' has program header entry size %u, smaller "
                "than an ELF%u program header", path, phentsize,
                is64 ? 64 : 32);
        return TINYC_ELFMAN_E_FORMAT;
    }
    phbytes = (uint64_t)phentsize * phnum;
    if (phbytes > MAX_PHDR_BYTES) {
        set_err(err, errcap,
                "'%s' has %llu bytes of program headers; the "
                "surface cap is %u", path,
                (unsigned long long)phbytes, MAX_PHDR_BYTES);
        return TINYC_ELFMAN_E_LIMIT;
    }
    ph = (uint8_t *)malloc((size_t)phbytes);
    if (!ph)
        return TINYC_ELFMAN_E_NOMEM;
    rc = read_exact(&r, phoff, ph, (size_t)phbytes, err, errcap);
    if (rc)
        goto out_free;

    for (i = 0; i < (int)phnum; i++) {
        const uint8_t *p = ph + (size_t)i * phentsize;
        uint32_t p_type;
        uint64_t p_offset, p_vaddr, p_filesz;
        if (is64) {
            p_type = rd32(p, le);
            p_offset = rd64(p + 8, le);
            p_vaddr = rd64(p + 16, le);
            p_filesz = rd64(p + 32, le);
        } else {
            p_type = rd32(p, le);
            p_offset = rd32(p + 4, le);
            p_vaddr = rd32(p + 8, le);
            p_filesz = rd32(p + 16, le);
        }
        if (p_type == 1) { /* PT_LOAD */
            if (nsegs < MAX_SEGS) {
                segs[nsegs].vaddr = p_vaddr;
                segs[nsegs].offset = p_offset;
                segs[nsegs].filesz = p_filesz;
                nsegs++;
            }
        } else if (p_type == 3) { /* PT_INTERP */
            size_t want = (size_t)p_filesz;
            if (p_filesz >= (uint64_t)sizeof interp) {
                set_err(err, errcap,
                        "'%s' has an interpreter path of %llu "
                        "bytes; the surface cap is %d", path,
                        (unsigned long long)p_filesz,
                        TINYC_ELFMAN_PATH_MAX - 1);
                rc = TINYC_ELFMAN_E_LIMIT;
                goto out_free;
            }
            rc = read_exact(&r, p_offset, interp, want, err, errcap);
            if (rc)
                goto out_free;
            interp[want] = '\0';
            if (want > 0 && memchr(interp, '\0', want) == NULL) {
                set_err(err, errcap,
                        "'%s' has an unterminated PT_INTERP "
                        "string", path);
                rc = TINYC_ELFMAN_E_FORMAT;
                goto out_free;
            }
        } else if (p_type == 2) { /* PT_DYNAMIC */
            dynoff = p_offset;
            dynsz = p_filesz;
        }
    }
    snprintf(out->interp, sizeof out->interp, "%s", interp);
    if (!dynsz) {
        out->has_dynamic = 0;
        rc = TINYC_ELFMAN_OK;
        goto out_free;
    }
    out->has_dynamic = 1;

    /* dynamic section */
    {
        size_t dynent = is64 ? 16 : 8;
        uint64_t nent = dynsz / dynent, k;
        uint8_t *dyn = NULL;
        uint64_t strtab_addr = 0, strsz = 0;
        int64_t rpath_off = -1, runpath_off = -1;
        uint64_t needed_offs[TINYC_ELFMAN_MAX_NEEDED];
        size_t n_needed = 0;
        int have_strtab = 0;

        if (dynsz > MAX_STRTAB_BYTES * 4) {
            set_err(err, errcap,
                    "'%s' has an implausibly large dynamic "
                    "section (%llu bytes)", path,
                    (unsigned long long)dynsz);
            rc = TINYC_ELFMAN_E_FORMAT;
            goto out_free;
        }
        dyn = (uint8_t *)malloc((size_t)dynsz);
        if (!dyn) {
            rc = TINYC_ELFMAN_E_NOMEM;
            goto out_free;
        }
        rc = read_exact(&r, dynoff, dyn, (size_t)dynsz, err, errcap);
        if (rc) {
            free(dyn);
            goto out_free;
        }
        for (k = 0; k < nent; k++) {
            const uint8_t *d = dyn + (size_t)k * dynent;
            int64_t tag;
            uint64_t val;
            if (is64) {
                tag = (int64_t)rd64(d, le);
                val = rd64(d + 8, le);
            } else {
                tag = (int32_t)rd32(d, le);
                val = rd32(d + 4, le);
            }
            if (tag == 0)
                break;
            switch (tag) {
            case 1: /* DT_NEEDED */
                if (n_needed >= TINYC_ELFMAN_MAX_NEEDED) {
                    set_err(err, errcap,
                            "'%s' has more than %d DT_NEEDED "
                            "entries; the surface cap is %d - "
                            "split the object or raise the cap "
                            "in tinycelfman.h", path,
                            TINYC_ELFMAN_MAX_NEEDED,
                            TINYC_ELFMAN_MAX_NEEDED);
                    free(dyn);
                    rc = TINYC_ELFMAN_E_LIMIT;
                    goto out_free;
                }
                needed_offs[n_needed++] = val;
                break;
            case 5: /* DT_STRTAB */
                strtab_addr = val;
                have_strtab = 1;
                break;
            case 10: /* DT_STRSZ */
                strsz = val;
                break;
            case 15: /* DT_RPATH */
                rpath_off = (int64_t)val;
                break;
            case 29: /* DT_RUNPATH */
                runpath_off = (int64_t)val;
                break;
            default:
                break;
            }
        }
        free(dyn);
        if (!have_strtab || strsz == 0) {
            if (n_needed || rpath_off >= 0 || runpath_off >= 0) {
                set_err(err, errcap,
                        "'%s' has dynamic string references but "
                        "no DT_STRTAB/DT_STRSZ", path);
                rc = TINYC_ELFMAN_E_FORMAT;
                goto out_free;
            }
            rc = TINYC_ELFMAN_OK;
            goto out_free;
        }
        if (strsz > MAX_STRTAB_BYTES) {
            set_err(err, errcap,
                    "'%s' has a dynamic string table of %llu "
                    "bytes; the surface cap is %u", path,
                    (unsigned long long)strsz, MAX_STRTAB_BYTES);
            rc = TINYC_ELFMAN_E_LIMIT;
            goto out_free;
        }
        /* map the string table vaddr to a file offset */
        {
            uint64_t stoff = strtab_addr; /* identity fallback */
            int mapped = 0;
            char *strtab;
            for (i = 0; i < nsegs; i++) {
                if (strtab_addr >= segs[i].vaddr &&
                    strtab_addr < segs[i].vaddr + segs[i].filesz) {
                    stoff = segs[i].offset +
                            (strtab_addr - segs[i].vaddr);
                    mapped = 1;
                    break;
                }
            }
            (void)mapped;
            strtab = (char *)malloc((size_t)strsz + 1);
            if (!strtab) {
                rc = TINYC_ELFMAN_E_NOMEM;
                goto out_free;
            }
            rc = read_exact(&r, stoff, strtab, (size_t)strsz,
                            err, errcap);
            if (rc) {
                free(strtab);
                goto out_free;
            }
            strtab[strsz] = '\0';
#define GETSTR(dst, off, what)                                     \
            do {                                                   \
                uint64_t o_ = (uint64_t)(off);                     \
                const char *s_;                                    \
                if (o_ >= strsz) {                                 \
                    set_err(err, errcap,                           \
                            "'%s' has a %s string offset past "    \
                            "its dynamic string table",            \
                            path, what);                           \
                    free(strtab);                                  \
                    rc = TINYC_ELFMAN_E_FORMAT;                    \
                    goto out_free;                                 \
                }                                                  \
                s_ = strtab + o_;                                  \
                if (!memchr(s_, '\0', (size_t)(strsz - o_))) {     \
                    set_err(err, errcap,                           \
                            "'%s' has an unterminated %s string",  \
                            path, what);                           \
                    free(strtab);                                  \
                    rc = TINYC_ELFMAN_E_FORMAT;                    \
                    goto out_free;                                 \
                }                                                  \
                snprintf(dst, sizeof dst, "%s", s_);               \
            } while (0)
            if (rpath_off >= 0)
                GETSTR(out->rpath, rpath_off, "DT_RPATH");
            if (runpath_off >= 0)
                GETSTR(out->runpath, runpath_off, "DT_RUNPATH");
            for (k = 0; k < n_needed; k++) {
                if (needed_offs[k] < strsz &&
                    strlen(strtab + needed_offs[k]) >=
                        TINYC_ELFMAN_NAME_MAX) {
                    set_err(err, errcap,
                            "'%s' has a DT_NEEDED name longer "
                            "than %d bytes", path,
                            TINYC_ELFMAN_NAME_MAX - 1);
                    free(strtab);
                    rc = TINYC_ELFMAN_E_LIMIT;
                    goto out_free;
                }
                GETSTR(out->needed[k], needed_offs[k], "DT_NEEDED");
            }
            out->needed_count = n_needed;
#undef GETSTR
            free(strtab);
        }
    }
    rc = TINYC_ELFMAN_OK;
out_free:
    free(ph);
    return rc;
}

int tinyc_elfman_inspect(struct tinyc_elfman_io *io,
                         const char *path,
                         struct tinyc_elfman_object *out,
                         char *err, size_t errcap)
{
    if (!io || !io->file_size || !io->file_read || !path || !out) {
        set_err(err, errcap,
                "tinyc_elfman_inspect needs an io with file_size "
                "and file_read, a path and an object to fill");
        return TINYC_ELFMAN_E_ARG;
    }
    return parse_elf(io, path, out, err, errcap);
}

void tinyc_elfman_options_defaults(struct tinyc_elfman_options *o)
{
    if (!o)
        return;
    o->lib_paths = NULL;
    o->lib_path_count = 0;
    o->default_paths = NULL;
    o->default_path_count = 0;
    o->lib_token = "lib";
    o->platform_token = "";
}

/* ------------------------------------------------------ */
/* the registry                                           */
/* ------------------------------------------------------ */

struct reg_obj {
    char *load_path;  /* path it was found at (may be a link) */
    char *real_path;  /* path whose bytes are parsed */
    int loader;       /* registry index, -1 for a root */
    char *rpath;      /* NULL when absent */
    char *runpath;    /* NULL when absent */
    char *interp;     /* NULL when absent */
    char **needed;    /* heap strings */
    size_t needed_count;
};

struct reg_entry {
    char path[TINYC_ELFMAN_PATH_MAX];
    uint8_t hash[TINYCSHA384_DIGEST_SIZE];
    uint64_t size;
    int is_symlink;
};

static struct reg_obj *g_objs;
static size_t g_nobjs, g_objs_cap;
static struct reg_entry *g_entries;
static size_t g_nentries, g_entries_cap;
static int g_sorted;

/* the call in flight (one at a time, per the header) */
static struct tinyc_elfman_io *g_io;
static const struct tinyc_elfman_options *g_opts;

static void free_obj(struct reg_obj *ob)
{
    size_t i;
    free(ob->load_path);
    free(ob->real_path);
    free(ob->rpath);
    free(ob->runpath);
    free(ob->interp);
    for (i = 0; i < ob->needed_count; i++)
        free(ob->needed[i]);
    free(ob->needed);
    memset(ob, 0, sizeof *ob);
}

void tinyc_elfman_reset(void)
{
    size_t i;
    for (i = 0; i < g_nobjs; i++)
        free_obj(&g_objs[i]);
    free(g_objs);
    g_objs = NULL;
    g_nobjs = g_objs_cap = 0;
    free(g_entries);
    g_entries = NULL;
    g_nentries = g_entries_cap = 0;
    g_sorted = 1;
}

static int entries_push(const char *path, const uint8_t hash[48],
                        uint64_t size, int is_symlink,
                        char *err, size_t errcap)
{
    struct reg_entry *e;
    size_t i;
    for (i = 0; i < g_nentries; i++)
        if (!strcmp(g_entries[i].path, path))
            return TINYC_ELFMAN_OK; /* deduplicated by path */
    if (g_nentries >= TINYC_ELFMAN_MAX_ENTRIES) {
        set_err(err, errcap,
                "the closure exceeds %d files at '%s'; the "
                "checker accepts at most that many entries - "
                "split the root set", TINYC_ELFMAN_MAX_ENTRIES,
                path);
        return TINYC_ELFMAN_E_LIMIT;
    }
    if (g_nentries == g_entries_cap) {
        size_t nc = g_entries_cap ? g_entries_cap * 2 : 64;
        struct reg_entry *ne = (struct reg_entry *)realloc(
            g_entries, nc * sizeof *ne);
        if (!ne)
            return TINYC_ELFMAN_E_NOMEM;
        g_entries = ne;
        g_entries_cap = nc;
    }
    e = &g_entries[g_nentries++];
    snprintf(e->path, sizeof e->path, "%s", path);
    memcpy(e->hash, hash, 48);
    e->size = size;
    e->is_symlink = is_symlink;
    g_sorted = 0;
    return TINYC_ELFMAN_OK;
}

/* stream-hash one regular file through the callbacks */
static int hash_regular(const char *path, uint8_t out[48],
                        uint64_t *size_out, char *err, size_t errcap)
{
    struct tinycsha384 s;
    uint8_t buf[32768];
    uint64_t size, off = 0;
    if (g_io->file_size(g_io->ctx, path, &size) != 0) {
        set_err(err, errcap,
                "cannot size '%s' through the file_size "
                "callback", path);
        return TINYC_ELFMAN_E_IO;
    }
    tinycsha384_init(&s);
    while (off < size) {
        size_t want = (size - off > sizeof buf)
                          ? sizeof buf
                          : (size_t)(size - off);
        if (g_io->file_read(g_io->ctx, path, off, buf, want) != 0) {
            set_err(err, errcap,
                    "cannot read '%s' at offset %llu through "
                    "the file_read callback", path,
                    (unsigned long long)off);
            return TINYC_ELFMAN_E_IO;
        }
        tinycsha384_update(&s, buf, want);
        off += want;
    }
    tinycsha384_final(&s, out);
    *size_out = size;
    return TINYC_ELFMAN_OK;
}

/* does a candidate exist, per the callbacks? */
static int path_exists(const char *path)
{
    uint64_t sz;
    if (g_io->file_size(g_io->ctx, path, &sz) == 0)
        return 1;
    if (g_io->file_link) {
        char tbuf[64];
        size_t tl;
        if (g_io->file_link(g_io->ctx, path, tbuf, sizeof tbuf,
                            &tl) == 0)
            return 1;
    }
    return 0;
}

/* ------------------------------------------------------ */
/* the search                                             */
/* ------------------------------------------------------ */

static int try_candidate(const char *cand, const char *label,
                         struct strbuf *searched, char *found,
                         size_t foundcap)
{
    if (searched) {
        if (sb_addf(searched, "%s%s [%s]", searched->len ? "; " : "",
                    cand, label) != 0)
            return -1;
    }
    if (path_exists(cand)) {
        snprintf(found, foundcap, "%s", cand);
        return 1;
    }
    return 0;
}

/* try every directory in a colon list; origin expands the
 * list's tokens.  Returns 1 found, 0 not, -1 on OOM. */
static int try_dirlist(const char *list, const char *origin,
                       const char *label_fmt, const char *label_obj,
                       const char *soname, struct strbuf *searched,
                       char *found, size_t foundcap)
{
    const char *p = list;
    char label[1200];
    snprintf(label, sizeof label, label_fmt, label_obj);
    while (1) {
        const char *colon = strchr(p, ':');
        size_t elen = colon ? (size_t)(colon - p) : strlen(p);
        if (elen > 0) {
            char *elem = (char *)malloc(elen + 1);
            char *x, *cand;
            int t;
            if (!elem)
                return -1;
            memcpy(elem, p, elen);
            elem[elen] = '\0';
            x = expand_tokens(elem, origin, g_opts);
            free(elem);
            if (!x)
                return -1;
            cand = path_join(x, soname);
            free(x);
            if (!cand)
                return -1;
            t = try_candidate(cand, label, searched, found, foundcap);
            free(cand);
            if (t)
                return t;
        }
        if (!colon)
            break;
        p = colon + 1;
    }
    return 0;
}

static int try_paths(const char *const *paths, size_t n,
                     const char *label, const char *soname,
                     struct strbuf *searched, char *found,
                     size_t foundcap)
{
    size_t i;
    for (i = 0; i < n; i++) {
        char *cand = path_join(paths[i], soname);
        int t;
        if (!cand)
            return -1;
        t = try_candidate(cand, label, searched, found, foundcap);
        free(cand);
        if (t)
            return t;
    }
    return 0;
}

static const char *const builtin_defaults[] = { "/lib", "/usr/lib" };

/* Resolve soname for registry object req.  On success the
 * resolved path is in found.  On failure returns
 * E_NOTFOUND and searched (when non-NULL) holds the full
 * ordered record. */
static int resolve_for(int req, const char *soname, char *found,
                       size_t foundcap, struct strbuf *searched,
                       char *err, size_t errcap)
{
    struct reg_obj *rq = &g_objs[req];
    char *origin = path_dirname(rq->load_path);
    int t = 0;
    if (!origin)
        return TINYC_ELFMAN_E_NOMEM;

    if (strchr(soname, '/')) {
        char *x = expand_tokens(soname, origin, g_opts);
        char *cand;
        if (!x) {
            free(origin);
            return TINYC_ELFMAN_E_NOMEM;
        }
        /* used as-is as a target-space path; a relative
         * name is taken from the target space's root -
         * target space has no working directory for it to
         * be relative to, and the checker's paths are
         * root-relative */
        cand = (x[0] == '/') ? x : path_join("/", x);
        if (cand != x)
            free(x);
        if (!cand) {
            free(origin);
            return TINYC_ELFMAN_E_NOMEM;
        }
        t = try_candidate(cand, "name contains '/', used as-is",
                          searched, found, foundcap);
        free(cand);
        free(origin);
        if (t < 0)
            return TINYC_ELFMAN_E_NOMEM;
        return t ? TINYC_ELFMAN_OK : TINYC_ELFMAN_E_NOTFOUND;
    }

    /* 1. the RPATH chain, only when the needing object has
     *    no RUNPATH of its own */
    if (!rq->runpath) {
        int j;
        for (j = req; j >= 0 && !t; j = g_objs[j].loader) {
            if (g_objs[j].rpath) {
                char *o = path_dirname(g_objs[j].load_path);
                if (!o) {
                    free(origin);
                    return TINYC_ELFMAN_E_NOMEM;
                }
                t = try_dirlist(g_objs[j].rpath, o,
                                "DT_RPATH of %s",
                                g_objs[j].load_path, soname,
                                searched, found, foundcap);
                free(o);
            }
        }
        if (t < 0) {
            free(origin);
            return TINYC_ELFMAN_E_NOMEM;
        }
    }
    /* 2. the caller's library path */
    if (!t && g_opts->lib_paths && g_opts->lib_path_count) {
        t = try_paths(g_opts->lib_paths, g_opts->lib_path_count,
                      "library path", soname, searched, found,
                      foundcap);
        if (t < 0) {
            free(origin);
            return TINYC_ELFMAN_E_NOMEM;
        }
    }
    /* 3. the needing object's RUNPATH alone */
    if (!t && rq->runpath) {
        t = try_dirlist(rq->runpath, origin, "DT_RUNPATH of %s",
                        rq->load_path, soname, searched, found,
                        foundcap);
        if (t < 0) {
            free(origin);
            return TINYC_ELFMAN_E_NOMEM;
        }
    }
    /* 4. the default system paths */
    if (!t) {
        const char *const *dp = g_opts->default_paths;
        size_t ndp = g_opts->default_path_count;
        if (!dp || ndp == 0) {
            dp = builtin_defaults;
            ndp = 2;
        }
        t = try_paths(dp, ndp, "default path", soname, searched,
                      found, foundcap);
        if (t < 0) {
            free(origin);
            return TINYC_ELFMAN_E_NOMEM;
        }
    }
    free(origin);
    return t ? TINYC_ELFMAN_OK : TINYC_ELFMAN_E_NOTFOUND;
}

static void notfound_err(const char *soname, const char *requester,
                         const struct strbuf *searched, char *err,
                         size_t errcap)
{
    set_err(err, errcap,
            "cannot find '%s' needed by '%s'; searched in "
            "order: %s; add the directory containing '%s' to "
            "the options library path (lib_paths), or give "
            "the needing object a DT_RPATH/DT_RUNPATH entry "
            "for it", soname, requester,
            searched && searched->buf ? searched->buf : "(none)",
            soname);
}

/* ------------------------------------------------------ */
/* entering files and objects                             */
/* ------------------------------------------------------ */

static int find_obj(const char *load_path)
{
    size_t i;
    for (i = 0; i < g_nobjs; i++)
        if (!strcmp(g_objs[i].load_path, load_path))
            return (int)i;
    return -1;
}

/* Enter one file: link entries along the symlink chain,
 * the real file's entry, and (when new) a registered,
 * parsed object loaded under load_path.  Returns the
 * object index or a negative TINYC_ELFMAN_E_* code. */
static int enter_file(const char *load_path, int loader,
                      char *err, size_t errcap)
{
    char cur[TINYC_ELFMAN_PATH_MAX];
    char *real = NULL;
    int idx, rc, hops = 0;
    struct tinyc_elfman_object *info;
    struct reg_obj *ob;
    size_t i;

    idx = find_obj(load_path);
    if (idx >= 0)
        return idx;

    snprintf(cur, sizeof cur, "%s", load_path);
    for (;;) {
        char target[TINYC_ELFMAN_PATH_MAX];
        size_t tlen = 0;
        int islink = 0;
        if (g_io->file_link &&
            g_io->file_link(g_io->ctx, cur, target,
                            sizeof target, &tlen) == 0)
            islink = 1;
        if (!islink) {
            real = xstrdup(cur);
            if (!real)
                return TINYC_ELFMAN_E_NOMEM;
            break;
        }
        /* a link: the checker hashes the target string */
        {
            uint8_t h[TINYCSHA384_DIGEST_SIZE];
            if (tlen >= sizeof target) {
                set_err(err, errcap,
                        "symbolic link '%s' has a target longer "
                        "than %d bytes", cur,
                        TINYC_ELFMAN_PATH_MAX - 1);
                return TINYC_ELFMAN_E_LIMIT;
            }
            target[tlen] = '\0';
            tinycsha384(target, tlen, h);
            rc = entries_push(cur, h, tlen, 1, err, errcap);
            if (rc)
                return rc;
        }
        if (++hops > 40) {
            set_err(err, errcap,
                    "too many levels of symbolic links at "
                    "'%s' (the chain starting at '%s' does not "
                    "reach a file)", cur, load_path);
            return TINYC_ELFMAN_E_FORMAT;
        }
        {
            char *dir = path_dirname(cur);
            char *next;
            if (!dir)
                return TINYC_ELFMAN_E_NOMEM;
            next = path_join(dir, target);
            free(dir);
            if (!next)
                return TINYC_ELFMAN_E_NOMEM;
            if (strlen(next) >= sizeof cur) {
                free(next);
                set_err(err, errcap,
                        "symbolic link chain from '%s' exceeds "
                        "the path cap of %d bytes", load_path,
                        TINYC_ELFMAN_PATH_MAX - 1);
                return TINYC_ELFMAN_E_LIMIT;
            }
            snprintf(cur, sizeof cur, "%s", next);
            free(next);
        }
    }

    /* the real file's entry */
    {
        uint8_t h[TINYCSHA384_DIGEST_SIZE];
        uint64_t size = 0;
        rc = hash_regular(real, h, &size, err, errcap);
        if (rc) {
            free(real);
            return rc;
        }
        rc = entries_push(real, h, size, 0, err, errcap);
        if (rc) {
            free(real);
            return rc;
        }
    }

    /* register and parse the object */
    if (g_nobjs == g_objs_cap) {
        size_t nc = g_objs_cap ? g_objs_cap * 2 : 32;
        struct reg_obj *no = (struct reg_obj *)realloc(
            g_objs, nc * sizeof *no);
        if (!no) {
            free(real);
            return TINYC_ELFMAN_E_NOMEM;
        }
        g_objs = no;
        g_objs_cap = nc;
    }
    idx = (int)g_nobjs++;
    ob = &g_objs[idx];
    memset(ob, 0, sizeof *ob);
    ob->loader = loader;
    ob->load_path = xstrdup(load_path);
    ob->real_path = real;
    if (!ob->load_path)
        return TINYC_ELFMAN_E_NOMEM;

    info = (struct tinyc_elfman_object *)malloc(sizeof *info);
    if (!info)
        return TINYC_ELFMAN_E_NOMEM;
    rc = parse_elf(g_io, real, info, err, errcap);
    if (rc) {
        free(info);
        return rc;
    }
    if (info->rpath[0])
        ob->rpath = xstrdup(info->rpath);
    if (info->runpath[0])
        ob->runpath = xstrdup(info->runpath);
    if (info->interp[0])
        ob->interp = xstrdup(info->interp);
    if (info->needed_count) {
        ob->needed = (char **)calloc(info->needed_count,
                                     sizeof(char *));
        if (!ob->needed) {
            free(info);
            return TINYC_ELFMAN_E_NOMEM;
        }
        for (i = 0; i < info->needed_count; i++) {
            ob->needed[i] = xstrdup(info->needed[i]);
            if (!ob->needed[i]) {
                free(info);
                return TINYC_ELFMAN_E_NOMEM;
            }
            ob->needed_count++;
        }
    }
    free(info);
    return idx;
}

/* ------------------------------------------------------ */
/* public low level                                       */
/* ------------------------------------------------------ */

static int check_io(struct tinyc_elfman_io *io, char *err,
                    size_t errcap)
{
    if (!io || !io->file_size || !io->file_read) {
        set_err(err, errcap,
                "this surface needs an io with file_size and "
                "file_read callbacks");
        return TINYC_ELFMAN_E_ARG;
    }
    return TINYC_ELFMAN_OK;
}

int tinyc_elfman_add_root(struct tinyc_elfman_io *io,
                          const struct tinyc_elfman_options *o,
                          const char *path, char *err,
                          size_t errcap)
{
    struct tinyc_elfman_options defopts;
    int rc, root;
    size_t i;

    rc = check_io(io, err, errcap);
    if (rc)
        return rc;
    if (!path || !path[0]) {
        set_err(err, errcap, "a root path is required");
        return TINYC_ELFMAN_E_ARG;
    }
    if (!o) {
        tinyc_elfman_options_defaults(&defopts);
        o = &defopts;
    }
    g_io = io;
    g_opts = o;

    root = enter_file(path, -1, err, errcap);
    if (root < 0)
        return root;

    /* process objects in registration order; dependents
     * append as we go, and an object's whole load chain
     * is always registered (hence parsed) before it */
    for (i = 0; i < g_nobjs; i++) {
        struct reg_obj *ob = &g_objs[i];
        size_t k;
        if (ob->interp) {
            int t = enter_file(ob->interp, (int)i, err, errcap);
            if (t < 0)
                return t;
            ob = &g_objs[i]; /* enter_file may realloc */
        }
        for (k = 0; k < ob->needed_count; k++) {
            char found[TINYC_ELFMAN_PATH_MAX];
            struct strbuf searched;
            int t;
            searched.buf = NULL;
            searched.len = searched.cap = 0;
            rc = resolve_for((int)i, ob->needed[k], found,
                             sizeof found, &searched, err, errcap);
            if (rc == TINYC_ELFMAN_E_NOTFOUND) {
                notfound_err(ob->needed[k], ob->load_path,
                             &searched, err, errcap);
                sb_free(&searched);
                return rc;
            }
            sb_free(&searched);
            if (rc)
                return rc;
            t = enter_file(found, (int)i, err, errcap);
            if (t < 0)
                return t;
            ob = &g_objs[i]; /* enter_file may realloc */
        }
    }
    (void)root;
    return TINYC_ELFMAN_OK;
}

int tinyc_elfman_resolve(struct tinyc_elfman_io *io,
                         const struct tinyc_elfman_options *o,
                         const char *requester_path,
                         const char *soname, char *out,
                         size_t outcap, char *err, size_t errcap)
{
    struct tinyc_elfman_options defopts;
    struct strbuf searched;
    char found[TINYC_ELFMAN_PATH_MAX];
    int idx = -1, rc;
    size_t i;

    rc = check_io(io, err, errcap);
    if (rc)
        return rc;
    if (!requester_path || !soname || !out || outcap == 0) {
        set_err(err, errcap,
                "tinyc_elfman_resolve needs a requester path, "
                "a name and an output buffer");
        return TINYC_ELFMAN_E_ARG;
    }
    if (!o) {
        tinyc_elfman_options_defaults(&defopts);
        o = &defopts;
    }
    for (i = 0; i < g_nobjs; i++)
        if (!strcmp(g_objs[i].load_path, requester_path) ||
            !strcmp(g_objs[i].real_path, requester_path)) {
            idx = (int)i;
            break;
        }
    if (idx < 0) {
        set_err(err, errcap,
                "'%s' is not a loaded object; load it with "
                "tinyc_elfman_add_root first", requester_path);
        return TINYC_ELFMAN_E_ARG;
    }
    g_io = io;
    g_opts = o;
    searched.buf = NULL;
    searched.len = searched.cap = 0;
    rc = resolve_for(idx, soname, found, sizeof found, &searched,
                     err, errcap);
    if (rc == TINYC_ELFMAN_E_NOTFOUND)
        notfound_err(soname, g_objs[idx].load_path, &searched, err,
                     errcap);
    sb_free(&searched);
    if (rc)
        return rc;
    if (strlen(found) + 1 > outcap) {
        set_err(err, errcap,
                "the resolved path '%s' does not fit the "
                "caller's %zu-byte buffer", found, outcap);
        return TINYC_ELFMAN_E_LIMIT;
    }
    snprintf(out, outcap, "%s", found);
    return TINYC_ELFMAN_OK;
}

/* ---- entries ---- */

static int cmp_entries(const void *a, const void *b)
{
    return strcmp(((const struct reg_entry *)a)->path,
                  ((const struct reg_entry *)b)->path);
}

static void ensure_sorted(void)
{
    if (!g_sorted) {
        qsort(g_entries, g_nentries, sizeof *g_entries,
              cmp_entries);
        g_sorted = 1;
    }
}

size_t tinyc_elfman_entry_count(void)
{
    return g_nentries;
}

int tinyc_elfman_entry_get(size_t i, struct tinyc_elfman_entry *out)
{
    static const char hexd[] = "0123456789abcdef";
    const struct reg_entry *e;
    int k;
    if (!out || i >= g_nentries)
        return TINYC_ELFMAN_E_ARG;
    ensure_sorted();
    e = &g_entries[i];
    snprintf(out->path, sizeof out->path, "%s", e->path);
    for (k = 0; k < 48; k++) {
        out->hash_hex[2 * k] = hexd[e->hash[k] >> 4];
        out->hash_hex[2 * k + 1] = hexd[e->hash[k] & 15];
    }
    out->hash_hex[96] = '\0';
    out->size = e->size;
    out->is_symlink = e->is_symlink;
    return TINYC_ELFMAN_OK;
}

int tinyc_elfman_emit(struct tinyc_elfman_io *io, char *err,
                      size_t errcap)
{
    size_t i;
    if (!io || !io->emit) {
        set_err(err, errcap,
                "tinyc_elfman_emit needs an io with an emit "
                "callback");
        return TINYC_ELFMAN_E_ARG;
    }
    ensure_sorted();
    for (i = 0; i < g_nentries; i++) {
        struct tinyc_elfman_entry e;
        char line[TINYC_ELFMAN_PATH_MAX + 128];
        int n;
        if (tinyc_elfman_entry_get(i, &e) != TINYC_ELFMAN_OK)
            return TINYC_ELFMAN_E_LIMIT;
        n = snprintf(line, sizeof line, "file %s %s\n", e.hash_hex,
                     e.path);
        if (n < 0 || (size_t)n >= sizeof line) {
            set_err(err, errcap,
                    "entry path '%s' is too long to emit",
                    e.path);
            return TINYC_ELFMAN_E_LIMIT;
        }
        if (io->emit(io->ctx, line, (size_t)n) != 0) {
            set_err(err, errcap,
                    "the emit callback failed on entry '%s'",
                    e.path);
            return TINYC_ELFMAN_E_IO;
        }
    }
    return TINYC_ELFMAN_OK;
}

/* ---- convenience ---- */

int tinyc_elfman_manifest(struct tinyc_elfman_io *io,
                          const struct tinyc_elfman_options *o,
                          const char *const *roots, size_t nroots,
                          char *err, size_t errcap)
{
    size_t i;
    int rc;
    if (!roots || nroots == 0) {
        set_err(err, errcap,
                "tinyc_elfman_manifest needs at least one root");
        return TINYC_ELFMAN_E_ARG;
    }
    tinyc_elfman_reset();
    for (i = 0; i < nroots; i++) {
        rc = tinyc_elfman_add_root(io, o, roots[i], err, errcap);
        if (rc)
            return rc;
    }
    return tinyc_elfman_emit(io, err, errcap);
}
