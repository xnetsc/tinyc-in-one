/* deploy_image.c - a consumer of the packaged deployment
 * surface (include/tinycdeploy.h + lib<target>/libtinycdeploy.a
 * from the tools package, nothing from the source tree):
 * builds a bootable disk image in a file through stdio
 * callbacks only.
 *
 * usage: deploy_image <stub> <payload> <svcimg|-> <image> <arch>
 *   arch: x86_64 or aarch64 (selects the stub's fallback
 *   name inside the image; the bytes deployed are the
 *   caller's either way).
 */
#include "tinycdeploy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *srcf[3];   /* stub, payload, svcimg (may be NULL) */
static FILE *tgt;

static int t_read(void *ctx, uint64_t off, void *buf, size_t n)
{
    (void)ctx;
    if (fseek(tgt, (long)off, SEEK_SET)) return 1;
    return fread(buf, 1, n, tgt) == n ? 0 : 1;
}

static int t_write(void *ctx, uint64_t off, const void *buf,
                   size_t n)
{
    (void)ctx;
    if (fseek(tgt, (long)off, SEEK_SET)) return 1;
    return fwrite(buf, 1, n, tgt) == n ? 0 : 1;
}

static int t_size(void *ctx, uint64_t *out)
{
    long n;
    (void)ctx;
    if (fseek(tgt, 0, SEEK_END)) return 1;
    n = ftell(tgt);
    if (n < 0) return 1;
    *out = (uint64_t)n;
    return 0;
}

static int t_flush(void *ctx)
{
    (void)ctx;
    return fflush(tgt) == 0 ? 0 : 1;
}

static int s_size(void *ctx, int src, uint64_t *out)
{
    FILE *f;
    long n;
    (void)ctx;
    if (src < 0 || src > 2) { *out = 0; return 0; }
    f = srcf[src];
    if (!f) { *out = 0; return 0; }
    if (fseek(f, 0, SEEK_END)) return 1;
    n = ftell(f);
    if (n < 0) return 1;
    *out = (uint64_t)n;
    return 0;
}

static int s_read(void *ctx, int src, uint64_t off, void *buf,
                  size_t n)
{
    FILE *f;
    (void)ctx;
    if (src < 0 || src > 2 || !srcf[src]) return 1;
    f = srcf[src];
    if (fseek(f, (long)off, SEEK_SET)) return 1;
    return fread(buf, 1, n, f) == n ? 0 : 1;
}

int main(int argc, char **argv)
{
    struct tinyc_deploy_io io;
    struct tinyc_deploy_image_options o;
    char err[512];
    uint64_t bytes = 0;
    int rc, i;

    if (argc != 6) {
        fprintf(stderr,
                "usage: deploy_image <stub> <payload> "
                "<svcimg|-> <image> <x86_64|aarch64>\n");
        return 2;
    }
    srcf[0] = fopen(argv[1], "rb");
    srcf[1] = fopen(argv[2], "rb");
    srcf[2] = strcmp(argv[3], "-") ? fopen(argv[3], "rb") : NULL;
    if (!srcf[0] || !srcf[1] ||
        (strcmp(argv[3], "-") && !srcf[2])) {
        fprintf(stderr, "deploy_image: a source file "
                        "did not open\n");
        return 2;
    }

    memset(&io, 0, sizeof io);
    io.target_read = t_read;
    io.target_write = t_write;
    io.target_size = t_size;
    io.target_flush = t_flush;
    io.source_size = s_size;
    io.source_read = s_read;

    tinyc_deploy_image_options_defaults(&o);
    o.arch = !strcmp(argv[5], "aarch64")
        ? TINYC_DEPLOY_AARCH64 : TINYC_DEPLOY_X86_64;

    {
        /* the ESP is sized from the unit it must hold,
         * with the library's 128 MiB default as its
         * floor: the slack over the content covers the
         * FAT16 tables, the EFI and BOOT directory
         * clusters and per-file cluster rounding, and
         * the size is rounded up to a whole MiB, the
         * granularity esp_bytes is expressed in */
        uint64_t content = 0, esp;
        int k;
        for (k = 0; k < 3; k++) {
            long n;
            if (!srcf[k])
                continue;
            if (fseek(srcf[k], 0, SEEK_END) ||
                (n = ftell(srcf[k])) < 0) {
                fprintf(stderr, "deploy_image: a source "
                                "file did not size\n");
                return 2;
            }
            content += (uint64_t)n;
        }
        esp = content + 4ull * 1024 * 1024;
        esp = (esp + 1024 * 1024 - 1) / (1024 * 1024) *
              (1024 * 1024);
        if (esp < 128ull * 1024 * 1024)
            esp = 128ull * 1024 * 1024;
        o.esp_bytes = esp;
    }

    rc = tinyc_deploy_image_size(&io, &o, &bytes,
                                 err, sizeof err);
    if (rc) {
        fprintf(stderr, "deploy_image: image_size: %s\n", err);
        return 1;
    }

    /* the target must be fresh and zeroed, of exactly the
     * reported capacity */
    tgt = fopen(argv[4], "wb");
    if (!tgt) {
        fprintf(stderr, "deploy_image: image did not open\n");
        return 2;
    }
    if (fseek(tgt, (long)bytes - 1, SEEK_SET) ||
        fputc(0, tgt) == EOF) {
        fprintf(stderr, "deploy_image: image did not size\n");
        return 2;
    }
    fclose(tgt);
    tgt = fopen(argv[4], "r+b");
    if (!tgt) {
        fprintf(stderr, "deploy_image: image did not reopen\n");
        return 2;
    }

    rc = tinyc_deploy_build_image(&io, &o, err, sizeof err);
    if (rc) {
        fprintf(stderr, "deploy_image: build_image: %s\n", err);
        return 1;
    }
    fclose(tgt);
    for (i = 0; i < 3; i++)
        if (srcf[i]) fclose(srcf[i]);
    printf("image ok: %s %llu bytes\n", argv[4],
           (unsigned long long)bytes);
    return 0;
}
