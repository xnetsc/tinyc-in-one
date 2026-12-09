/*
 * tinycplat-fwenv.h - constructing the CCA firmware
 * environment on an unlocked aarch64 machine: the library
 * face that takes the firmware itself as parameters and
 * installs it from a seat inside the boot chain.
 *
 * PLATFORM-SPECIFIC FACE - aarch64 only, and deliberately
 * NOT part of the cross-CPU uniform interface.  It exists
 * under exception class 2 of the interface rules (a step
 * only this CPU has): on Arm, the Realm Management Monitor
 * is loaded by firmware inside the boot chain, so a chain
 * seat can be handed TF-A and RMM images and asked to stand
 * the whole environment up.  The x86 confidential-computing
 * firmwares (the TDX module, the PSP firmware) are
 * vendor-signed and fused - the host side has no
 * "construct the firmware environment" step at all - and
 * the riscv TSM is platform firmware that the host side
 * does not construct either.  No other architecture's
 * headers carry this face or a shadow of it.
 *
 * What construction means here.  The caller occupies a
 * seat inside the boot chain (the project stub, an EL3
 * component position) on a machine whose chain is not
 * locked against it.  It hands this face the firmware
 * components as parameters - TF-A (the runtime image of an
 * ENABLE_RME=1 TF-A build for the platform), the RMM
 * image, and the normal-world payload the constructed
 * TF-A hands the machine to (the boot protocol requires
 * a payload entry; a caller with nothing to run passes a
 * park-loop image).  The face
 * places the images at the addresses the TF-A/RMM boot
 * protocol expects, sets the realm memory region aside,
 * builds the BL2-to-BL31 parameter handoff the protocol
 * defines, and enters TF-A exactly the way BL2 does (an
 * exception return with the parameter block in x0).  TF-A
 * then initialises the RMM through its resident RMMD and
 * enters the payload; the CCA client face (tinycsec.h)
 * works from there, unchanged.
 *
 * The library carries NO firmware.  No TF-A or RMM binary
 * is built in, bundled or fetched by the library itself;
 * every byte arrives through the caller's source:
 *
 *   - SRC_MEMORY: the components already sit in memory
 *     (the chain loader staged them); the options name
 *     each image's base and size.
 *   - SRC_FETCH: the components are pulled through a
 *     caller-supplied fetch callback, in whatever chunks
 *     the callback serves.  The intended backing for that
 *     callback is the service Linux: it alone owns storage
 *     (the resource-ownership rule - the flat side grows
 *     no filesystem for this), reads the firmware out of
 *     its files and streams it over the service channel;
 *     this face only ever sees byte ranges landing in the
 *     destination.
 *
 * Two layers, by the platform library rule - the same
 * shape as the TrustZone construction face
 * (tinycsec-fwenv.h), of which this face is the CCA
 * instance.  Layer 1 is the construction steps as named
 * functions over a caller-owned build state: setup (the
 * options resolved into the state), carve, place, handoff,
 * enter, and a status query that reports the construction's
 * state exactly - the convenience layer hides the
 * mechanisms, never the outcome.  The convenience entry
 * point, tinycplat_fwenv_build(), is one call: the caller
 * supplies the firmware source and an options structure
 * (every field has a default; a zeroed structure naming
 * the source is usable) and the whole sequence runs
 * underneath.  It is built only from the layer-1 steps,
 * drives the same build-state object they take, and holds
 * no state of its own; the two layers interleave - the
 * steps a caller drives by hand on its own build state
 * are the steps the convenience call drives on its.
 *
 * The platform constants below are the QEMU virt values
 * of the reference TF-A build (the platform the face is
 * proven on); every one of them is an option, overridable
 * per call, because they are properties of the TF-A build
 * the caller passes in, not of this library.
 *
 * Errors speak of the caller's firmware and this contract
 * only: the failing step records its code, the component
 * it concerns, what was expected, what was actually
 * delivered and a plain-language account of the difference
 * and the fix in the build state, and the info structure
 * reports them.
 */
