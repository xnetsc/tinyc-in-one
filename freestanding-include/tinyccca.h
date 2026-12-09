/* tinyccca.h - measured CCA realm launch as a library a flat
 * program drives one operation at a time.
 *
 * The lifecycle mirrors the shape the SEV assistant face
 * (tinycsev.h) defines, because the two facilities have the
 * same shape from the program's side of the glass: create a
 * session on a named image, load the measured content in
 * batches, finish (init) and run it, read the measurement,
 * destroy the session.  Each function here is one step of
 * that sequence and performs exactly one step's work; nothing
 * is batched behind the caller's back and no step runs ahead
 * of the call that names it.
 *
 * Who does what:
 *
 *   - The calling program manages: which image, under which
 *     VMID, how large each load batch is, what the
 *     measurement is compared against, when the realm runs
 *     and when the session ends.  Those decisions exist only
 *     here, in the program.
 *   - The framework executes: each call is performed here,
 *     on the flat side, against the realm manager through
 *     the secure-world face (tinycsec.h), in the same order
 *     and with the same parameters the one-shot sequences
 *     use - this face is that sequence cut at the call
 *     boundaries the program asked for, not a second realm
 *     implementation.  Every management call travels this
 *     library's interception station (the callback
 *     framework's client station), so a handler the program
 *     registered sees each call first, with the three-way
 *     decision the framework defines.  The measurement is
 *     the manager's, reported by the realm itself at run
 *     time (see tinyccca_run); the framework relays it
 *     unchanged and never reports a value of its own.
 *   - The service Linux supplies the realm image's pages: a
 *     framework component beside the service daemon holds
 *     the image the program named and answers page requests.
 *     It holds no policy and makes no decisions; the image
 *     is a flat binary the manager loads at realm IPA 0, so
 *     there is no boot configuration to pin beside it - the
 *     realm parameters are the program's, stated in the
 *     create call, in the open.
 *
 * The realm the launch produces runs beside the service
 * Linux, not inside it: it is this program's realm, created
 * and entered from here.  After a successful init the
 * program may also drive it through the secure-world face:
 * tinyccca_realm() lends the session's realm object for
 * that purpose; the session keeps ownership and destroy
 * releases it.
 *
 * The one place this face's lifecycle differs in timing
 * from the SEV face's is the measurement, and the
 * difference is the technology's, not the shape's: an SNP
 * launch digest is final at activation and init hands it
 * back, while a realm's initial measurement is the realm's
 * own attestation material - the manager gives it to the
 * realm, not to the host.  Here it arrives the way it
 * arrives at the lower faces: the realm reads it and
 * presents it in a host call during the run (the contract
 * stated at tinyccca_run), and tinyccca_status() reports it
 * from then on.
 *
 * Errors are the secure-world face's vocabulary
 * (TINYCSEC_E_* and the manager's own status values, from
 * tinycsec.h) for the execution steps, the virtualization
 * face's TINYCVIRT_E_STATE / TINYCVIRT_E_NOMEM for session
 * bookkeeping, and the channel's negative-errno vocabulary
 * for the steps that ride it: a service that is not READY
 * answers ENOTCONN at once, a session lost under a call
 * answers ECONNRESET, and an image the service side cannot
 * open answers with the opener's own negative errno.  A
 * machine with no realm manager answering answers
 * TINYCSEC_E_NO_RMM at the first step that would touch the
 * manager.  No step fakes success.
 */
#ifndef TINYCCCA_H
#define TINYCCCA_H

#include <stdint.h>

#include "tinycsec.h"   /* struct tinycsec_realm, the RMI
                         * run block, the error vocabulary */

struct tinycsec_rmi_rec_run;

/* The one failure that is this face's own: a run whose realm
 * exited in a way the standard disposition does not cover.
 * The exit record is kept in the session's status. */
#define TINYCCCA_E_EXIT (-210)

/* Session stages, as tinyccca_status reports them. */
enum tinyccca_stage {
    TINYCCCA_STAGE_FEEDING = 1,  /* created; pages still owed */
    TINYCCCA_STAGE_ACTIVE  = 2   /* finished and activated    */
};

/* The run-time exit hook's decision: continue with the
 * standard disposition, or stop the run here (the realm
 * stays loaded; tinyccca_destroy() is a separate call). */
enum tinyccca_exit_decision {
    TINYCCCA_EXIT_CONTINUE = 0,
    TINYCCCA_EXIT_STOP     = 1
};

