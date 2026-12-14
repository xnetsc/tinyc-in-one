/* deploy_image_mem.c - the wasm32 form of the packaged
 * deployment surface's consumer (leg (b) of
 * run_consumers.sh): the same library calls as
 * deploy_image.c, but the target storage is a memory
 * buffer - the callback contract's own degree of freedom,
 * and the form a wasm guest uses, since the web package's
 * file layer prices a sparsely written 200 MB file very
 * differently from a real filesystem. The finished buffer
 * is written to the output file with one fwrite.  (The
 * ESP inside the image is sized from the unit it holds;
 * see the esp_bytes computation in main.)
 *
 * usage: deploy_image_mem <stub> <payload> <svcimg|->
 *        <image> <x86_64|aarch64>
 *
 * After the build the program prints the image's SHA-384
 * (the package's own src/tinycsha384.c, linked in): the
 * host compares it against the native leg's image, which
 * is the byte-identity evidence for this leg - the web
 * package's file store refuses to persist a single value
 * of this size (its cap is ~133 MB against an image well
 * over 200 MB), so the image bytes themselves cannot be
 * read back out of the instance.
 */
#include "tinycdeploy.h"
#include "tinycsha384.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *srcf[3];   /* stub, payload, svcimg (may be NULL) */
static unsigned char *img;      /* the target, in memory */
static uint64_t img_bytes;

static int t_read(void *ctx, uint64_t off, void *buf, size_t n)
{
    (void)ctx;
    if (off + n > img_bytes) return 1;
    memcpy(buf, img + off, n);
    return 0;
}

static int t_write(void *ctx, uint64_t off, const void *buf,
                   size_t n)
{
    (void)ctx;
    if (off + n > img_bytes) return 1;
    memcpy(img + off, buf, n);
    return 0;
}

static int t_size(void *ctx, uint64_t *out)
{
    (void)ctx;
    *out = img_bytes;
    return 0;
}

static int t_flush(void *ctx)
{
    (void)ctx;
    return 0;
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
    FILE *out;
    int rc, i;

    if (argc != 6) {
        fprintf(stderr,
                "usage: deploy_image_mem <stub> <payload> "
                "<svcimg|-> <image> <x86_64|aarch64>\n");
        return 2;
    }
    srcf[0] = fopen(argv[1], "rb");
    srcf[1] = fopen(argv[2], "rb");
    srcf[2] = strcmp(argv[3], "-") ? fopen(argv[3], "rb") : NULL;
    if (!srcf[0] || !srcf[1] ||
        (strcmp(argv[3], "-") && !srcf[2])) {
        fprintf(stderr, "deploy_image_mem: a source file "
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
         * granularity esp_bytes is expressed in.  The
         * computation is deploy_image.c's, word for
         * word, so the two legs build the same image. */
        uint64_t content = 0, esp;
        int k;
        for (k = 0; k < 3; k++) {
            long n;
            if (!srcf[k])
                continue;
            if (fseek(srcf[k], 0, SEEK_END) ||
                (n = ftell(srcf[k])) < 0) {
                fprintf(stderr, "deploy_image_mem: a "
                                "source file did not "
                                "size\n");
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

    rc = tinyc_deploy_image_size(&io, &o, &img_bytes,
                                 err, sizeof err);
    if (rc) {
        fprintf(stderr, "deploy_image_mem: image_size: %s\n",
                err);
        return 1;
    }
    /* a fresh, zeroed target of exactly the reported
     * capacity */
    img = calloc(1, (size_t)img_bytes);
    if (!img) {
        fprintf(stderr, "deploy_image_mem: no memory\n");
        return 2;
    }
    rc = tinyc_deploy_build_image(&io, &o, err, sizeof err);
    if (rc) {
        fprintf(stderr, "deploy_image_mem: build_image: %s\n",
                err);
        return 1;
    }
    {
        unsigned char digest[TINYCSHA384_DIGEST_SIZE];
        int i;
        tinycsha384(img, (size_t)img_bytes, digest);
        printf("image sha384:");
        for (i = 0; i < (int)sizeof digest; i++)
            printf("%02x", digest[i]);
        printf("\n");
    }
    out = fopen(argv[4], "wb");
    if (!out) {
        fprintf(stderr, "deploy_image_mem: image did not "
                        "open\n");
        return 2;
    }
    if (fwrite(img, 1, (size_t)img_bytes, out) !=
        (size_t)img_bytes) {
        fprintf(stderr, "deploy_image_mem: image did not "
                        "write\n");
        return 2;
    }
    fclose(out);
    for (i = 0; i < 3; i++)
        if (srcf[i]) fclose(srcf[i]);
    printf("image ok: %s %llu bytes\n", argv[4],
           (unsigned long long)img_bytes);
    return 0;
}
