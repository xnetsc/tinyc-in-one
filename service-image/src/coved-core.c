/* coved-core.c - see coved-core.h.  The page sequence a
 * fetch serves is the image file's pages in order: the
 * descriptor for page i names the guest address the load
 * contract assigns it (guest_base + i pages), and the
 * contents are the file's bytes, the last page zero-padded
 * to the page boundary the operation layer consumes.  The
 * walk is stateless apart from the cursor, so a fetch is
 * just the cursor advancing; custody state per open image
 * is exactly the cursor - how far the requester has got -
 * and nothing else.
 */
#include "coved-core.h"

/* the core's own byte loops: it runs in the service image
 * (no libc at all) and in rigs (the flat library's
 * provisions), and depends on neither */
static void coved_copy(void *dst, const void *src,
                       unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
}

static void coved_zero(void *dst, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = 0;
}

#define COVED_MAX_IMAGES 4
#define COVED_EINVAL 22
#define COVED_EBADF  9
#define COVED_EMFILE 24
#define COVED_PAGE   4096u

struct coved_image {
    int      used;
    const uint8_t *base;
    uint64_t size;
    struct tinycove_image_hdr hdr;
    uint32_t total_pages;
    uint32_t cursor;                /* pages already handed out */
};

static struct coved_image coved_images[COVED_MAX_IMAGES];

static struct coved_image *coved_get(uint64_t h)
{
    if (h == 0 || h > COVED_MAX_IMAGES
        || !coved_images[h - 1].used)
        return 0;
    return &coved_images[h - 1];
}

static void coved_create(const struct coved_ops *ops,
                         struct tinycsvc_desc *d)
{
    struct coved_image *img = 0;
    const uint8_t *base;
    uint64_t size;
    unsigned i;
    int rc;

    for (i = 0; i < COVED_MAX_IMAGES; i++)
        if (!coved_images[i].used) {
            img = &coved_images[i];
            break;
        }
    if (!img) {
        d->status = -COVED_EMFILE;
        return;
    }
    /* the name is a channel path: NUL-terminated within the
     * descriptor, as the daemon's other path intents carry it */
    for (i = 0; i < 80 && d->path[i]; i++)
        ;
    if (i == 80) {
        d->status = -COVED_EINVAL;
        return;
    }
    rc = ops->open_image(ops->ctx, d->path, &base, &size);
    if (rc) {
        d->status = rc;
        return;
    }
    if (size < COVED_PAGE) {
        ops->close_image(ops->ctx, base, size);
        d->status = -COVED_EINVAL;
        return;
    }
    coved_zero(img, sizeof *img);
    coved_copy(&img->hdr, base, sizeof img->hdr);
    /* the container's internal consistency is the opener's
     * to check: the header must parse, the file it names
     * must be inside the container, and the footprint must
     * cover the file */
    if (img->hdr.magic != TINYCOVE_IMAGE_MAGIC
        || img->hdr.version != 1
        || img->hdr.file_len == 0
        || img->hdr.file_len > size - COVED_PAGE
        || img->hdr.footprint_len < img->hdr.file_len
        || (img->hdr.guest_base & (COVED_PAGE - 1)) != 0
        || (img->hdr.entry != 0
            && (img->hdr.entry < img->hdr.guest_base
                || img->hdr.entry >= img->hdr.guest_base
                    + img->hdr.footprint_len))) {
        ops->close_image(ops->ctx, base, size);
        d->status = -COVED_EINVAL;
        return;
    }
    img->base = base;
    img->size = size;
    img->total_pages = (uint32_t)((img->hdr.file_len
                                   + COVED_PAGE - 1) / COVED_PAGE);
    img->cursor = 0;
    img->used = 1;
    /* the load contract crosses in the data area, as every
     * bulk payload in this protocol does */
    coved_copy(ops->data, &img->hdr, sizeof img->hdr);
    if (ops->barrier)
        ops->barrier(ops->ctx);
    d->handle = (uint64_t)(img - coved_images) + 1;
    d->aux = img->total_pages;
    d->length = sizeof img->hdr;
    d->status = 0;
}

static void coved_fetch(const struct coved_ops *ops,
                        struct tinycsvc_desc *d)
{
    struct coved_image *img = coved_get(d->handle);
    struct tinycove_batch *batch =
        (struct tinycove_batch *)ops->data;
    uint32_t budget, taken = 0;

    if (!img) {
        d->status = -COVED_EBADF;
        return;
    }
    budget = (uint32_t)d->aux;
    if (budget == 0 || budget > TINYCOVE_BATCH_MAX)
        budget = TINYCOVE_BATCH_MAX;
    while (taken < budget && img->cursor < img->total_pages) {
        uint32_t idx = img->cursor;
        struct tinycove_page_desc *pd = &batch->pages[taken];
        uint8_t *contents = (uint8_t *)batch
            + TINYCOVE_BATCH_DATA_OFF
            + (unsigned long)taken * COVED_PAGE;
        uint64_t off = idx * (uint64_t)COVED_PAGE;
        uint64_t avail = img->hdr.file_len - off;
        uint32_t n = avail >= COVED_PAGE ? COVED_PAGE
                                         : (uint32_t)avail;

        pd->gpa = img->hdr.guest_base + off;
        pd->type = TINYCOVE_PAGE_MEASURED;
        pd->reserved = 0;
        coved_copy(contents, img->base + COVED_PAGE + off, n);
        if (n < COVED_PAGE)
            coved_zero(contents + n, COVED_PAGE - n);
        img->cursor++;
        taken++;
    }
    batch->count = taken;
    batch->reserved = 0;
    if (img->cursor >= img->total_pages)
        d->flags |= TINYCSVC_F_COVE_DONE;
    d->length = TINYCOVE_BATCH_DATA_OFF
        + (uint64_t)taken * COVED_PAGE;
    if (taken == 0)
        d->length = sizeof(struct tinycove_batch)
            - sizeof(struct tinycove_page_desc);
    d->status = 0;
    if (ops->barrier)
        ops->barrier(ops->ctx);
}

static void coved_close(const struct coved_ops *ops,
                        struct tinycsvc_desc *d)
{
    struct coved_image *img = coved_get(d->handle);

    if (!img) {
        d->status = -COVED_EBADF;
        return;
    }
    ops->close_image(ops->ctx, img->base, img->size);
    img->used = 0;
    d->status = 0;
}

void coved_handle(const struct coved_ops *ops,
                  struct tinycsvc_desc *d)
{
    switch (d->op) {
    case TINYCSVC_OP_COVE_CREATE: coved_create(ops, d); break;
    case TINYCSVC_OP_COVE_FETCH:  coved_fetch(ops, d);  break;
    case TINYCSVC_OP_COVE_CLOSE:  coved_close(ops, d);  break;
    default:                      d->status = -COVED_EINVAL; break;
    }
}
