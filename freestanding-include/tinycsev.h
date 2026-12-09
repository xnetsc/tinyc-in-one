/* tinycsev.h - measured SEV-SNP launch as a library a flat
 * program drives one operation at a time.
 *
 * The lifecycle mirrors the shape a C program uses to consume
 * an SGX enclave - create a session, load the measured content
 * in batches, finish (init) and receive the measurement, ask
 * for the attestation report (quote), destroy the session -
 * because the two facilities have the same shape from the
 * program's side of the glass: content goes in page by page
 * under a digest, the digest comes back at the end, and a
 * report binds the digest afterwards.  Each function here is
 * one step of that sequence and performs exactly one step's
 * work; nothing is batched behind the caller's back and no
 * step runs ahead of the call that names it.
 *
 * Who does what:
 *
 *   - The calling program manages: which image, under which
 *     launch policy, how large each load batch is, what the
 *     measurement is compared against, when the guest runs
 *     and when the session ends.  Those decisions exist only
 *     here, in the program.
 *   - The framework executes: each call is carried over the
 *     service channel to the framework's built-in execution
 *     face, which performs the step against the AMD PSP
 *     through the SEV face (tinycvirt-sev.h) and returns the
 *     result.  The measurement and the report are produced by
 *     the firmware; the framework relays them unchanged and
 *     never reports a value of its own.
 *   - The service Linux supplies the boot image's pages: a
 *     framework component beside the service daemon holds the
 *     image the program named and answers page requests.  It
 *     holds no policy and makes no decisions; the boot
 *     configuration the measurement pins travels inside the
 *     image itself (tinycsev_image_hdr, tinycsvc-proto.h), so
 *     it cannot be restated - or quietly changed - by any
 *     caller.
 *
 * The guest the launch produces runs beside the service VM,
 * not inside it.  After a successful init the program may run
 * it through the SEV face: tinycsev_vm() lends the session's
 * VM object for that purpose; the session keeps ownership and
 * destroy releases it.
 *
 * Errors are the virtualization face's vocabulary
 * (TINYCVIRT_E_* from tinycvirt.h / tinycvirt-sev.h /
 * tinycvirt-plat.h) for the execution steps, and the channel's
 * negative-errno vocabulary for the steps that ride it: a
 * service that is not READY answers ENOTCONN at once, a
 * session lost under a call answers ECONNRESET, and an image
 * the service side cannot open answers with the opener's own
 * negative errno.  A machine without SNP answers
 * TINYCVIRT_E_NODEV at the first step that would touch the
 * firmware; a machine of another vendor answers
 * TINYCVIRT_E_VENDOR.  No step fakes success.
 */
#ifndef TINYCSEV_H
#define TINYCSEV_H

#include <stdint.h>

#include "tinycsha384.h"   /* TINYCSHA384_DIGEST_SIZE */

struct tinycvirt_amd_vm;   /* tinycvirt-sev.h */

/* Session stages, as tinycsev_status reports them. */
enum tinycsev_stage {
    TINYCSEV_STAGE_FEEDING = 1,  /* created; pages still owed */
    TINYCSEV_STAGE_LAUNCHED = 2  /* finished and activated    */
};

struct tinycsev_params {
    const char *image;  /* boot image name; resolved by the
                           service side's path rules, the same
                           rules the file service uses */
    uint64_t    policy; /* SNP launch policy, carried into
                           LAUNCH_START unchanged (the policy
                           bits are tinycvirt-sev.h's) */
};

/* Open a session: the service side opens the named image and
 * reports the layout's total page count, the framework
 * creates the guest bookkeeping, the firmware guest context
 * and the launch start.  On success *id_out holds the session
 * id and the session is in the FEEDING stage.  Fails before
 * any firmware state exists when the image cannot be opened,
 * and with TINYCVIRT_E_VENDOR / TINYCVIRT_E_NODEV when the
 * machine cannot run SNP at all. */
int tinycsev_create(const struct tinycsev_params *params,
                    uint32_t *id_out);

/* Feed the next batch of layout pages: asks the service side
 * for up to max_pages pages (at most TINYCSEV_BATCH_MAX), and
 * issues one LAUNCH_UPDATE per page, in layout order.  The
 * number fed is returned in *loaded_out; feeding past the end
 * is not an error - a call on a complete sequence feeds zero
 * pages and succeeds, so a program may simply load until
 * loaded_out comes back 0, then init.  A firmware refusal
 * fails the call with TINYCVIRT_E_IO (the firmware status is
 * kept in the session's status) and voids the session: the
 * context is decommissioned and only destroy remains valid. */
int tinycsev_load(uint32_t id, uint32_t max_pages,
                  uint32_t *loaded_out);

/* Finish the launch: LAUNCH_FINISH, then activation.  Fails
 * with TINYCVIRT_E_STATE while pages are still owed.  On
 * success the launch digest - the measurement the firmware
 * computed over the fed pages, identical to what
 * tinycsnp_measure computes for the same boot image - is
 * copied to measurement, and the session is LAUNCHED. */
int tinycsev_init(uint32_t id,
                  uint8_t measurement[TINYCSHA384_DIGEST_SIZE]);

/* The attestation material the firmware holds for the
 * launched guest, as the SNP guest-status response carries
 * it: the launch policy in force and the measurement the
 * report binds.  The values are the firmware's, relayed
 * unchanged. */
struct tinycsev_report {
    uint64_t policy;
    uint8_t  measurement[TINYCSHA384_DIGEST_SIZE];
    uint8_t  host_data[32];
};

/* Ask the firmware for the guest's status and copy its
 * report fields out.  Valid only on a LAUNCHED session. */
int tinycsev_quote(uint32_t id, struct tinycsev_report *report);

/* The session's own bookkeeping.  A local read: it touches
 * neither the channel nor the firmware, and stays available
 * while the service is down. */
struct tinycsev_status {
    uint32_t stage;          /* enum tinycsev_stage */
    uint32_t pages_fed;      /* LAUNCH_UPDATEs issued */
    uint32_t total_pages;    /* the layout's page count */
    uint32_t last_fw_error;  /* firmware status of the last
                                failed command, 0 if none */
    int      has_measurement;
    uint8_t  measurement[TINYCSHA384_DIGEST_SIZE];
};

int tinycsev_status(uint32_t id, struct tinycsev_status *st);

/* End the session: decommission the firmware context (when
 * one exists), release the guest bookkeeping and the ASID,
 * and close the image on the service side.  Every step is
 * attempted even when an earlier one fails; the first failure
 * is returned.  The id is invalid afterwards either way. */
int tinycsev_destroy(uint32_t id);

/* The session's VM object, lent for running the launched
 * guest through tinycvirt-sev.h (vCPU creation, exits, guest
 * requests).  Owned by the session: valid from a successful
 * init until destroy, and must not be terminated or destroyed
 * through the SEV face itself.  NULL for an unknown id or a
 * session that has not launched. */
struct tinycvirt_amd_vm *tinycsev_vm(uint32_t id);

#endif /* TINYCSEV_H */
