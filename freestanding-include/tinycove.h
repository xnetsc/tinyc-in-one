/* tinycove.h - CoVE TVM launch as a service-assisted library
 * a flat program drives one operation at a time.
 *
 * The lifecycle mirrors the shape a C program uses to consume
 * the SEV assistant face (tinycsev.h) - create a session on a
 * named image, load the image in batches, seal it with init,
 * run it through the operation layer's own run loop, destroy -
 * because the two facilities have the same shape from the
 * program's side of the glass: an image held by the service
 * side goes in page by page, each batch measured into the
 * guest as it arrives, the launch is sealed, the guest runs,
 * the session ends.  Each function here is one step of that
 * sequence and performs exactly one step's work; nothing is
 * batched behind the caller's back and no step runs ahead of
 * the call that names it.
 *
 * Who does what:
 *
 *   - The calling program manages: which image, how large
 *     each load batch is, which channels the guest may use,
 *     how exits are decided, when the guest runs and when
 *     the session ends.  Those decisions exist only here, in
 *     the program.
 *   - The framework executes: each call that needs the
 *     image's pages makes one round trip over the service
 *     channel to the service side's framework component
 *     (coved, which holds the image and answers page
 *     requests; it decides nothing), and each step against
 *     the TSM is issued here, through the CoVE operation
 *     layer (tinycvirt-cove.h), in the order that layer's
 *     direct-drive sequence uses.  This face is that
 *     sequence cut at the call boundaries the program asked
 *     for, not a second launch implementation.
 *   - The service Linux supplies the image: the load
 *     contract the launch consumes (the image's link
 *     address, entry, footprint) travels inside the image
 *     itself (struct tinycove_image_hdr, tinycsvc-proto.h),
 *     so it cannot be restated - or quietly changed - by
 *     any caller.
 *
 * The guest the launch produces runs beside the service
 * Linux, not inside it: the TVM is the TSM's, created and
 * run by this program through the operation layer.  The
 * run itself is the program's, through the lent objects:
 * tinycove_tvm() lends the session's TVM (channel
 * registration lives there) and tinycove_vcpu() its vCPU,
 * whose run loop (tinycvirt_cove_vcpu_run) the program
 * drives with its own exit handler, exactly as a direct
 * operation-layer program does; the session keeps
 * ownership of both and destroy releases them.
 *
 * There is no quote step: in this ABI the TSM hands the
 * host no digest at finalize - a CoVE guest's attestation
 * is guest-driven, not a host-side step of the launch -
 * so the face does not invent one.  The init step is the
 * seal and nothing else: it asks the TSM to finalize the
 * TVM whose pages load already measured in.
 *
 * Errors are the virtualization faces' vocabulary
 * (TINYCVIRT_E_* from tinycvirt.h / tinycvirt-cove.h) for
 * the execution steps, and the channel's negative-errno
 * vocabulary for the steps that ride it: a service that is
 * not READY answers ENOTCONN at once, a session lost under
 * a call answers ECONNRESET, and an image the service side
 * cannot open answers with the opener's own negative
 * errno.  A machine without a CoVE TSM in the Ready state
 * answers TINYCVIRT_E_NODEV at create.  No step fakes
 * success.  When an execution step fails on an input only
 * the caller could have supplied differently (the image's
 * stated contract above all), the operation layer's
 * diagnostic for the failure is kept in the session and
 * tinycove_last_diag() copies it out: expected value, given
 * value, the difference and the fix, in terms of the
 * caller's own image and addresses.
 *
 * The service itself is the framework's, switched by
 * tinycvirt_svc_enable() (tinycvirt-svc.h) - the same
 * switch every service-assisted face rides.  Calls on this
 * face while the service is not READY answer ENOTCONN, as
 * the file surface's gate does.
 */
#ifndef TINYCOVE_H
#define TINYCOVE_H

#include <stdint.h>

#include "tinycvirt-cove.h"  /* the operation layer's types:
                                tvm / vcpu / exit / diag / alloc */

