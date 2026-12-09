/* sevcd-core.c - see sevcd-core.h.  The page sequence a fetch
 * serves is tinycsnp_layout_emit's walk over the image's boot
 * item, the same walk the ramfs tool measures and the
 * framework's execution face feeds to the firmware, so the
 * three cannot drift.  The walk is stateless, so a fetch
 * resumes it with a counting callback: pages before the
 * cursor are counted past, pages inside the budget are
 * copied into the batch, and the walk stops there.  Custody
 * state per open image is exactly the cursor - how far the
 * requester has got - and nothing else.
 */
#include "sevcd-core.h"
#include "tinycsnp-ld.h"

/* the core's own byte loops: it runs in the service image
 * (no libc at all) and in the acceptance rig (the flat
 * library's provisions), and depends on neither */
static void sevcd_copy(void *dst, const void *src,
                       unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
}

static void sevcd_zero(void *dst, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = 0;
}

#define SEVCD_MAX_IMAGES 4
#define SEVCD_EINVAL 22
#define SEVCD_EBADF  9
#define SEVCD_EMFILE 24

struct sevcd_image {
    int      used;
    const uint8_t *base;
    uint64_t size;
    struct tinycsev_image_hdr hdr;
    struct tinycsnp_boot_cfg cfg;   /* cmdline points into hdr */
    uint32_t total_pages;
    uint32_t cursor;                /* pages already handed out */
};

static struct sevcd_image sevcd_images[SEVCD_MAX_IMAGES];

/* ---------------------------------------------------------- */
/* The layout walk, in its two modes                           */
/* ---------------------------------------------------------- */

#define SEVCD_WALK_STOP 1   /* sentinel: budget filled */

struct sevcd_walk {
    struct sevcd_image *img;
    uint32_t index;         /* page the walk is looking at */
    uint32_t budget;        /* pages this fetch may take (0 in
                               count mode) */
    uint32_t taken;         /* pages copied into the batch */
    struct tinycsev_batch *batch;
};

static int sevcd_count_cb(void *vctx, unsigned page_type,
                          uint64_t gpa,
                          const uint8_t page[TINYCSNP_PAGE_SIZE])
{
    struct sevcd_walk *w = (struct sevcd_walk *)vctx;
    (void)page_type; (void)gpa; (void)page;
    w->index++;
    return 0;
}

static int sevcd_fetch_cb(void *vctx, unsigned page_type,
                          uint64_t gpa,
                          const uint8_t page[TINYCSNP_PAGE_SIZE])
{
    struct sevcd_walk *w = (struct sevcd_walk *)vctx;
    uint32_t i = w->index++;

    if (i < w->img->cursor)
        return 0;                       /* already handed out */
    if (w->taken >= w->budget)
        return SEVCD_WALK_STOP;
    {
        struct tinycsev_page_desc *pd = &w->batch->pages[w->taken];
        uint8_t *contents = (uint8_t *)w->batch
            + TINYCSEV_BATCH_DATA_OFF
            + (unsigned long)w->taken * TINYCSNP_PAGE_SIZE;
        pd->gpa = gpa;
        pd->ld_type = page_type;
        pd->reserved = 0;
        sevcd_copy(contents, page, TINYCSNP_PAGE_SIZE);
        w->taken++;
    }
    return 0;
}

/* ---------------------------------------------------------- */
/* Intents                                                     */
/* ---------------------------------------------------------- */

static struct sevcd_image *sevcd_get(uint64_t h)
{
    if (h == 0 || h > SEVCD_MAX_IMAGES
        || !sevcd_images[h - 1].used)
        return 0;
    return &sevcd_images[h - 1];
}

static void sevcd_create(const struct sevcd_ops *ops,
                         struct tinycsvc_desc *d)
{
    struct sevcd_image *img = 0;
    struct sevcd_walk w;
    const uint8_t *base;
    uint64_t size;
    unsigned i;
    int rc;

