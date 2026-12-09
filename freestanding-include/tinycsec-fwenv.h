/*
 * tinycsec-fwenv.h - constructing the TrustZone firmware
 * environment, as a library surface: the caller hands over a
 * secure-world component image (OP-TEE, or any component that
 * speaks the monitor contract of tinycsec.h) and the library
 * builds the environment around it - the monitor initialised,
 * the SMC dispatch published, the component loaded into its
 * slot in the secure window and started, the callback
 * framework's interception station in place - so the normal
 * world can then call secure-world services.
 *
 * The firmware is the caller's: it arrives as a parameter,
 * either as a memory image (pointer and length) or fed through
 * the delivery channel by the service side - the side that
 * owns the machine's storage (the service Linux of the
 * co-resident composition) reads the component out of its
 * storage and pushes it, chunk by chunk, over the channel;
 * the monitor side lands the bytes in a staging area the
 * caller designates and loads the component from there.  The
 * library bundles no firmware of its own and fixes no
 * component: what runs in the secure world is exactly the
 * image the caller passed.
 *
 * Two layers, by the platform library rule.  Layer 1 is the
 * construction steps as named functions over a caller-owned
 * build state: monitor setup, image intake (memory or
 * channel), load, start, station installation, and a status
 * query that reports the construction's state exactly - the
 * convenience layer hides the mechanisms, never the outcome.
 * The convenience entry point, tinycsec_fwenv_build(), is one
 * call: the caller supplies the firmware and an options
 * structure (every field has a default; a zeroed structure is
 * usable) and the whole sequence runs underneath.  It is
 * built only from the layer-1 steps, shares their state
 * object, and holds no state of its own; the two layers
 * interleave - a construction begun by hand can be finished
 * by the convenience call's later steps and vice versa.
 *
 * This surface is aarch64-only, and deliberately so: a secure
 * world component loaded by the in-chain monitor is the Arm
 * TrustZone shape.  No other CPU in this library has such a
 * step - there is nothing here to mirror into the other
 * architectures' sections, and no shadow of this surface
 * exists in their headers.  (Interface exception, class 2:
 * a step only this CPU has.)
 *
 * Errors speak of the caller's firmware and the construction
 * contract only: what was expected, what was actually handed
 * over, and what to change.  Image verdicts are the loader's
 * own codes from tinycsec.h (TINYCSEC_E_MAGIC and family);
 * this surface adds the codes below for its own contract, and
 * the info structure carries the expected/actual pair for the
 * failures where a pair exists.
 *
 * This face is the TrustZone instance of the library's
 * firmware-environment construction family; the CCA instance
 * is tinycplat-fwenv.h.  The two share one shape - caller-
 * owned build state, the named steps, a single info
 * structure, the one-call convenience build - and one
 * parameter discipline: the options fields belong to exactly
 * one source each (see the options structure), a field set
 * for a source that was not selected is refused by name, and
 * an unknown flag bit is refused by name.  Nothing a caller
 * sets is ever silently ignored.
 */
#ifndef TINYCSEC_FWENV_H
#define TINYCSEC_FWENV_H

#include <stddef.h>
#include <stdint.h>

#include "tinycsec.h"
#include "tinycsecfw.h"

/* Construction stages: where a build stands.  The status
 * query and the convenience call's info report the stage
 * reached, including on failure - the caller can see exactly
 * how far the construction got. */
enum tinycsec_fwenv_stage {
    TINYCSEC_FWENV_EMPTY   = 0, /* nothing done yet            */
    TINYCSEC_FWENV_SETUP   = 1, /* monitor up, dispatch live   */
    TINYCSEC_FWENV_SOURCED = 2, /* component image in hand     */
    TINYCSEC_FWENV_LOADED  = 3, /* component in its slot       */
    TINYCSEC_FWENV_STARTED = 4, /* component reported done     */
    TINYCSEC_FWENV_READY   = 5  /* station in place: complete  */
};

