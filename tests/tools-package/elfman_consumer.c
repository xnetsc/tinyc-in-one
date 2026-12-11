/* elfman_consumer.c - a consumer of the packaged ELF
 * closure manifest surface (include/tinycelfman.h +
 * lib<target>/libtinycelfman.a from the tools package):
 * prints the dependency-closure manifest fragment for one
 * root ELF object, through stdio callbacks.
 *
 * usage: elfman_consumer <elf-file> [lib-path ...]
 *   Extra arguments are the library search path for the
 *   root's dependencies (the host's library directories
 *   when the root is a host binary).
 */
#include "tinycelfman.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int f_size(void *ctx, const char *path, uint64_t *out)
{
    FILE *f;
    long n;
    (void)ctx;
    f = fopen(path, "rb");
    if (!f) return 1;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return 1; }
    n = ftell(f);
    fclose(f);
    if (n < 0) return 1;
    *out = (uint64_t)n;
    return 0;
}

static int f_read(void *ctx, const char *path, uint64_t off,
                  void *buf, size_t n)
{
    FILE *f;
    size_t got;
    (void)ctx;
    f = fopen(path, "rb");
    if (!f) return 1;
    if (fseek(f, (long)off, SEEK_SET)) { fclose(f); return 1; }
    got = fread(buf, 1, n, f);
    fclose(f);
    return got == n ? 0 : 1;
}

static int f_link(void *ctx, const char *path, char *buf,
                  size_t cap, size_t *len_out)
{
    ssize_t n;
    (void)ctx;
    n = readlink(path, buf, cap);
    if (n < 0) return 1;    /* not a symlink */
    *len_out = (size_t)n;
    return 0;
}

static int f_emit(void *ctx, const char *text, size_t n)
{
    (void)ctx;
    return fwrite(text, 1, n, stdout) == n ? 0 : 1;
}

int main(int argc, char **argv)
{
    struct tinyc_elfman_io io;
    struct tinyc_elfman_options o;
    const char *roots[1];
    char err[512];
    int rc;

    if (argc < 2) {
        fprintf(stderr,
                "usage: elfman_consumer <elf-file> "
                "[lib-path ...]\n");
        return 2;
    }
    memset(&io, 0, sizeof io);
    io.file_size = f_size;
    io.file_read = f_read;
    io.file_link = f_link;
    io.emit = f_emit;
    tinyc_elfman_options_defaults(&o);
    if (argc > 2) {
        o.lib_paths = (const char *const *)(argv + 2);
        o.lib_path_count = (size_t)(argc - 2);
    }
    roots[0] = argv[1];
    rc = tinyc_elfman_manifest(&io, &o, roots, 1,
                               err, sizeof err);
    if (rc) {
        fprintf(stderr, "elfman_consumer: %s\n", err);
        return 1;
    }
    return 0;
}
