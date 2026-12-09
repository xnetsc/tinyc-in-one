/* usergen.c - a user-style program for the elfman
 * acceptance: it is written the way a caller of the
 * surface writes their program.  It implements the
 * surface's system-function callbacks over a staging
 * directory (target-space path -> staging prefix + path;
 * that mapping is the caller's business and the library
 * never sees it), then calls the library.
 *
 * Modes:
 *   usergen <staging> manifest <libpaths|-> <root>...
 *       convenience call; the fragment goes to stdout.
 *   usergen <staging> entries <libpaths|-> <root>...
 *       low-level calls; prints one ENTRY line per entry
 *       (path, size, kind, hash) in emit order.
 *   usergen <staging> addfail <root>
 *       add_root with lib_paths = /opt/syslib; prints
 *       "rc=<n>" and the error text.  For the negative
 *       cases (appbad, app3).
 *   usergen <staging> resolve <libpaths|-> <root>
 *       <requester> <soname>
 *       loads root's closure, then re-runs the search for
 *       soname as a dependency of requester; prints the
 *       resolved path or rc + error text.
 *   usergen <staging> inspect <path>
 *       prints the parsed object, one field per line.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tinycelfman.h"

static char g_prefix[1024];

static void hostpath(char *dst, size_t cap, const char *path)
{
    if (path[0] == '/')
        snprintf(dst, cap, "%s%s", g_prefix, path);
    else
        snprintf(dst, cap, "%s/%s", g_prefix, path);
}

static int cb_size(void *ctx, const char *path, uint64_t *out)
{
    char hp[2048];
    struct stat st;
    (void)ctx;
    hostpath(hp, sizeof hp, path);
    if (stat(hp, &st) != 0)
        return 1;
    if (!S_ISREG(st.st_mode))
        return 1;
    *out = (uint64_t)st.st_size;
    return 0;
}

static int cb_read(void *ctx, const char *path, uint64_t off,
                   void *buf, size_t n)
{
    char hp[2048];
    FILE *f;
    (void)ctx;
    hostpath(hp, sizeof hp, path);
    f = fopen(hp, "rb");
    if (!f)
        return 1;
    if (fseek(f, (long)off, SEEK_SET) != 0) {
        fclose(f);
        return 1;
    }
    if (n && fread(buf, 1, n, f) != n) {
        fclose(f);
        return 1;
    }
    fclose(f);
    return 0;
}

static int cb_link(void *ctx, const char *path, char *buf,
                   size_t cap, size_t *len_out)
{
    char hp[2048];
    struct stat st;
    ssize_t m;
    (void)ctx;
    hostpath(hp, sizeof hp, path);
    if (lstat(hp, &st) != 0)
        return 1;
    if (!S_ISLNK(st.st_mode))
        return 1;
    m = readlink(hp, buf, cap);
    if (m < 0)
        return 1;
    *len_out = (size_t)m;
    if ((size_t)m < cap)
        buf[m] = '\0';
    return 0;
}

static int cb_emit(void *ctx, const char *text, size_t n)
{
    (void)ctx;
    return fwrite(text, 1, n, stdout) == n ? 0 : 1;
}

static struct tinyc_elfman_io io = { NULL, cb_size, cb_read,
                                     cb_link, cb_emit };

/* split a colon list into the options; "-" means none.
 * Storage is static: this program makes one call set. */
static char libstore[16][TINYC_ELFMAN_PATH_MAX];
static const char *libptrs[16];

static void set_libpaths(struct tinyc_elfman_options *o,
                         const char *spec)
{
    size_t n = 0;
    if (strcmp(spec, "-")) {
        char buf[4096];
        char *p, *tok;
        snprintf(buf, sizeof buf, "%s", spec);
        p = buf;
        while ((tok = strsep(&p, ":")) != NULL && n < 16) {
            if (!*tok)
                continue;
            snprintf(libstore[n], sizeof libstore[n], "%s", tok);
            libptrs[n] = libstore[n];
            n++;
        }
    }
    o->lib_paths = libptrs;
    o->lib_path_count = n;
}

