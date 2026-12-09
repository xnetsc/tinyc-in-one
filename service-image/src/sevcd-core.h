/* sevcd-core.h - the SEV image component's core: the part of
 * the service side's framework component that answers the
 * channel's SEV intents (tinycsvc-proto.h), written against a
 * small operations table so the same core runs in the service
 * image (sevcd.c binds it to raw system calls and the channel
 * device) and in the acceptance rig (which binds it to memory
 * buffers and calls it directly).
 *
 * The component's whole job is custody of boot images: open
 * one by name, walk its measured page layout, hand the pages
 * out in batches, close it.  It holds no launch policy, makes
 * no decision about any guest, and knows nothing about the
 * PSP: which image, under which policy, and when to stop are
 * the flat program's choices, and they never pass through
 * here - the create intent carries a name, the fetch intent
 * carries a page budget, the close intent carries a handle.
 */
#ifndef SEVCD_CORE_H
#define SEVCD_CORE_H

#include <stdint.h>
#include "tinycsvc-proto.h"

struct sevcd_ops {
    void *ctx;
    /* Open the image at the (already resolved) local path and
     * map it whole.  Returns 0 with *base_out / *size_out set,
     * or a negative errno. */
    int  (*open_image)(void *ctx, const char *path,
                       const uint8_t **base_out, uint64_t *size_out);
    /* Release a mapping from open_image. */
    void (*close_image)(void *ctx, const uint8_t *base,
                        uint64_t size);
    /* The channel window's data area: fetch batches are
     * written here, at offset 0. */
    uint8_t *data;
    /* Called after a batch has been written to the data area,
     * before the completion is posted. */
    void (*barrier)(void *ctx);
};

/* Answer one SEV intent descriptor in place: on entry the
 * descriptor is the request; on return its status, handle,
 * length, aux and flags fields carry the completion.  Only
 * the SEV intents are answered here; anything else completes
 * with -EINVAL. */
void sevcd_handle(const struct sevcd_ops *ops,
                  struct tinycsvc_desc *d);

#endif /* SEVCD_CORE_H */