#ifndef TINYCPLAT_FWENV_H
#define TINYCPLAT_FWENV_H

#include <stddef.h>
#include <stdint.h>

/* The components construction installs, in handoff order. */
#define TINYCPLAT_FWENV_COMP_TFA     0 /* TF-A runtime image
                                        * (BL31 of an RME
                                        * build)              */
#define TINYCPLAT_FWENV_COMP_RMM     1 /* the RMM image       */
#define TINYCPLAT_FWENV_COMP_PAYLOAD 2 /* normal-world payload
                                        * (BL33 position)     */
#define TINYCPLAT_FWENV_NCOMP        3

/* Where the component bytes come from.  The options
 * fields belong to exactly one source each, and the
 * contract is strict about it (see the options struct):
 * a field that belongs to a source the caller did not
 * select must be left zero - setting one is refused by
 * name at setup, never silently ignored. */
#define TINYCPLAT_FWENV_SRC_NONE   0   /* no source: only the
                                        * steps that need no
                                        * bytes are usable    */
#define TINYCPLAT_FWENV_SRC_MEMORY 1   /* options.image[]
                                        * names the bytes     */
#define TINYCPLAT_FWENV_SRC_FETCH  2   /* options.fetch pulls
                                        * the bytes           */

/* Error codes.  A failing step records its code (with the
 * expected/actual pair and the detail) in the build
 * state; tinycplat_fwenv_info_get() reports them. */
#define TINYCPLAT_FWENV_OK          0
#define TINYCPLAT_FWENV_E_INVAL   (-1) /* an argument breaks
                                        * the contract (bad
                                        * component, bad
                                        * source, a field set
                                        * for a source that
                                        * was not selected,
                                        * overlapping
                                        * regions, ...)       */
#define TINYCPLAT_FWENV_E_EMPTY   (-2) /* a component
                                        * delivered no bytes,
                                        * or bytes that are
                                        * plainly not a
                                        * firmware image      */
#define TINYCPLAT_FWENV_E_TOOBIG  (-3) /* a component does
                                        * not fit the region
                                        * the platform
                                        * reserves for it     */
#define TINYCPLAT_FWENV_E_SOURCE  (-4) /* the byte source
                                        * failed or ended
                                        * the stream early    */
#define TINYCPLAT_FWENV_E_STATE   (-5) /* the step sequence
                                        * is out of order
                                        * (enter before the
                                        * handoff exists)     */

/* Platform defaults: QEMU virt, matching the reference
 * TF-A build (plat/qemu platform_def.h).  All overridable
 * through the options struct. */
#define TINYCPLAT_FWENV_DEF_TFA_ADDR   0x0e090000ull /* BL31_BASE */
#define TINYCPLAT_FWENV_DEF_TFA_MAX    0x00070000ull /* BL31 span */
#define TINYCPLAT_FWENV_DEF_REALM_BASE 0x40100000ull /* REALM_DRAM_BASE */
#define TINYCPLAT_FWENV_DEF_REALM_SIZE 0x01800000ull /* 24 MiB */
#define TINYCPLAT_FWENV_DEF_RMM_MAX    0x00800000ull /* payload limit */
#define TINYCPLAT_FWENV_DEF_PAYLOAD_ADDR 0x60000000ull /* NS image base */
#define TINYCPLAT_FWENV_DEF_PAYLOAD_MAX  0x10000000ull
#define TINYCPLAT_FWENV_DEF_HANDOFF_ADDR 0x41a00000ull /* scratch page
                                        * above the realm
                                        * region              */

/* Construction stages: where a build stands.  The status
 * query and the convenience call's info report the stage
 * reached, including on failure - the caller can see
 * exactly how far the construction got. */