/* This surface's own contract codes.  Image-format verdicts
 * stay the loader's (tinycsec.h). */
#define TINYCSEC_FWENV_E_SOURCE  (-16) /* no usable image source */
#define TINYCSEC_FWENV_E_STAGING (-17) /* image exceeds staging  */
#define TINYCSEC_FWENV_E_CHAN    (-18) /* channel protocol broke */
#define TINYCSEC_FWENV_E_STATE   (-19) /* step called out of order */
#define TINYCSEC_FWENV_E_FIELD   (-20) /* a field set for a source
                                        * that was not selected  */

/* The construction's outcome, as the status query and the
 * convenience call report it: the consequences are all here -
 * how far it got, whether the component is live and where,
 * how many bytes arrived over the channel, and, on failure,
 * the code plus the expected/actual pair where one exists
 * (staging capacity vs image size; declared vs received
 * bytes). */
struct tinycsec_fwenv_info {
    int      stage;            /* enum tinycsec_fwenv_stage    */
    int      component_ready;  /* resident component started   */
    uint64_t component_entry;  /* its init entry (load address)*/
    uint64_t component_vectors;/* its published vector table   */
    uint64_t image_size;       /* image bytes accepted         */
    uint64_t transferred;      /* bytes landed via the channel */
    int      station_installed;/* the framework holds the
                                * monitor's station            */
    int      fail_rc;          /* 0, or the failing code       */
    uint64_t fail_expected;    /* what the contract expected   */
    uint64_t fail_actual;      /* what was actually handed over*/
};

/* =================================================================
 * Layer 1: the construction steps
 * ================================================================= */

/* The live construction state.  The caller owns the storage;
 * every step below reads and writes this one object - there
 * is no second copy, and the convenience layer drives the
 * same object the caller hands it. */
struct tinycsec_fwenv_build {
    int      stage;            /* enum tinycsec_fwenv_stage    */
    const void *image;         /* memory source: the image     */
    uint64_t image_size;       /* ... and its length           */
    uint64_t staging_addr;     /* channel source: landing area */
    uint64_t staging_size;
    uint64_t received;         /* channel bytes landed so far  */
    int      chan_armed;       /* the channel station is ours  */
    int      from_staging;     /* load reads the staging area  */
    uint64_t dtb;              /* component boot argument      */
    uint64_t init_sp;          /* component init stack         */
    struct tinycsec_sync_ctx *sync;   /* entry scratch         */
    volatile uint64_t *handoff;       /* the glue's table       */
    int      fail_rc;          /* last failing step's code     */
    uint64_t fail_expected;    /* ... its expected/actual pair */
    uint64_t fail_actual;
};

/* Reset a build state to TINYCSEC_FWENV_EMPTY. */
void tinycsec_fwenv_build_init(struct tinycsec_fwenv_build *b);

/* Step 1 - monitor setup: initialise the monitor, set the
 * secure window, publish the library's dispatch entry in the
 * hand-off table (slot 2, the boot glue's contract), and
 * record the entry scratch (sync context and hand-off table)
 * the later steps use.  handoff may be NULL, in which case
 * the platform boot stub's table is meant (the address the
 * stubs of this library use); sync may be NULL, in which case
 * the step functions use a library-owned scratch context.
 * Call once per construction, before any world is entered. */
int tinycsec_fwenv_monitor_setup(struct tinycsec_fwenv_build *b,
                                 uint64_t window_base,
                                 uint64_t window_size,
                                 struct tinycsec_sync_ctx *sync,
                                 volatile uint64_t *handoff);

/* Step 2, memory source - take the component image the
 * caller hands over: the header is parsed and validated now
 * (the loader's verdicts: TINYCSEC_E_MAGIC / _E_VERSION /
 * _E_ARCH / _E_RANGE / _E_INVAL, speaking of the image the
 * caller passed), nothing is copied yet.  The image must
 * outlive the construction (the load step reads it). */