int main(int argc, char **argv)
{
    struct tinyc_elfman_options opts;
    char err[4096];
    int rc;

    if (argc < 3) {
        fprintf(stderr, "usage: usergen <staging> <mode> ...\n");
        return 2;
    }
    snprintf(g_prefix, sizeof g_prefix, "%s", argv[1]);
    tinyc_elfman_options_defaults(&opts);
    err[0] = '\0';

    if (!strcmp(argv[2], "manifest")) {
        const char *roots[32];
        int i, n = 0;
        set_libpaths(&opts, argv[3]);
        for (i = 4; i < argc && n < 32; i++)
            roots[n++] = argv[i];
        rc = tinyc_elfman_manifest(&io, &opts, roots, (size_t)n,
                                   err, sizeof err);
        if (rc) {
            printf("rc=%d err=%s\n", rc, err);
            return 1;
        }
        return 0;
    }
    if (!strcmp(argv[2], "entries")) {
        const char *roots[32];
        int i, n = 0;
        size_t k, cnt;
        set_libpaths(&opts, argv[3]);
        for (i = 4; i < argc && n < 32; i++)
            roots[n++] = argv[i];
        tinyc_elfman_reset();
        for (i = 0; i < n; i++) {
            rc = tinyc_elfman_add_root(&io, &opts, roots[i], err,
                                       sizeof err);
            if (rc) {
                printf("rc=%d err=%s\n", rc, err);
                return 1;
            }
        }
        cnt = tinyc_elfman_entry_count();
        for (k = 0; k < cnt; k++) {
            struct tinyc_elfman_entry e;
            if (tinyc_elfman_entry_get(k, &e) != 0)
                return 1;
            printf("ENTRY %s %llu %s %s\n", e.path,
                   (unsigned long long)e.size,
                   e.is_symlink ? "link" : "file", e.hash_hex);
        }
        return 0;
    }
    if (!strcmp(argv[2], "addfail")) {
        const char *lp[] = { "/opt/syslib" };
        opts.lib_paths = lp;
        opts.lib_path_count = 1;
        tinyc_elfman_reset();
        rc = tinyc_elfman_add_root(&io, &opts, argv[3], err,
                                   sizeof err);
        printf("rc=%d\nerr=%s\n", rc, err);
        return 0;
    }
    if (!strcmp(argv[2], "resolve")) {
        /* argv: staging resolve libpaths root requester soname */
        char out[TINYC_ELFMAN_PATH_MAX];
        set_libpaths(&opts, argv[3]);
        tinyc_elfman_reset();
        rc = tinyc_elfman_add_root(&io, &opts, argv[4], err,
                                   sizeof err);
        if (rc) {
            printf("loadrc=%d err=%s\n", rc, err);
            return 0;
        }
        rc = tinyc_elfman_resolve(&io, &opts, argv[5], argv[6],
                                  out, sizeof out, err, sizeof err);
        if (rc)
            printf("rc=%d\nerr=%s\n", rc, err);
        else
            printf("resolved=%s\n", out);
        return 0;
    }
    if (!strcmp(argv[2], "inspect")) {
        struct tinyc_elfman_object *ob =
            (struct tinyc_elfman_object *)calloc(1, sizeof *ob);
        size_t i;
        if (!ob)
            return 2;
        rc = tinyc_elfman_inspect(&io, argv[3], ob, err,
                                  sizeof err);
        if (rc) {
            printf("rc=%d err=%s\n", rc, err);
            free(ob);
            return 1;
        }
        printf("class=%d endian=%s dynamic=%d\n", ob->elf_class,
               ob->little_endian ? "little" : "big",
               ob->has_dynamic);
        printf("interp=%s\n", ob->interp);
        printf("rpath=%s\n", ob->rpath);
        printf("runpath=%s\n", ob->runpath);
        for (i = 0; i < ob->needed_count; i++)
            printf("needed=%s\n", ob->needed[i]);
        free(ob);
        return 0;
    }
    fprintf(stderr, "usergen: unknown mode %s\n", argv[2]);
    return 2;
}
