/* tinyctdx.h - measured Intel TDX launch as a library a flat
 * program drives one operation at a time.
 *
 * The lifecycle mirrors the shape a C program uses to consume
 * an SGX enclave - and the shape of this library's SEV
 * assistant face (tinycsev.h), its twin: create a session,
 * load the measured content in batches, finish (init) and
 * receive the measurement, ask for the attestation material
 * (quote), destroy the session - because the facilities have
 * the same shape from the program's side of the glass:
 * content goes in page by page under a digest, the digest
 * comes back at the end, and a report binds the digest
 * afterwards.  Each function here is one step of that
 * sequence and performs exactly one step's work; nothing is
 * batched behind the caller's back and no step runs ahead of
 * the call that names it.
 *
 * Who does what:
 *
 *   - The calling program manages: which image, under which
 *     host key id, how large each load batch is, what the
 *     measurement is compared against, when the guest runs
 *     and when the session ends.  Those decisions exist only
 *     here, in the program.
 *   - The framework executes: each call performs the step
 *     against the TDX module through the TDX face
 *     (tinycvirt-tdx.h), in the same order and with the same
 *     operands tinycvirt_tdx_launch_measured uses - this face
 *     is that sequence cut at the call boundaries the program
 *     asked for, not a second launch implementation.  The
 *     measurement is the module's; the framework relays it
 *     unchanged and never reports a value of its own.
 *   - The service Linux supplies the TD image's pages and
 *     runs the quote exchange: a framework component beside
 *     the service daemon (tdxcd) holds the image the program
 *     named and answers page requests.  It holds no policy
 *     and makes no decisions; the launch inputs the
 *     measurement pins - TD_PARAMS, the first vCPU's
 *     bring-up operands, the MRTD field identifier - travel
 *     inside the image itself (tinyctdx_image_hdr and the
 *     params page, tinycsvc-proto.h), so they cannot be
 *     restated - or quietly changed - by any caller.
 *
 * The guest the launch produces runs beside the service VM,
 * not inside it.  After a successful init the program may run
 * it through the TDX face: tinyctdx_td() lends the session's
 * TD object for that purpose; the session keeps ownership and
 * destroy releases it.
 *
 * Errors are the virtualization face's vocabulary
 * (TINYCVIRT_E_* from tinycvirt.h / tinycvirt-tdx.h /
 * tinycvirt-plat.h) for the execution steps, and the channel's
 * negative-errno vocabulary for the steps that ride it: a
 * service that is not READY answers ENOTCONN at once, a
 * session lost under a call answers ECONNRESET, and an image
 * the service side cannot open answers with the opener's own
 * negative errno.  A machine whose TDX module is absent
 * answers TINYCVIRT_E_NODEV at the first step that would
 * touch it; a machine of another vendor answers
 * TINYCVIRT_E_VENDOR.  No step fakes success.
 */
#ifndef TINYCTDX_H
#define TINYCTDX_H

#include <stdint.h>

struct tinycvirt_tdx_td;   /* tinycvirt-tdx.h */

/* Session stages, as tinyctdx_status reports them. */
enum tinyctdx_stage {
    TINYCTDX_STAGE_FEEDING = 1,  /* created; pages still owed */
    TINYCTDX_STAGE_LAUNCHED = 2  /* measured and finalized    */
};

/* MRTD, the measurement TDH.MR.FINALIZE seals and
 * TDH.MNG.RD reads back: a SHA-384 digest. */
#define TINYCTDX_MEASUREMENT_SIZE 48u

struct tinyctdx_params {
    const char *image;  /* TD image name; resolved by the
                           service side's path rules, the same
                           rules the file service uses */
    uint16_t    hkid;   /* host key id for the TD, carried
                           into TDH.MNG.CREATE unchanged; the
                           id space is the host's to allocate,
                           as the SEV face's launch policy is
                           the program's to state */
};