int tinycsec_fwenv_take_image(struct tinycsec_fwenv_build *b,
                              const void *data, uint64_t size);

/* Step 2, channel source - arm the delivery channel into the
 * staging area [staging_addr, staging_addr + staging_size):
 * the monitor's vendor-service station becomes this build's
 * channel endpoint.  The service side then pushes the image
 * with the channel calls below; tinycsec_fwenv_chan_run()
 * drives one such transfer to completion. */
int tinycsec_fwenv_chan_arm(struct tinycsec_fwenv_build *b,
                            uint64_t staging_addr,
                            uint64_t staging_size);

/* Drive one channel transfer: synchronously enter the
 * service-side agent (a non-secure entry point the caller
 * names: entry, stack, and one argument word - in the
 * co-resident composition this is the service side's channel
 * endpoint, entered on demand) and return when it commits
 * the transfer.  The agent pushes the image with the channel
 * calls; on success the build holds the whole image in its
 * staging area and the stage is TINYCSEC_FWENV_SOURCED.
 * Returns 0, or the channel's verdict (TINYCSEC_FWENV_E_CHAN
 * for a short or out-of-order transfer,
 * TINYCSEC_FWENV_E_STAGING when the declared size exceeds
 * the staging area - the info query then carries the pair). */
int tinycsec_fwenv_chan_run(struct tinycsec_fwenv_build *b,
                            uint64_t agent_entry, uint64_t agent_sp,
                            uint64_t agent_arg);

/* Release the channel station (the monitor's vendor-service
 * station returns to unclaimed).  A construction that armed
 * the channel disarms it when the transfer is done or
 * abandoned; the convenience call does this itself. */
void tinycsec_fwenv_chan_disarm(struct tinycsec_fwenv_build *b);

/* The channel calls, for the service side's agent (and named
 * here so the protocol has one definition): vendor EL3
 * service calls, issued as SMCs.  BEGIN declares the total
 * image size; WRITE lands one chunk - the chunk's bytes sit
 * in the shared window whose address the call passes, the
 * monitor copies them into the staging area at the given
 * offset, writes must arrive in order; COMMIT ends the
 * transfer and completes the entry chan_run() is waiting in:
 * its verdict is 0 when the whole declared image landed, and
 * otherwise the first failure the transfer recorded (a
 * staging refusal at BEGIN, an out-of-order WRITE, a short
 * COMMIT) - so an agent whose BEGIN or WRITE failed stops
 * pushing and issues COMMIT to hand the failure back.  Each
 * call returns 0 or a negative code in x[0]; COMMIT itself
 * does not return to the agent. */
#define TINYCSEC_FWENV_CHAN_BEGIN  0xC7001000u
#define TINYCSEC_FWENV_CHAN_WRITE  0xC7001001u
#define TINYCSEC_FWENV_CHAN_COMMIT 0xC7001002u

/* Step 3 - load: copy the component (from the taken memory
 * image, or from the staging area after a channel transfer)
 * to its load addresses in the secure window and register it
 * resident in the monitor's slot.  The loader's verdicts
 * apply, as at intake. */
int tinycsec_fwenv_load(struct tinycsec_fwenv_build *b);

/* Step 4 - start: the synchronous init entry (the component
 * reports ENTRY_DONE with its vector table).  dtb is the
 * system device-tree address handed to the component as its
 * boot argument (0 for none); init_sp is its entry stack -
 * 0 selects the library default, the top of the secure
 * window's first megabyte.  Both are recorded in the build
 * by the convenience call from its options; layer-1 callers
 * set the build's fields directly before this step. */
int tinycsec_fwenv_start(struct tinycsec_fwenv_build *b);

/* Step 5 - the interception station: the callback framework
 * (tinycsecfw.h) takes the monitor's station, so component
 * calls are offered to registered handlers from here on.
 * Built from tinycsecfw_install(). */