enum tinycplat_fwenv_stage {
    TINYCPLAT_FWENV_EMPTY  = 0, /* nothing done yet          */
    TINYCPLAT_FWENV_SETUP  = 1, /* options resolved          */
    TINYCPLAT_FWENV_CARVED = 2, /* realm region set aside    */
    TINYCPLAT_FWENV_PLACED = 3, /* every component placed    */
    TINYCPLAT_FWENV_READY  = 4  /* handoff built: enter next */
};

/* One component already in memory (SRC_MEMORY). */
struct tinycplat_fwenv_image {
    const void *base;
    uint64_t    size;
};

/* SRC_FETCH byte source.  fetch() fills dst[0..*got)
 * with the component's bytes starting at offset; *got is
 * the number of bytes delivered, which may be less than
 * want (a short read is not the end); *got == 0 marks the
 * end of the component.  Returns 0 on success, negative
 * on failure.  size() reports a component's total size
 * when the source knows it (it may be NULL: the stream
 * is then read to its end and measured as it lands). */
typedef int (*tinycplat_fwenv_fetch_fn)(void *ctx, int component,
                                        uint64_t offset,
                                        void *dst, uint64_t want,
                                        uint64_t *got);
typedef int (*tinycplat_fwenv_size_fn)(void *ctx, int component,
                                       uint64_t *size);

struct tinycplat_fwenv_options {
    /* Placement.  Every field left zero takes the
     * platform default named above. */
    uint64_t tfa_addr;        /* TF-A load address        */
    uint64_t tfa_max;         /* TF-A region size         */
    uint64_t realm_base;      /* realm region base        */
    uint64_t realm_size;      /* realm region size        */
    uint64_t rmm_max;         /* RMM payload limit inside
                               * the realm region         */
    uint64_t payload_addr;    /* payload load address     */
    uint64_t payload_max;     /* payload region size      */
    uint64_t handoff_addr;    /* where the parameter
                               * block is built           */
    /* The byte source.  Each field below belongs to the
     * source named beside it; for any other source it
     * must be zero/NULL.  Setup refuses the construction
     * (TINYCPLAT_FWENV_E_INVAL, naming the field) when a
     * field is set for a source that was not selected -
     * it is never silently ignored. */
    int source;               /* a TINYCPLAT_FWENV_SRC_*  */
    /* SRC_MEMORY only: the staged components. */
    struct tinycplat_fwenv_image image[TINYCPLAT_FWENV_NCOMP];
    /* SRC_FETCH only: the byte source and its context. */
    tinycplat_fwenv_fetch_fn fetch;
    tinycplat_fwenv_size_fn  component_size; /* may be NULL */
    void *source_ctx;
};

/* The live construction state.  The caller owns the
 * storage; every step below reads and writes this one
 * object - there is no second copy, and the convenience
 * layer drives the same object the caller hands it. */
struct tinycplat_fwenv_build {
    int      stage;           /* enum tinycplat_fwenv_stage */
    /* The placement map, resolved from the options by
     * the setup step (a zero field there took the
     * platform default named in this header). */
    uint64_t tfa_addr;
    uint64_t tfa_max;
    uint64_t realm_base;
    uint64_t realm_size;
    uint64_t rmm_max;
    uint64_t payload_addr;
    uint64_t payload_max;
    uint64_t handoff_addr;
    /* The byte source, recorded by the setup step. */
    int      source;          /* a TINYCPLAT_FWENV_SRC_*  */
    struct tinycplat_fwenv_image image[TINYCPLAT_FWENV_NCOMP];
    tinycplat_fwenv_fetch_fn fetch;
    tinycplat_fwenv_size_fn  component_size;
    void    *source_ctx;
    /* Progress. */
    uint64_t placed_size[TINYCPLAT_FWENV_NCOMP];
    int      carved;          /* the realm region is set
                               * aside                    */
    int      handoff_built;   /* the parameter block exists */
    int      ready;           /* everything enter() needs
                               * is in place              */
    /* The last failing step's record: its code, the
     * component it concerns (-1 when it concerns none),
     * what the contract expected, what was actually
     * delivered, and a plain-language account of the
     * difference and the fix. */
    int      fail_rc;
    int      fail_component;
    uint64_t fail_expected;
    uint64_t fail_actual;
    char     fail_detail[192];
};

