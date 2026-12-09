/* glue_posix.c - caller IO glue, POSIX descriptor form.
 * See glue.h.  This is the caller's own code: it knows
 * the target is a file on this host and uses the
 * platform's disk IO directly.  The library knows none
 * of this - it only sees the callbacks. */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include "glue.h"

#define GLUE_MAX_SRC 32

struct deploy_glue {
    int tfd;
    int sfd[GLUE_MAX_SRC];
    int nsrc;
};

static int cb_read(void *ctx, uint64_t off, void *buf,
                   size_t n)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    uint8_t *p = (uint8_t *)buf;
    if (lseek(g->tfd, (off_t)off, SEEK_SET) < 0)
        return -1;
    while (n) {
        ssize_t r = read(g->tfd, p, n);
        if (r <= 0)
            return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

static int cb_write(void *ctx, uint64_t off, const void *buf,
                    size_t n)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    const uint8_t *p = (const uint8_t *)buf;
    if (lseek(g->tfd, (off_t)off, SEEK_SET) < 0)
        return -1;
    while (n) {
        ssize_t r = write(g->tfd, p, n);
        if (r <= 0)
            return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

static int cb_size(void *ctx, uint64_t *bytes_out)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    off_t end = lseek(g->tfd, 0, SEEK_END);
    if (end < 0)
        return -1;
    *bytes_out = (uint64_t)end;
    return 0;
}

static int cb_flush(void *ctx)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    return fsync(g->tfd) == 0 ? 0 : -1;
}

static int cb_ssize(void *ctx, int src, uint64_t *bytes_out)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    off_t end;
    if (src < 0 || src >= g->nsrc)
        return -1;
    if (g->sfd[src] < 0) {
        *bytes_out = 0;
        return 0;
    }
    end = lseek(g->sfd[src], 0, SEEK_END);
    if (end < 0)
        return -1;
    *bytes_out = (uint64_t)end;
    return 0;
}

static int cb_sread(void *ctx, int src, uint64_t off,
                    void *buf, size_t n)
{
    struct deploy_glue *g = (struct deploy_glue *)ctx;
    uint8_t *p = (uint8_t *)buf;
    if (src < 0 || src >= g->nsrc || g->sfd[src] < 0)
        return -1;
    if (lseek(g->sfd[src], (off_t)off, SEEK_SET) < 0)
        return -1;
    while (n) {
        ssize_t r = read(g->sfd[src], p, n);
        if (r <= 0)
            return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

int glue_open_target(struct deploy_glue **out,
                     const char *path, int64_t create_size)
{
    struct deploy_glue *g =
        (struct deploy_glue *)calloc(1, sizeof *g);
    int i;
    if (!g)
        return -1;
    for (i = 0; i < GLUE_MAX_SRC; i++)
        g->sfd[i] = -1;
    if (create_size >= 0) {
        g->tfd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
        if (g->tfd < 0 ||
            ftruncate(g->tfd, (off_t)create_size) != 0) {
            free(g);
            return -1;
        }
    } else {
        g->tfd = open(path, O_RDWR);
        if (g->tfd < 0) {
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
        g->sfd[idx] = -1;
        return idx;
    }
    g->sfd[idx] = open(path, O_RDONLY);
    return g->sfd[idx] < 0 ? -1 : idx;
}

int glue_resize_target(struct deploy_glue *g, int64_t size)
{
    return ftruncate(g->tfd, (off_t)size) == 0 ? 0 : -1;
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
    if (g->tfd >= 0)
        close(g->tfd);
    for (i = 0; i < g->nsrc; i++)
        if (g->sfd[i] >= 0)
            close(g->sfd[i]);
    free(g);
}