int tinycsec_fwenv_station_install(struct tinycsec_fwenv_build *b);

/* The construction's state, exactly as it stands. */
void tinycsec_fwenv_info_get(const struct tinycsec_fwenv_build *b,
                             struct tinycsec_fwenv_info *info);

/* =================================================================
 * Convenience: the whole construction in one call
 * ================================================================= */

enum tinycsec_fwenv_source {
    TINYCSEC_FWENV_SOURCE_MEMORY  = 0, /* image in caller memory */
    TINYCSEC_FWENV_SOURCE_CHANNEL = 1  /* pushed by the service
                                        * side over the channel  */
};

/* Construction flags; 0 is the full default construction.
 * A bit outside this mask is refused by name
 * (TINYCSEC_E_INVAL, the info pair carrying the known mask
 * as the expected value and the flags as handed over as
 * the actual) - never silently ignored. */
#define TINYCSEC_FWENV_F_NO_STATION     0x1u /* leave the monitor's
                                              * station unclaimed  */
#define TINYCSEC_FWENV_F_KEEP_MONITOR   0x2u /* the monitor is
                                              * already initialised:
                                              * do not reset it    */
#define TINYCSEC_FWENV_F_ALL            0x3u /* every known flag  */

/* The options: every field has a default, and a zeroed
 * structure with the image filled in is a complete request.
 * The source fields belong to exactly one source each, as
 * marked below; for the other source they must be zero.
 * The convenience call checks this before anything is set
 * up: a field set for a source that was not selected is
 * refused with TINYCSEC_FWENV_E_FIELD (the info pair
 * carrying 0 as the expected value and the field's value
 * as the actual) - never silently ignored. */
struct tinycsec_fwenv_options {
    uint64_t window_base;      /* secure window; both zero =   */
    uint64_t window_size;      /*   keep the window already set */
    uint64_t dtb;              /* component's DTB, 0 = none    */
    uint64_t init_sp;          /* 0 = the library default      */
    struct tinycsec_sync_ctx *sync;   /* 0 = library scratch   */
    volatile uint64_t *handoff;       /* 0 = the boot stub's
                                       * hand-off table         */
    uint32_t flags;            /* 0 = full construction; bits
                                * outside TINYCSEC_FWENV_F_ALL
                                * are refused                  */
    int      source;           /* enum tinycsec_fwenv_source   */
    /* SOURCE_MEMORY only: the component image, caller's
     * memory.  Must be zero under SOURCE_CHANNEL. */
    const void *image;
    uint64_t    image_size;
    /* SOURCE_CHANNEL only: where the pushed bytes land, and
     * the service side's channel endpoint to enter for the
     * transfer (entry, stack, argument word).  Must all be
     * zero under SOURCE_MEMORY. */
    uint64_t    staging_addr;
    uint64_t    staging_size;
    uint64_t    agent_entry;
    uint64_t    agent_sp;
    uint64_t    agent_arg;
};

/* One call: the options are validated first (the source
 * discipline and the flag mask above; a refusal there has
 * set nothing up and the info stage is still EMPTY), then
 * monitor setup (unless F_KEEP_MONITOR), image
 * intake from the named source (a channel transfer is driven
 * to completion inside the call), load, start, and the
 * interception station (unless F_NO_STATION).  On return,
 * *info reports the outcome exactly - on success the stage
 * is TINYCSEC_FWENV_READY (or _STARTED with F_NO_STATION)
 * and the component is live; on failure the stage and the
 * failing code say where it stopped and why, in terms of
 * the firmware and options the caller passed.  Built only
 * from the layer-1 steps above. */
int tinycsec_fwenv_build(const struct tinycsec_fwenv_options *opts,
                         struct tinycsec_fwenv_info *info);

#endif /* TINYCSEC_FWENV_H */
