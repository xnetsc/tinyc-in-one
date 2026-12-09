/* ccacd-core.c - see ccacd-core.h.  A realm image's page
 * sequence is the file itself, in order: page i is realm
 * IPA i * 4096, every page measured, and the final page is
 * served zero-padded to a whole granule (the rule
 * tinycsvc-proto.h states), so a fetch is a walk over the
 * mapped image with the cursor as its only state.  Custody
 * state per open image is exactly the cursor - how far the
 * requester has got - and nothing else.
 */
#include "ccacd-core.h"

/* the core's own byte loops: it runs in the service image
 * (no libc at all) and in the acceptance rig (the flat
 * library's provisions), and depends on neither */
static void ccacd_copy(void *dst, const void *src,
                       unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
}

static void ccacd_zero(void *dst, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = 0;
}

#define CCACD_MAX_IMAGES 4
#define CCACD_EINVAL 22
#define CCACD_EBADF  9
#define CCACD_EMFILE 24

struct ccacd_image {
    int      used;
    const uint8_t *base;
    uint64_t size;
    uint32_t total_pages;
    uint32_t cursor;                /* pages already handed out */
};

static struct ccacd_image ccacd_images[CCACD_MAX_IMAGES];

/* ---------------------------------------------------------- */
/* Intents                                                     */
/* ---------------------------------------------------------- */

static struct ccacd_image *ccacd_get(uint64_t h)
{
    if (h == 0 || h > CCACD_MAX_IMAGES
        || !ccacd_images[h - 1].used)
        return 0;
    return &ccacd_images[h - 1];
}

static void ccacd_create(const struct ccacd_ops *ops,
                         struct tinycsvc_desc *d)
{
    struct ccacd_image *img = 0;
    const uint8_t *base;
    uint64_t size;
    unsigned i;
    int rc;

    for (i = 0; i < CCACD_MAX_IMAGES; i++)
        if (!ccacd_images[i].used) {
            img = &ccacd_images[i];
            break;
        }
    if (!img) {
        d->status = -CCACD_EMFILE;
        return;
    }
    /* the name is a channel path: NUL-terminated within the
     * descriptor, as the daemon's other path intents carry
     * it */
    for (i = 0; i < 80 && d->path[i]; i++)
        ;
    if (i == 80) {
        d->status = -CCACD_EINVAL;
        return;
    }
    rc = ops->open_image(ops->ctx, d->path, &base, &size);
    if (rc) {
        d->status = rc;
        return;
    }
    if (size == 0) {
        ops->close_image(ops->ctx, base, size);
        d->status = -CCACD_EINVAL;
        return;
    }
    ccacd_zero(img, sizeof *img);
    img->base = base;
    img->size = size;
    img->total_pages =
        (uint32_t)((size + TINYCCCA_GRANULE - 1) / TINYCCCA_GRANULE);
    img->cursor = 0;
    img->used = 1;
    d->handle = (uint64_t)(img - ccacd_images) + 1;
    d->aux = img->total_pages;
    d->status = 0;
}

static void ccacd_fetch(const struct ccacd_ops *ops,
                        struct tinycsvc_desc *d)
{
    struct ccacd_image *img = ccacd_get(d->handle);
    struct tinyccca_batch *batch =
        (struct tinyccca_batch *)ops->data;
    uint32_t budget, taken = 0;

    if (!img) {
        d->status = -CCACD_EBADF;
        return;
    }
    budget = (uint32_t)d->aux;
    if (budget == 0 || budget > TINYCCCA_BATCH_MAX)
        budget = TINYCCCA_BATCH_MAX;
    while (taken < budget && img->cursor < img->total_pages) {
        uint32_t idx = img->cursor;
        struct tinyccca_page_desc *pd = &batch->pages[taken];
        uint8_t *contents = (uint8_t *)batch
            + TINYCCCA_BATCH_DATA_OFF
            + (unsigned long)taken * TINYCCCA_GRANULE;
        uint64_t off = (uint64_t)idx * TINYCCCA_GRANULE;
        uint64_t avail = img->size - off;

        pd->ipa = off;
        pd->kind = TINYCCCA_PAGE_MEASURED;
        pd->reserved = 0;
        if (avail >= TINYCCCA_GRANULE) {
            ccacd_copy(contents, img->base + off,
                       TINYCCCA_GRANULE);
        } else {
            /* the final page, zero-padded to the whole
             * granule the manager measures */
            ccacd_copy(contents, img->base + off,
                       (unsigned long)avail);
            ccacd_zero(contents + avail,
                       TINYCCCA_GRANULE - (unsigned long)avail);
        }
        img->cursor++;
        taken++;
    }
    batch->count = taken;
    batch->reserved = 0;
    if (img->cursor >= img->total_pages)
        d->flags |= TINYCSVC_F_CCA_DONE;
    d->length = TINYCCCA_BATCH_DATA_OFF
        + (uint64_t)taken * TINYCCCA_GRANULE;
    if (taken == 0)
        d->length = sizeof(struct tinyccca_batch)
            - sizeof(struct tinyccca_page_desc);
    d->status = 0;
    if (ops->barrier)
        ops->barrier(ops->ctx);
}

static void ccacd_close(const struct ccacd_ops *ops,
                        struct tinycsvc_desc *d)
{
    struct ccacd_image *img = ccacd_get(d->handle);

    if (!img) {
        d->status = -CCACD_EBADF;
        return;
    }
    ops->close_image(ops->ctx, img->base, img->size);
    img->used = 0;
    d->status = 0;
}

void ccacd_handle(const struct ccacd_ops *ops,
                  struct tinycsvc_desc *d)
{
    switch (d->op) {
    case TINYCSVC_OP_CCA_CREATE: ccacd_create(ops, d); break;
    case TINYCSVC_OP_CCA_FETCH:  ccacd_fetch(ops, d);  break;
    case TINYCSVC_OP_CCA_CLOSE:  ccacd_close(ops, d);  break;
    default:                     d->status = -CCACD_EINVAL; break;
    }
}
