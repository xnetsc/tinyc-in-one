/* coved-core.h - the CoVE image component's core: the part
 * of the service side's framework component that answers
 * the channel's CoVE intents (tinycsvc-proto.h), written
 * against a small operations table so the same core runs in
 * the service image (coved.c binds it to raw system calls,
 * the channel window and the doorbell page) and in any
 * acceptance rig that binds it to memory buffers.
 *
 * The structure is the SEV image component's (sevcd-core.h):
 * an operations table, descriptors answered in place, and
 * custody state that is exactly a fetch cursor.  The walk
 * differs because the images differ: an SEV boot image is a
 * measured layout the component walks with the layout
 * builder, while a CoVE TVM image is a flat binary, so the
 * sequence a fetch serves is the file's pages in order -
 * the walk is a cursor over the file, and the descriptors
 * name the guest addresses the operation layer will place
 * the pages at, computed from the load contract in the
 * image's own header.
 *
 * The component's whole job is custody of TVM images: open
 * one by name, hand its pages out in batches, close it.  It
 * holds no launch policy, makes no decision about any TVM,
 * and knows nothing about the TSM: which image and when to
 * stop are the flat program's choices, and they never pass
 * through here - the create intent carries a name, the
 * fetch intent carries a page budget, the close intent
 * carries a handle.
 */
#ifndef COVED_CORE_H
#define COVED_CORE_H

#include <stdint.h>
#include "tinycsvc-proto.h"

struct coved_ops {
    void *ctx;
    /* Open the image at the (already resolved) local path
     * and map it whole.  Returns 0 with *base_out / *size_out
     * set, or a negative errno. */
    int  (*open_image)(void *ctx, const char *path,
                       const uint8_t **base_out, uint64_t *size_out);
    /* Release a mapping from open_image. */
    void (*close_image)(void *ctx, const uint8_t *base,
                        uint64_t size);
    /* The channel window's data area: the create header copy
     * and the fetch batches are written here, at offset 0. */
    uint8_t *data;
    /* Called after bytes have been written to the data area,
     * before the completion is posted. */
    void (*barrier)(void *ctx);
};

/* Answer one CoVE intent descriptor in place: on entry the
 * descriptor is the request; on return its status, handle,
 * length, aux and flags fields carry the completion.  Only
 * the CoVE intents are answered here; anything else
 * completes with -EINVAL. */
void coved_handle(const struct coved_ops *ops,
                  struct tinycsvc_desc *d);

#endif /* COVED_CORE_H */
