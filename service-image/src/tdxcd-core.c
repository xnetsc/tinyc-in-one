/* tdxcd-core.c - see tdxcd-core.h.  The page sequence a fetch
 * serves is the image's layout walk: the boot item's kernel
 * pages then its ramfs pages, zero-padded at the tails, at
 * consecutive GPAs from the header's base - the same walk
 * the image builder lays out and the framework's execution
 * face feeds to the module, so the two cannot drift.  The
 * walk is stateless, so a fetch resumes it by index: pages
 * before the cursor are skipped, pages inside the budget
 * are copied into the batch, and the walk stops there.
 * Custody state per open image is exactly the cursor - how
 * far the requester has got - and nothing else.
 */
#include "tdxcd-core.h"

/* the core's own byte loops: it runs in the service image
 * (no libc at all) and in the acceptance rig (the flat
 * library's provisions), and depends on neither */
static void tdxcd_copy(void *dst, const void *src,
                       unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
}

static void tdxcd_zero(void *dst, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = 0;
}

#define TDXCD_MAX_IMAGES 4
#define TDXCD_EINVAL 22
#define TDXCD_EBADF  9
#define TDXCD_EMFILE 24
#define TDXCD_ENOSYS 38

struct tdxcd_image {
    int      used;
    const uint8_t *base;
    uint64_t size;
    struct tinyctdx_image_hdr hdr;
    uint32_t kernel_pages;
    uint32_t total_pages;
    uint32_t cursor;                /* pages already handed out */
};

static struct tdxcd_image tdxcd_images[TDXCD_MAX_IMAGES];

static uint32_t tdxcd_pages_of(uint64_t len)
{
    return (uint32_t)((len + TINYCTDX_PAGE_SIZE - 1)
                      / TINYCTDX_PAGE_SIZE);
}

/* Compose layout page index into out: kernel pages first,
 * then ramfs pages, each page's tail beyond the region's
 * length zero - the padding is part of the layout, and the
 * measurement pins it like any other byte. */
static void tdxcd_page(const struct tdxcd_image *img,
                       uint32_t index, uint8_t *out)
{
    const uint8_t *src;
    uint64_t off, n;

    if (index < img->kernel_pages) {
        off = (uint64_t)index * TINYCTDX_PAGE_SIZE;
        src = img->base + img->hdr.kernel_off + off;
        n = img->hdr.kernel_len - off;
    } else {
        off = (uint64_t)(index - img->kernel_pages)
            * TINYCTDX_PAGE_SIZE;
        src = img->base + img->hdr.ramfs_off + off;
        n = img->hdr.ramfs_len - off;
    }
    if (n > TINYCTDX_PAGE_SIZE)
        n = TINYCTDX_PAGE_SIZE;
    tdxcd_copy(out, src, (unsigned long)n);
    if (n < TINYCTDX_PAGE_SIZE)
        tdxcd_zero(out + n,
                   (unsigned long)(TINYCTDX_PAGE_SIZE - n));
}

/* ---------------------------------------------------------- */
/* Intents                                                     */
/* ---------------------------------------------------------- */

static struct tdxcd_image *tdxcd_get(uint64_t h)
{
    if (h == 0 || h > TDXCD_MAX_IMAGES
        || !tdxcd_images[h - 1].used)
        return 0;
    return &tdxcd_images[h - 1];
}

static void tdxcd_create(const struct tdxcd_ops *ops,
                         struct tinycsvc_desc *d)
{
    struct tdxcd_image *img = 0;
    const uint8_t *base;
    uint64_t size, span;
    unsigned i;
    int rc;

    for (i = 0; i < TDXCD_MAX_IMAGES; i++)
        if (!tdxcd_images[i].used) {
            img = &tdxcd_images[i];
            break;
        }
    if (!img) {
        d->status = -TDXCD_EMFILE;
        return;
    }
    /* the name is a channel path: NUL-terminated within the
     * descriptor, as the daemon's other path intents carry it */
    for (i = 0; i < 80 && d->path[i]; i++)
        ;
    if (i == 80) {
        d->status = -TDXCD_EINVAL;
        return;
    }
    rc = ops->open_image(ops->ctx, d->path, &base, &size);
    if (rc) {
        d->status = rc;
        return;
    }
    if (size < sizeof(struct tinyctdx_image_hdr)) {
        ops->close_image(ops->ctx, base, size);
        d->status = -TDXCD_EINVAL;
        return;
    }
    tdxcd_zero(img, sizeof *img);
    tdxcd_copy(&img->hdr, base, sizeof img->hdr);
    /* the container's self-consistency only: magic, version,
     * and every stated range inside the image.  Nothing here
     * judges the contents - TD_PARAMS and the pages are the
     * module's to measure, not this component's to approve. */
    if (img->hdr.magic != TINYCTDX_IMAGE_MAGIC
        || img->hdr.version != 1
        || img->hdr.params_off + TINYCTDX_PAGE_SIZE > size
        || img->hdr.kernel_off + img->hdr.kernel_len > size
        || img->hdr.ramfs_off + img->hdr.ramfs_len > size
        || img->hdr.kernel_len == 0) {
        ops->close_image(ops->ctx, base, size);
        d->status = -TDXCD_EINVAL;
        return;
    }
    img->kernel_pages = tdxcd_pages_of(img->hdr.kernel_len);
    img->total_pages = img->kernel_pages
        + tdxcd_pages_of(img->hdr.ramfs_len);
    span = (uint64_t)img->total_pages * TINYCTDX_PAGE_SIZE;
    if (img->hdr.base_gpa + span < img->hdr.base_gpa
        || img->hdr.base_gpa + span > img->hdr.mem_size) {
        ops->close_image(ops->ctx, base, size);
        d->status = -TDXCD_EINVAL;
        return;
    }
    img->base = base;
    img->size = size;
    img->cursor = 0;
    img->used = 1;
    /* the params page rides the create completion: the
     * execution face initializes the TD from it before the
     * first layout page moves */
    tdxcd_copy(ops->data, base + img->hdr.params_off,
               TINYCTDX_PAGE_SIZE);
    if (ops->barrier)
        ops->barrier(ops->ctx);
    d->handle = (uint64_t)(img - tdxcd_images) + 1;
    d->aux = img->total_pages;
    d->length = TINYCTDX_PAGE_SIZE;
    d->status = 0;
}

