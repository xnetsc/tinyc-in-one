/* tdxcd-core.h - the TDX image component's core: the part of
 * the service side's framework component that answers the
 * channel's TDX intents (tinycsvc-proto.h), written against a
 * small operations table so the same core runs in the service
 * image (tdxcd.c binds it to raw system calls and the channel
 * device) and in the acceptance rig (which binds it to memory
 * buffers and calls it directly).
 *
 * The component's job is custody of TD images, plus the one
 * service-side errand the technology assigns to this side of
 * the channel: open an image by name, hand its launch inputs
 * and its measured pages out in batches, exchange a TD
 * report for a quote, close the image.  It holds no launch
 * policy and makes no decision about any TD: which image and
 * when to stop are the flat program's choices, and they never
 * pass through here - the create intent carries a name, the
 * fetch intent carries a page budget, the quote intent
 * carries a report the guest produced, the close intent
 * carries a handle.  The host key id never passes through
 * here at all; it is stated on the execution side, to the
 * module, by the flat program.
 */
#ifndef TDXCD_CORE_H
#define TDXCD_CORE_H

#include <stdint.h>
#include "tinycsvc-proto.h"

struct tdxcd_ops {
    void *ctx;
    /* Open the image at the (already resolved) local path and
     * map it whole.  Returns 0 with *base_out / *size_out set,
     * or a negative errno. */
    int  (*open_image)(void *ctx, const char *path,
                       const uint8_t **base_out, uint64_t *size_out);
    /* Release a mapping from open_image. */
    void (*close_image)(void *ctx, const uint8_t *base,
                        uint64_t size);
    /* The channel window's data area: the params page, fetch
     * batches, reports and quotes are written here, at
     * offset 0. */
    uint8_t *data;
    /* Called after bytes have been written to the data area,
     * before the completion is posted. */
    void (*barrier)(void *ctx);
    /* The quote exchange: consume tdreport_len bytes of TD
     * report at the data area's offset 0, write the quote
     * there in their place and set *quote_len_out.  Returns 0
     * or a negative errno.  A binding with no quoting backend
     * leaves this NULL, and the core then answers the quote
     * intent with -ENOSYS by name: the exchange is a real
     * service (collateral, a quoting endpoint), and a
     * component that has none bound says so rather than
     * fabricating a quote. */
    int  (*quote_exchange)(void *ctx, uint8_t *data,
                           uint32_t tdreport_len,
                           uint32_t *quote_len_out);
};

/* Answer one TDX intent descriptor in place: on entry the
 * descriptor is the request; on return its status, handle,
 * length, aux and flags fields carry the completion.  Only
 * the TDX intents are answered here; anything else completes
 * with -EINVAL. */
void tdxcd_handle(const struct tdxcd_ops *ops,
                  struct tinycsvc_desc *d);

#endif /* TDXCD_CORE_H */