struct tinyccca_params {
    const char *image;  /* realm image name; resolved by the
                           service side's path rules, the same
                           rules the file service uses */
    uint32_t    vmid;   /* the realm's VMID, carried into the
                           realm parameters unchanged; 0 is
                           the usual value */
    /* The execution context's entry state: the address
     * init starts it at, and the general registers x0..x7
     * it starts with.  Both default to what this face has
     * always done - entry at the image base (IPA 0) and
     * every register zero - so a session that states
     * neither launches exactly what it launched before.
     * A boot protocol that hands the realm a value states
     * it here, in the open, like the rest of the realm
     * parameters: the arm64 Linux protocol, for instance,
     * enters at the image base with the device tree's IPA
     * in x0 (entry_gprs[0]). */
    uint64_t    entry_pc;
    uint64_t    entry_gprs[8];
    /* Offered every REC exit with the live run block (the
     * secure-world face's own object) before the standard
     * disposition: inspect it, edit the entry half, then
     * decide.  NULL = the standard disposition alone:
     * complete host calls by re-entering, end the run when
     * the realm ends itself, fail by name on anything else.
     * The pair is copied into the session at create; it
     * need not outlive the create call. */
    int (*on_exit)(struct tinycsec_rmi_rec_run *run, void *ctx);
    void *ctx;
    /* The working memory the launch needs (the granule
     * pool).  0 = the face's built-in workspace, which is
     * sized for images up to 64 granules and is held by one
     * live session at a time (a create that needs it while
     * it is held fails with TINYCVIRT_E_NOMEM).  A caller
     * pool must be granule-aligned and span at least
     * the delegated range - (image granules + 40) * 4096
     * bytes, widened by one granule per 2 MiB of image
     * beyond the first 6 MiB for the wider stage-2 tree's
     * tables - plus the further 1 MiB + 128 KiB the
     * undelegated donation stock uses beyond it; the
     * built-in workspace already does. */
    uint64_t    pool_base;
    uint64_t    pool_size;
};

/* Open a session: the service side opens the named image
 * and reports its total page count, the framework delegates
 * the granule pool, creates the realm and initialises its
 * address space.  On success *id_out holds the session id
 * and the session is in the FEEDING stage.  Fails before
 * any manager state exists when the image cannot be opened,
 * and with TINYCSEC_E_NO_RMM when no realm manager answers.
 * A realm manager still in its initial state is activated
 * as part of this call - activation is the manager's own
 * bring-up step, and the session's later calls assume it. */
int tinyccca_create(const struct tinyccca_params *params,
                    uint32_t *id_out);

/* Feed the next batch of image pages: asks the service side
 * for up to max_pages pages (at most TINYCCCA_BATCH_MAX),
 * and issues one measured data creation per page, in image
 * order.  The number fed is returned in *loaded_out; feeding
 * past the end is not an error - a call on a complete
 * sequence feeds zero pages and succeeds, so a program may
 * simply load until loaded_out comes back 0, then init.  A
 * manager refusal fails the call with the manager's status
 * (kept in the session's status) and voids the session: the
 * realm is taken down and only destroy remains valid. */
int tinyccca_load(uint32_t id, uint32_t max_pages,
                  uint32_t *loaded_out);

/* Finish the launch: create the execution context, then
 * activate the realm.  Fails with TINYCVIRT_E_STATE while
 * pages are still owed.  On success the session is ACTIVE.
 * The realm's initial measurement is not handed back here -
 * it is the realm's own material, and arrives during the
 * run (see the note at the top of this header); read it
 * with tinyccca_status() after a run that carried it. */
int tinyccca_init(uint32_t id);

/* Run the realm until it ends, the caller's exit hook stops
 * the run, or an exit the standard disposition does not
 * cover fails the run by name (the exit record is kept in
 * the session's status).  The layer swallows no exit and
 * decides nothing beyond the lower face's own standard
 * dispositions.
 *
 * Measurement contract: a realm that wants its measurement
 * reported through this face reads its initial measurement
 * itself (RSI_MEASUREMENT_READ, index 0) and places the
 * eight result words in its host call's gprs[4..11]; the
 * run copies them into the session the first time a host
 * call carries them, and tinyccca_status() reports them
 * from then on.  This is a contract of this face, of the
 * same kind as the SEV face's fixed boot-item layout: it is
 * stated here, not discovered. */
int tinyccca_run(uint32_t id);

/* The session's own bookkeeping.  A local read: it touches
 * neither the channel nor the manager, and stays available
 * while the service is down. */
struct tinyccca_status {
    uint32_t stage;          /* enum tinyccca_stage */
    uint32_t pages_fed;      /* data creations issued */
    uint32_t total_pages;    /* the image's page count */
    uint32_t last_rmi_error; /* manager status of the last
                                failed step, 0 if none */
    int      has_measurement;
    uint8_t  measurement[64];/* the realm's initial
                                measurement, as the realm
                                reported it.  A byte array:
                                copy it out (memcpy); it is
                                not aligned for word reads */
    uint64_t last_exit_reason; /* the last REC exit's reason,
                                and its ESR, when a run ended
                                abnormally */
    uint64_t last_esr;
};

int tinyccca_status(uint32_t id, struct tinyccca_status *st);

/* End the session: terminate the realm (when it was
 * activated), destroy the execution context, unmap the
 * data, fold the tables, destroy the realm, hand the
 * granules back, and close the image on the service side.
 * Every step is attempted even when an earlier one fails;
 * the first failure is returned.  The id is invalid
 * afterwards either way. */
int tinyccca_destroy(uint32_t id);

/* The session's realm object, lent for driving the realm
 * through the secure-world face itself (tinycsec.h).  Owned
 * by the session: valid from a successful init until
 * destroy, and must not be torn down through the secure
 * face itself.  NULL for an unknown id or a session that
 * has not activated. */
struct tinycsec_realm *tinyccca_realm(uint32_t id);

#endif /* TINYCCCA_H */