/* The construction's outcome, as the status query and
 * the convenience call report it: the consequences are
 * all here - how far it got, what was placed, whether
 * the environment is ready to enter, and, on failure,
 * the code, the component, the expected/actual pair and
 * the plain-language detail. */
struct tinycplat_fwenv_info {
    int      stage;           /* enum tinycplat_fwenv_stage */
    uint64_t placed_size[TINYCPLAT_FWENV_NCOMP];
    uint64_t realm_base;
    uint64_t realm_size;
    int      carved;
    int      handoff_built;
    int      ready;
    int      fail_rc;         /* 0, or the failing code   */
    int      fail_component;  /* -1 when it concerns none */
    uint64_t fail_expected;   /* what the contract expected */
    uint64_t fail_actual;     /* what was actually handed
                               * over                     */
    char     fail_detail[192];
};

/* =================================================================
 * Layer 1: the construction steps
 * ================================================================= */

/* Reset a build state to TINYCPLAT_FWENV_EMPTY. */
void tinycplat_fwenv_build_init(struct tinycplat_fwenv_build *b);

/* Step 1 - setup: validate the options against this
 * contract and resolve them into the build state (every
 * zero placement field takes its platform default; the
 * source and its fields are recorded for the later
 * steps).  The source discipline is enforced here: a
 * field set for a source that was not selected is
 * refused by name (TINYCPLAT_FWENV_E_INVAL, with the
 * field's value as the actual), as is a source value
 * outside TINYCPLAT_FWENV_SRC_*.  The steps below read
 * only the build state; this step is how an options
 * structure gets into it. */
int tinycplat_fwenv_setup(struct tinycplat_fwenv_build *b,
                          const struct tinycplat_fwenv_options *o);

/* Step 2 - carve: set the realm region aside: validate
 * it against the placement map (it must not collide with
 * the TF-A region, the payload or the handoff block) and
 * clear it, so the RMM and the granule pool start from a
 * known state. */
int tinycplat_fwenv_carve(struct tinycplat_fwenv_build *b);

/* Step 3 - place: bring one component's bytes from the
 * build's source and place them at the address the boot
 * protocol expects, with the region's size limit
 * enforced and the placed range made visible to
 * instruction fetch. */
int tinycplat_fwenv_place(struct tinycplat_fwenv_build *b,
                          int component);

/* Step 4 - handoff: build the BL2-to-BL31 parameter
 * block (the image list TF-A's early setup walks) at the
 * handoff address, from what has been placed.  Requires
 * every component placed. */
int tinycplat_fwenv_handoff(struct tinycplat_fwenv_build *b);

/* Step 5 - enter: enter the constructed TF-A the way
 * BL2 enters BL31: an exception return to the TF-A entry
 * with the parameter block in x0.  Does not return on
 * success; returns a code (recorded in the build state)
 * when the environment is not ready. */
int tinycplat_fwenv_enter(struct tinycplat_fwenv_build *b);

/* The construction's state, exactly as it stands. */
void tinycplat_fwenv_info_get(const struct tinycplat_fwenv_build *b,
                              struct tinycplat_fwenv_info *info);

/* =================================================================
 * Convenience: the whole construction in one call
 *
 * tinycplat_fwenv_build() performs setup, carve, place
 * (every component), handoff and enter - the layer-1
 * calls in the protocol's order, over one build state,
 * with no capability of its own.  On success it does not
 * return (the constructed TF-A owns the machine).  On
 * failure it returns the failing step's code and *info
 * reports how far construction got and why it stopped,
 * in terms of the firmware and options the caller
 * passed.
 * ================================================================= */
int tinycplat_fwenv_build(const struct tinycplat_fwenv_options *opts,
                          struct tinycplat_fwenv_info *info);

#endif /* TINYCPLAT_FWENV_H */
