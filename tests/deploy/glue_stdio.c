/* glue_stdio.c - caller IO glue, stdio stream form.
 * See glue.h.  Same caller-side job as glue_posix.c,
 * done with C streams instead of descriptors: the shape
 * a caller writes when their environment is stdio (and
 * the form the cross-host leg compiles, because stdio is
 * what every host's C library spells the same way).  The
 * library sees the same callbacks either way. */
#include <stdio.h>
#include <stdlib.h>
#include "glue.h"

#define GLUE_MAX_SRC 32

struct deploy_glue {
    FILE *tgt;
    FILE *src[GLUE_MAX_SRC];
    int nsrc;
};

static int cb_read(void *ctx, uint64_t off, void *buf,
                   size_t n)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    if (fseek(g->tgt, (long)off, SEEK_SET) != 0)
        return -1;
    return fread(buf, 1, n, g->tgt) == n ? 0 : -1;
}

static int cb_write(void *ctx, uint64_t off, const void *buf,
                    size_t n)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    if (fseek(g->tgt, (long)off, SEEK_SET) != 0)
        return -1;
    return fwrite(buf, 1, n, g->tgt) == n ? 0 : -1;
}

static int cb_size(void *ctx, uint64_t *bytes_out)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    long end;
    if (fseek(g->tgt, 0, SEEK_END) != 0)
        return -1;
    end = ftell(g->tgt);
    if (end < 0)
        return -1;
    *bytes_out = (uint64_t)end;
    return 0;
}

static int cb_flush(void *ctx)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    return fflush(g->tgt) == 0 ? 0 : -1;
}

static int cb_ssize(void *ctx, int src, uint64_t *bytes_out)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    long end;
    if (src < 0 || src >= g->nsrc)
        return -1;
    if (!g->src[src]) {
        *bytes_out = 0;
        return 0;
    }
    if (fseek(g->src[src], 0, SEEK_END) != 0)
        return -1;
    end = ftell(g->src[src]);
    if (end < 0)
        return -1;
    *bytes_out = (uint64_t)end;
    return 0;
}

static int cb_sread(void *ctx, int src, uint64_t off,
                    void *buf, size_t n)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    if (src < 0 || src >= g->nsrc || !g->src[src])
        return -1;
    if (fseek(g->src[src], (long)off, SEEK_SET) != 0)
        return -1;
    return fread(buf, 1, n, g->src[src]) == n ? 0 : -1;
}

int glue_open_target(struct deploy_glue **out,
                     const char *path, int64_t create_size)
{
    struct deploy_glue *g =
        (struct deploy_glue *)calloc(1, sizeof *g);
    if (!g)
        return -1;
    if (create_size >= 0) {
        g->tgt = fopen(path, "w+b");
        if (!g->tgt) {
            free(g);
            return -1;
        }
        /* size the fresh target with one zero byte at
         * the end: the unwritten middle reads back as
         * zeros, which is the fresh-target contract */
        if (create_size > 0) {
            uint8_t z = 0;
            if (fseek(g->tgt, (long)create_size - 1,
                      SEEK_SET) != 0 ||
                fwrite(&z, 1, 1, g->tgt) != 1 ||
                fflush(g->tgt) != 0) {
                fclose(g->tgt);
                free(g);
                return -1;
            }
        }
    } else {
        g->tgt = fopen(path, "r+b");
        if (!g->tgt) {
            free(g);
            return -1;
        }
    }
    *out = g;
    return 0;
}

int glue_add_source(struct deploy_glue *g, const char *path)
{
    int idx;
    if (g->nsrc >= GLUE_MAX_SRC)
        return -1;
    idx = g->nsrc++;
    if (!path) {
        g->src[idx] = NULL;
        return idx;
    }
    g->src[idx] = fopen(path, "rb");
    return g->src[idx] ? idx : -1;
}

int glue_resize_target(struct deploy_glue *g, int64_t size)
{
    uint8_t z = 0;
    if (size <= 0)
        return 0;
    if (fseek(g->tgt, (long)size - 1, SEEK_SET) != 0)
        return -1;
    if (fwrite(&z, 1, 1, g->tgt) != 1)
        return -1;
    return fflush(g->tgt) == 0 ? 0 : -1;
}

void glue_fill_io(struct deploy_glue *g,
                  struct tinyc_deploy_io *io)
{
    io->ctx = g;
    io->target_read = cb_read;
    io->target_write = cb_write;
    io->target_size = cb_size;
    io->target_flush = cb_flush;
    io->source_size = cb_ssize;
    io->source_read = cb_sread;
}

void glue_close(struct deploy_glue *g)
{
    int i;
    if (!g)
        return;
    if (g->tgt)
        fclose(g->tgt);
    for (i = 0; i < g->nsrc; i++)
        if (g->src[i])
            fclose(g->src[i]);
    free(g);
}