#if defined(TINYCPLAT_ARCH_RISCV64)

/* ---------------------------------------------------------- */
/* Sessions                                                    */
/* ---------------------------------------------------------- */

/* Session stages, as tinycove_status reports them. */
enum tinycove_stage {
    TINYCOVE_STAGE_FEEDING = 1,   /* created; pages still owed */
    TINYCOVE_STAGE_LAUNCHED = 2   /* sealed; may run */
};

struct tinycove_params {
    const char *image;  /* TVM image name; resolved by the
                           service side's path rules, the same
                           rules the file service uses */
    const struct tinycvirt_cove_alloc *alloc; /* the page
                           source every operation-layer step
                           draws from: the caller's own memory,
                           as the operation layer requires */
};

/* Open a session: the service side opens the named image
 * and reports its page count and load contract, the
 * framework creates the TVM and its shared-memory area,
 * donates its page tables and creates its vCPU (the TSM's
 * order: the vCPU exists before the measured feed).  On
 * success *id_out holds the session id and the session is
 * in the FEEDING stage.  Fails before any TSM state exists
 * when the image cannot be opened, and with
 * TINYCVIRT_E_NODEV when no CoVE TSM answers in the Ready
 * state. */
int tinycove_create(const struct tinycove_params *params,
                    uint32_t *id_out);

/* Feed the next batch of image pages: asks the service side
 * for up to max_pages pages (at most TINYCOVE_BATCH_MAX) and
 * measures them into the TVM, in the image's order, as they
 * arrive - the batch is the step, nothing is held back for a
 * later call.  The number fed is returned in *loaded_out;
 * feeding past the end is not an error - a call on a
 * complete sequence feeds zero pages and succeeds, so a
 * program may simply load until loaded_out comes back 0,
 * then init. */
int tinycove_load(uint32_t id, uint32_t max_pages,
                  uint32_t *loaded_out);

/* Seal the launch: ask the TSM to finalize the TVM whose
 * pages load measured in.  Fails with TINYCVIRT_E_STATE
 * while pages are still owed.  On failure the operation
 * layer's diagnostic is kept in the session
 * (tinycove_last_diag).  On success the session is
 * LAUNCHED. */
int tinycove_init(uint32_t id);

/* The session's own bookkeeping.  A local read: it touches
 * neither the channel nor the TSM, and stays available
 * while the service is down. */
struct tinycove_status {
    uint32_t stage;          /* enum tinycove_stage */
    uint32_t pages_fed;      /* image pages measured in */
    uint32_t total_pages;    /* the image's page count */
    int      last_error;     /* result of the last failed
                                step, 0 if none */
    uint64_t exits;          /* run-loop exits so far */
    uint64_t zero_pages_filled;   /* operation-layer counters */
    uint64_t shared_pages_backed;
};

int tinycove_status(uint32_t id, struct tinycove_status *st);

/* Copy out the diagnostic the last failed execution step
 * left in the session (the operation layer's wording:
 * expected, given, difference, fix).  Returns 0 with *diag
 * filled, TINYCVIRT_E_INVAL for an unknown id or a session
 * whose last failure carried no diagnostic. */
int tinycove_last_diag(uint32_t id, struct tinycvirt_cove_diag *diag);

/* End the session: destroy the TVM (when one exists),
 * release the session's bookkeeping and close the image on
 * the service side.  Every step is attempted even when an
 * earlier one fails; the first failure is returned.  The id
 * is invalid afterwards either way. */
int tinycove_destroy(uint32_t id);

/* The session's operation-layer objects, lent for
 * interleaved calls (channel registration above all, and
 * the run itself through the vCPU).  Owned by the session:
 * both are valid from a successful create until destroy;
 * neither must be destroyed through the operation layer
 * itself.  NULL for an unknown id. */
struct tinycvirt_cove_tvm *tinycove_tvm(uint32_t id);
struct tinycvirt_cove_vcpu *tinycove_vcpu(uint32_t id);

#endif /* riscv64 */
#endif /* TINYCOVE_H */