    for (i = 0; i < SEVCD_MAX_IMAGES; i++)
        if (!sevcd_images[i].used) {
            img = &sevcd_images[i];
            break;
        }
    if (!img) {
        d->status = -SEVCD_EMFILE;
        return;
    }
    /* the name is a channel path: NUL-terminated within the
     * descriptor, as the daemon's other path intents carry it */
    for (i = 0; i < 80 && d->path[i]; i++)
        ;
    if (i == 80) {
        d->status = -SEVCD_EINVAL;
        return;
    }
    rc = ops->open_image(ops->ctx, d->path, &base, &size);
    if (rc) {
        d->status = rc;
        return;
    }
    if (size < sizeof(struct tinycsev_image_hdr)) {
        ops->close_image(ops->ctx, base, size);
        d->status = -SEVCD_EINVAL;
        return;
    }
    sevcd_zero(img, sizeof *img);
    sevcd_copy(&img->hdr, base, sizeof img->hdr);
    if (img->hdr.magic != TINYCSEV_IMAGE_MAGIC
        || img->hdr.version != 1
        || img->hdr.kernel_off + img->hdr.kernel_len > size
        || img->hdr.ramfs_off + img->hdr.ramfs_len > size
        || img->hdr.kernel_len == 0) {
        ops->close_image(ops->ctx, base, size);
        d->status = -SEVCD_EINVAL;
        return;
    }
    img->base = base;
    img->size = size;
    img->cfg.mem_size = img->hdr.mem_size;
    img->cfg.entry_rip = img->hdr.entry_rip;
    img->cfg.entry_rsp = img->hdr.entry_rsp;
    img->cfg.entry_cr3 = img->hdr.entry_cr3;
    img->cfg.cmdline = img->hdr.cmdline;
    /* the walk's length is part of the create answer, so the
     * requester knows the whole sequence before a page moves */
    sevcd_zero(&w, sizeof w);
    w.img = img;
    rc = tinycsnp_layout_emit(base + img->hdr.kernel_off,
                              (size_t)img->hdr.kernel_len,
                              base + img->hdr.ramfs_off,
                              (size_t)img->hdr.ramfs_len,
                              &img->cfg, sevcd_count_cb, &w);
    if (rc) {
        ops->close_image(ops->ctx, base, size);
        d->status = -SEVCD_EINVAL;
        return;
    }
    img->total_pages = w.index;
    img->cursor = 0;
    img->used = 1;
    d->handle = (uint64_t)(img - sevcd_images) + 1;
    d->aux = img->total_pages;
    d->status = 0;
}

static void sevcd_fetch(const struct sevcd_ops *ops,
                        struct tinycsvc_desc *d)
{
    struct sevcd_image *img = sevcd_get(d->handle);
    struct tinycsev_batch *batch =
        (struct tinycsev_batch *)ops->data;
    struct sevcd_walk w;
    uint32_t budget;
    int rc;

    if (!img) {
        d->status = -SEVCD_EBADF;
        return;
    }
    budget = (uint32_t)d->aux;
    if (budget == 0 || budget > TINYCSEV_BATCH_MAX)
        budget = TINYCSEV_BATCH_MAX;
    sevcd_zero(&w, sizeof w);
    w.img = img;
    w.budget = budget;
    w.batch = batch;
    rc = tinycsnp_layout_emit(img->base + img->hdr.kernel_off,
                              (size_t)img->hdr.kernel_len,
                              img->base + img->hdr.ramfs_off,
                              (size_t)img->hdr.ramfs_len,
                              &img->cfg, sevcd_fetch_cb, &w);
    if (rc != 0 && rc != SEVCD_WALK_STOP) {
        d->status = -SEVCD_EINVAL;
        return;
    }
    batch->count = w.taken;
    batch->reserved = 0;
    img->cursor += w.taken;
    if (img->cursor >= img->total_pages)
        d->flags |= TINYCSVC_F_SEV_DONE;
    d->length = TINYCSEV_BATCH_DATA_OFF
        + (uint64_t)w.taken * TINYCSNP_PAGE_SIZE;
    if (w.taken == 0)
        d->length = sizeof(struct tinycsev_batch)
            - sizeof(struct tinycsev_page_desc);
    d->status = 0;
    if (ops->barrier)
        ops->barrier(ops->ctx);
}

static void sevcd_close(const struct sevcd_ops *ops,
                        struct tinycsvc_desc *d)
{
    struct sevcd_image *img = sevcd_get(d->handle);

    if (!img) {
        d->status = -SEVCD_EBADF;
        return;
    }
    ops->close_image(ops->ctx, img->base, img->size);
    img->used = 0;
    d->status = 0;
}

void sevcd_handle(const struct sevcd_ops *ops,
                  struct tinycsvc_desc *d)
{
    switch (d->op) {
    case TINYCSVC_OP_SEV_CREATE: sevcd_create(ops, d); break;
    case TINYCSVC_OP_SEV_FETCH:  sevcd_fetch(ops, d);  break;
    case TINYCSVC_OP_SEV_CLOSE:  sevcd_close(ops, d);  break;
    default:                     d->status = -SEVCD_EINVAL; break;
    }
}