static void tdxcd_fetch(const struct tdxcd_ops *ops,
                        struct tinycsvc_desc *d)
{
    struct tdxcd_image *img = tdxcd_get(d->handle);
    struct tinyctdx_batch *batch =
        (struct tinyctdx_batch *)ops->data;
    uint32_t budget, taken = 0;

    if (!img) {
        d->status = -TDXCD_EBADF;
        return;
    }
    budget = (uint32_t)d->aux;
    if (budget == 0 || budget > TINYCTDX_BATCH_MAX)
        budget = TINYCTDX_BATCH_MAX;
    while (taken < budget
           && img->cursor + taken < img->total_pages) {
        uint32_t index = img->cursor + taken;
        struct tinyctdx_page_desc *pd = &batch->pages[taken];
        uint8_t *contents = (uint8_t *)batch
            + TINYCTDX_BATCH_DATA_OFF
            + (unsigned long)taken * TINYCTDX_PAGE_SIZE;
        pd->gpa = img->hdr.base_gpa
            + (uint64_t)index * TINYCTDX_PAGE_SIZE;
        pd->reserved0 = 0;
        pd->reserved1 = 0;
        tdxcd_page(img, index, contents);
        taken++;
    }
    batch->count = taken;
    batch->reserved = 0;
    img->cursor += taken;
    if (img->cursor >= img->total_pages)
        d->flags |= TINYCSVC_F_TDX_DONE;
    d->length = TINYCTDX_BATCH_DATA_OFF
        + (uint64_t)taken * TINYCTDX_PAGE_SIZE;
    if (taken == 0)
        d->length = sizeof(struct tinyctdx_batch)
            - sizeof(struct tinyctdx_page_desc);
    d->status = 0;
    if (ops->barrier)
        ops->barrier(ops->ctx);
}

static void tdxcd_quote(const struct tdxcd_ops *ops,
                        struct tinycsvc_desc *d)
{
    uint32_t qlen = 0;
    int rc;

    if (!ops->quote_exchange) {
        d->status = -TDXCD_ENOSYS;
        return;
    }
    if (d->aux == 0 || d->aux > TINYCSVC_DATA_SIZE) {
        d->status = -TDXCD_EINVAL;
        return;
    }
    rc = ops->quote_exchange(ops->ctx, ops->data,
                             (uint32_t)d->aux, &qlen);
    if (rc) {
        d->status = rc;
        return;
    }
    if (qlen > TINYCSVC_DATA_SIZE) {
        d->status = -TDXCD_EINVAL;
        return;
    }
    d->length = qlen;
    d->status = 0;
    if (ops->barrier)
        ops->barrier(ops->ctx);
}

static void tdxcd_close(const struct tdxcd_ops *ops,
                        struct tinycsvc_desc *d)
{
    struct tdxcd_image *img = tdxcd_get(d->handle);

    if (!img) {
        d->status = -TDXCD_EBADF;
        return;
    }
    ops->close_image(ops->ctx, img->base, img->size);
    img->used = 0;
    d->status = 0;
}

void tdxcd_handle(const struct tdxcd_ops *ops,
                  struct tinycsvc_desc *d)
{
    switch (d->op) {
    case TINYCSVC_OP_TDX_CREATE: tdxcd_create(ops, d); break;
    case TINYCSVC_OP_TDX_FETCH:  tdxcd_fetch(ops, d);  break;
    case TINYCSVC_OP_TDX_QUOTE:  tdxcd_quote(ops, d);  break;
    case TINYCSVC_OP_TDX_CLOSE:  tdxcd_close(ops, d);  break;
    default:                     d->status = -TDXCD_EINVAL; break;
    }
}