/* Open a session: the service side opens the named image and
 * delivers its params page, the framework proves the TDX
 * module present and reads the TDCS size from it, creates
 * the TD, initializes it with the image's TD_PARAMS and
 * brings up its first vCPU.  On success *id_out holds the
 * session id and the session is in the FEEDING stage.  Fails
 * before any module state exists when the image cannot be
 * opened, and with TINYCVIRT_E_VENDOR / TINYCVIRT_E_NODEV
 * when the machine cannot run TDX at all. */
int tinyctdx_create(const struct tinyctdx_params *params,
                    uint32_t *id_out);

/* Feed the next batch of layout pages: asks the service side
 * for up to max_pages pages (at most TINYCTDX_BATCH_MAX, the
 * protocol constant in tinycsvc-proto.h), and for each page
 * issues the measured-add step (TDH.MEM.PAGE.ADD plus
 * TDH.MR.EXTEND over its chunks), populating SEPT pages on
 * demand ahead of the pages beneath them.  The number fed is
 * returned in *loaded_out; feeding past the end is not an
 * error - a call on a complete sequence feeds zero pages and
 * succeeds, so a program may simply load until loaded_out
 * comes back 0, then init.  A module refusal fails the call
 * with TINYCVIRT_E_IO (the module's raw status word is kept
 * in the session's status) and voids the session: the TD is
 * torn down and only destroy remains valid. */
int tinyctdx_load(uint32_t id, uint32_t max_pages,
                  uint32_t *loaded_out);

/* Finish the launch: TDH.MR.FINALIZE, then the MRTD readback.
 * Fails with TINYCVIRT_E_STATE while pages are still owed.
 * On success the measurement - the digest the module
 * computed over the image's TD_PARAMS and fed pages - is
 * copied to measurement, and the session is LAUNCHED. */
int tinyctdx_init(uint32_t id,
                  uint8_t measurement[TINYCTDX_MEASUREMENT_SIZE]);

/* The attestation material, in the shapes of the TDX face's
 * handoff (tinycvirt-tdx.h): a TD report is the guest's own
 * product (it issues TDG.MR.REPORT inside itself, binding 64
 * bytes of report data); nothing on the host side can mint
 * one.  What this face owns is the exchange: hand a report
 * the guest produced to the service side's quote exchange
 * and receive the quote. */
struct tinyctdx_report {
    uint8_t reportdata[64];
    uint8_t tdreport[1024];
};

/* Exchange the session's TD report for a quote through the
 * service side.  Valid only on a LAUNCHED session.  *quote_len
 * carries the quote buffer's capacity in and the quote's
 * size out.  The values are the quoting service's, relayed
 * unchanged; a service side with no quoting backend bound
 * answers -ENOSYS by name. */
int tinyctdx_quote(uint32_t id, const struct tinyctdx_report *report,
                   uint8_t *quote, uint32_t *quote_len);

/* The session's own bookkeeping.  A local read: it touches
 * neither the channel nor the module, and stays available
 * while the service is down. */
struct tinyctdx_status {
    uint32_t stage;          /* enum tinyctdx_stage */
    uint32_t pages_fed;      /* measured adds issued */
    uint32_t total_pages;    /* the layout's page count */
    uint64_t last_status;    /* raw status word of the last
                                leaf the module refused, 0 if
                                none */
    int      has_measurement;
    uint8_t  measurement[TINYCTDX_MEASUREMENT_SIZE];
};

int tinyctdx_status(uint32_t id, struct tinyctdx_status *st);

/* End the session: tear the TD down (when one exists),
 * release the session's bookkeeping and close the image on
 * the service side.  Every step is attempted even when an
 * earlier one fails; the first failure is returned.  The id
 * is invalid afterwards either way. */
int tinyctdx_destroy(uint32_t id);

/* The session's TD object, lent for running the launched
 * guest through tinycvirt-tdx.h (vCPU entry, exits, field
 * access).  Owned by the session: valid from a successful
 * init until destroy, and must not be destroyed through the
 * TDX face itself.  NULL for an unknown id or a session that
 * has not launched. */
struct tinycvirt_tdx_td *tinyctdx_td(uint32_t id);

#endif /* TINYCTDX_H */
