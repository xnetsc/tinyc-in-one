/* tinycplat-cc.h - confidential computing, the convenience
 * face: detection and loading as one call each, in words a
 * programmer does not need firmware vocabulary for.
 *
 * The layer underneath this face speaks of vendors, firmware
 * chains, granule pools, launch policies and manager stacks,
 * because that is what the mechanisms are.  Most programs do
 * not want any of that: they want to know whether this machine
 * can keep a workload confidential, and to start one.  This
 * face answers exactly those two questions:
 *
 *   tinycplat_cc_detect() - one call, one plain conclusion:
 *     which technology would be used, whether a workload can
 *     run, whether the stack measures what was loaded, and
 *     what the program gives up when the answer is partial.
 *   tinycplat_cc_load()   - one call: hand over an image and
 *     it is measured and started by whatever technology the
 *     machine has, following the same selection.
 *
 * One interface for every CPU, and one header: this file is
 * identical on x86_64, aarch64 and riscv64 - the same
 * function prototypes, the same conclusion structure, the
 * same image and options structures, the same enums and the
 * same semantics; only the library implementation differs,
 * because instruction sets differ.  Which technology
 * applies (SGX, TDX, SEV, CCA, TrustZone) and every
 * architecture difference live underneath.  User code never
 * branches per CPU.
 *
 * The options structure carries one value set per
 * technology - the SEV launch policy, the CCA exit hook -
 * on every CPU.  The exit handlers it names are the lower
 * faces' own handler types, named by pointer: an exit
 * record is the lower face's own state object, and a
 * translated copy in this header would be a shadow of it,
 * breaking the wrap-style editing the lower faces
 * guarantee (inspect the exit, forward it, edit the result
 * on the way back).  A value for a technology the machine
 * did not select is never silently accepted: load fails
 * by name when one is set.  The one architecture-shaped
 * thing in this header is the handle's tail: the lower
 * faces' own state objects live there, and their layouts
 * are the hardware's (register frames, manager parameter
 * blocks) - the same licence the platform library's own
 * headers take for register-frame structures.
 *
 * The convenience layer is built only from the lower faces
 * (the platform query, the SEV face, the secure-world face,
 * the callback framework) and holds no capability they do
 * not have.  What it does on the caller's behalf is spelled
 * out per function below: it hides mechanism, never
 * consequences.  Every field of the conclusion structure is
 * a measured fact about the composition the call leaves
 * behind, and a capability that is not there is reported as
 * not there, with the reason named - a degraded answer is
 * never dressed up as a full one.
 *
 * Two definitions are used uniformly, on every CPU:
 *
 *   boundary_intercept - an interception station of this
 *     library fronts this program's management path to the
 *     confidential manager: every management call the
 *     program makes is offered to the registered handlers
 *     first, with the three-way decision (answer it, edit
 *     and forward it, forward it unchanged) the lower faces
 *     define.  It says nothing about other programs' calls.
 *   stack - whose components hold the manager's boundary in
 *     this composition: TINYCPLAT_CC_STACK_OWN when the
 *     boundary is held by this library's own components
 *     (its monitor is resident, its station fronts the
 *     manager, or the program itself is the driver of the
 *     control plane), TINYCPLAT_CC_STACK_VENDOR when a stack
 *     answers that this program merely calls as a client and
 *     whose boundary this library does not front, and
 *     TINYCPLAT_CC_STACK_ABSENT when nothing answers.
 */
#ifndef TINYCPLAT_CC_H
#define TINYCPLAT_CC_H

#include <stddef.h>
#include <stdint.h>

#include "tinycplat.h" /* the architecture selection the
                        * state layouts below follow */

/* The lower faces' own handler and run-block types, named
 * here by pointer so the options below can carry them
 * unchanged on every CPU. */
struct tinycvirt_amd_exit_handler;
struct tinycsec_rmi_rec_run;

/* The faces' state layouts, for the handle's tail: the one
 * architecture-shaped include in this header, pulling in
 * exactly the hardware data layouts (register frames,
 * manager parameter blocks) of the CPU being compiled
 * for - the licence the final-form rule grants. */
#if defined(TINYCPLAT_ARCH_X86_64)
#include "tinycvirt-sev.h"
#endif
#if defined(TINYCPLAT_ARCH_AARCH64)
#include "tinycsec.h"
#endif

/* The technologies this face can select.  The selection
 * order on x86_64 is the settled probe order: SGX first,
 * then TDX, then SEV; the first that is actually usable is
 * the answer, and if none is, the answer is NONE with the
 * reason named. */
enum tinycplat_cc_tech {
    TINYCPLAT_CC_NONE = 0,
    TINYCPLAT_CC_SGX  = 1, /* Intel SGX (execution on the
                            * service-Linux side) */
    TINYCPLAT_CC_TDX  = 2, /* Intel TDX */
    TINYCPLAT_CC_SEV  = 3, /* AMD SEV-SNP */
    TINYCPLAT_CC_CCA  = 4, /* Arm CCA (realms) */
    TINYCPLAT_CC_TZ   = 5  /* Arm TrustZone (a resident
                            * secure-world component) */
};

/* Where the selected technology executes. */
enum tinycplat_cc_exec_form {
    TINYCPLAT_CC_EXEC_LOCAL = 0,       /* in this program's
                                        * own composition */
    TINYCPLAT_CC_EXEC_SERVICE_SIDE = 1 /* handed to the
                                        * service Linux; this
                                        * program manages, it
                                        * does not execute */
};

/* Whose components hold the manager's boundary (see the
 * definitions at the top of this header). */
enum tinycplat_cc_stack {
    TINYCPLAT_CC_STACK_ABSENT = 0,
    TINYCPLAT_CC_STACK_OWN    = 1,
    TINYCPLAT_CC_STACK_VENDOR = 2
};

/* Why a conclusion is partial, in one code; reason_text in
 * the conclusion says the same in plain words. */
enum tinycplat_cc_reason {
    TINYCPLAT_CC_REASON_OK = 0,
    TINYCPLAT_CC_REASON_NO_TECH,       /* nothing, anywhere on
                                        * this machine */
    TINYCPLAT_CC_REASON_WRONG_VENDOR,  /* the CPU is the other
                                        * vendor's */
    TINYCPLAT_CC_REASON_NO_CPU_CAP,    /* the CPU does not
                                        * advertise it */
    TINYCPLAT_CC_REASON_NO_STACK,      /* the CPU could, but no
                                        * manager stack is in
                                        * position */
    TINYCPLAT_CC_REASON_STACK_REFUSED, /* a stack answered but
                                        * refused the probe */
    TINYCPLAT_CC_REASON_NO_MEASURE,    /* it runs, but this face
                                        * has no image
                                        * measurement for it */
    TINYCPLAT_CC_REASON_SERVICE_SIDE,  /* execution lives on
                                        * the service-Linux
                                        * side */
    TINYCPLAT_CC_REASON_PENDING_HW     /* the face exists; the
                                        * in-position run is
                                        * still outstanding */
};

/* The plain conclusion of tinycplat_cc_detect(), and the
 * standing description of a loaded workload.  Every field is
 * a fact measured by the call, not a hope. */
struct tinycplat_cc_status {
    uint32_t tech;              /* enum tinycplat_cc_tech: the
                                 * technology that would be (or
                                 * was) used */
    uint32_t can_run;           /* a workload can be created
                                 * and run from here, now */
    uint32_t can_measure;       /* the stack measures the
                                 * loaded image and the value
                                 * can be obtained (the handle
                                 * carries it after a run for
                                 * CCA, after load for SEV) */
    uint32_t host_events;       /* the workload's exits and
                                 * host calls return to this
                                 * program, through the lower
                                 * faces' own handler shapes */
    uint32_t boundary_intercept;/* this library's interception
                                 * station fronts this
                                 * program's management path */
    uint32_t exec_form;         /* enum tinycplat_cc_exec_form */
    uint32_t stack;             /* enum tinycplat_cc_stack */
    int32_t  reason;            /* enum tinycplat_cc_reason:
                                 * the main limitation, when
                                 * any field above is partial */
    const char *reason_text;    /* the same in plain words */
    uint64_t evidence;          /* the raw fact the conclusion
                                 * rests on: x86_64 - the
                                 * platform query's capability
                                 * mask; aarch64 - bit 0: a
                                 * realm manager answered,
                                 * bit 1: it had to be
                                 * activated first, bit 2: a
                                 * secure-world component
                                 * answered, bit 3: this
                                 * library's station or
                                 * monitor holds the boundary;
                                 * riscv64 - 0 */
};

/* Return codes of this face.  Where a lower face produced
 * the failure, its own (negative) code is returned instead
 * and also kept in the handle's last_error. */
#define TINYCPLAT_CC_E_INVAL   (-1) /* bad argument             */
#define TINYCPLAT_CC_E_NOSTACK (-2) /* the selected technology
                                     * cannot run here        */
#define TINYCPLAT_CC_E_NOSEAT  (-3) /* the action needs a seat
                                     * (the monitor's) that
                                     * this program does not
                                     * hold                   */
#define TINYCPLAT_CC_E_SERVICE (-4) /* accepted in service-side
                                     * form; nothing runs in
                                     * this program           */
#define TINYCPLAT_CC_E_STATE   (-5) /* no workload is loaded
                                     * (or one already is)    */
#define TINYCPLAT_CC_E_EXIT    (-6) /* the workload exited
                                     * abnormally; the handle
                                     * keeps the exit record  */

/* What to run: one image, in the caller's memory.  The
 * fields are the same on every CPU; a technology reads the
 * parts it has (SEV reads primary as the kernel and
 * secondary as the ramfs of its fixed boot item; CCA reads
 * primary as the realm image; TrustZone reads primary as
 * the component image).  Lengths are byte counts; CCA rounds
 * the image up to whole granules (the buffer must be
 * readable to that bound - pad it, as any image staged for
 * a manager is) and granule-aligned (the manager copies
 * whole granules from the source address). */
struct tinycplat_cc_image {
    const uint8_t *primary;
    uint64_t primary_len;
    const uint8_t *secondary;
    uint64_t secondary_len;
    uint64_t mem_size;  /* the workload's memory size;
                         * 0 = the face's default */
    uint64_t entry;     /* entry guest address; 0 = the
                         * face's default (the image base,
                         * for SEV its boot layout's kernel
                         * address) */
    uint64_t entry_gprs[8]; /* CCA: the execution context's
                         * entry general registers x0..x7;
                         * all zero = the face default (all
                         * zero).  A boot protocol that hands
                         * the workload a value states it
                         * here - the arm64 Linux protocol
                         * passes the device tree's address
                         * in entry_gprs[0].  Unused
                         * elsewhere. */
    const char *cmdline;/* SEV: the boot item's command line;
                         * NULL = empty.  Unused elsewhere. */
};

/* The CCA exit hook's decision: continue with the standard
 * disposition, or stop the run here (the workload stays
 * loaded; tinycplat_cc_destroy() is a separate call). */
enum tinycplat_cc_exit_decision {
    TINYCPLAT_CC_EXIT_CONTINUE = 0,
    TINYCPLAT_CC_EXIT_STOP     = 1
};

struct tinycplat_cc_options {
    uint32_t tech;      /* 0 = automatic (the settled
                         * selection); any other value
                         * requires that technology and fails
                         * by name when it is not usable */
    uint32_t flags;     /* no flags are defined; must be 0 */
    /* The working memory some faces need (CCA: the granule
     * pool; SEV: the NPT pool and the per-vCPU pages).
     * 0 = the face's built-in workspace, which is sized for
     * images up to 64 granules (CCA) and the SEV face's
     * reference pool.  A caller pool must be at least
     * (image granules + 40) * 4096 bytes and, for CCA, span
     * the delegated range's widening - one granule per
     * 2 MiB of image beyond the first 6 MiB, for the wider
     * stage-2 tree's tables - plus the further 1 MiB +
     * 128 KiB the undelegated donation stock uses beyond
     * it; the built-in workspace already does. */
    uint64_t pool_base;
    uint64_t pool_size;
    uint64_t sev_policy;    /* SEV launch policy;
                             * 0 = the face default (ABI 1.0,
                             * no optional bits) */
    uint64_t sev_entry_rsp; /* 0 = the face default */
    uint64_t sev_entry_cr3; /* 0 = the face default */
    /* Run-time exits, in the SEV face's own shape
     * (tinycvirt-sev.h): a pointer to the face's handler
     * pair (function + context); the handler runs first.
     * NULL = none registered: the face's standard
     * disposition and default backend apply, exactly as at
     * the lower face.  The pair must outlive the load call
     * only - registration copies it into the face. */
    const struct tinycvirt_amd_exit_handler *sev_handler;
    const struct tinycvirt_amd_exit_handler *sev_backend;
    uint32_t cca_vmid;      /* the realm's VMID; 0 is the
                             * default and the usual value */
    /* Offered every REC exit with the live run block (the
     * secure-world face's own object) before the standard
     * disposition: inspect it, edit the entry half, then
     * decide.  NULL = the standard disposition alone:
     * complete host calls by re-entering, end the run when
     * the realm ends itself, fail by name on anything else. */
    int (*cca_on_exit)(struct tinycsec_rmi_rec_run *run,
                       void *ctx);
    void *cca_ctx;
};

/* A loaded workload.  The caller allocates it (zeroed
 * before first use) and may read everything in it; the
 * lower faces' own state objects live here, shared with
 * the lower layer - the convenience layer keeps no shadow
 * copies, and lower-face calls may be interleaved on the
 * same objects between convenience calls. */
struct tinycplat_cc {
    struct tinycplat_cc_status status; /* what was selected
                                        * and what holds */
    uint8_t  measurement[64];   /* the image measurement:
                                 * SEV - the 48-byte launch
                                 * digest (measurement_len
                                 * 48), filled by load;
                                 * CCA - the realm's initial
                                 * measurement, filled by run
                                 * from the realm's own report
                                 * (see tinycplat_cc_run) */
    uint32_t measurement_len;
    int32_t  last_error;        /* the lower face's code when
                                 * a call on this handle
                                 * failed */
    uint32_t loaded;            /* a workload is held */
    struct tinycplat_cc_options opts; /* the options in
                                       * force (copied at
                                       * load) */
    /* The lower faces' state, one set per technology; only
     * the selected technology's set is in use.  These are
     * the faces' own objects, shared with the lower layer -
     * and the one place this header follows the CPU: their
     * layouts are the hardware's own (register frames and
     * manager parameter blocks), as in the platform
     * library's other headers. */
#if defined(TINYCPLAT_ARCH_AARCH64)
    struct tinycsec_realm realm; /* CCA: the lower face's
                                  * realm object */
    uint64_t pool_base;          /* the pool in use */
    uint64_t pool_delegated;     /* granules delegated */
    uint64_t image_granules;
    int      fw_reg;             /* the framework passthrough
                                  * registration to release
                                  * at destroy (-1: none) */
    uint64_t last_exit_reason;   /* the last REC exit's
                                  * reason, and its ESR, when
                                  * a run ended abnormally */
    uint64_t last_esr;
    uint8_t  params_raw[8192];   /* aligned homes for the */
    uint8_t  rec_params_raw[8192];/* manager's parameter
                                  * blocks (the manager
                                  * reads them from host
                                  * memory) */
    uint8_t  run_raw[sizeof(struct tinycsec_rmi_rec_run) + 4096];
#endif
#if defined(TINYCPLAT_ARCH_X86_64)
    struct tinycvirt_amd_vm    sev_vm;    /* SEV: the lower */
    struct tinycvirt_amd_vcpu  sev_vcpu;  /* face's own VM  */
    struct tinycvirt_amd_asids sev_asids; /* and vCPU       */
    uint64_t sev_asid_storage[8];
    int      sev_vcpu_made;
#endif
};

/* One call, one plain conclusion (see the top of this
 * header).  Returns 0 whenever a conclusion was reached -
 * including "nothing here", which is a conclusion, with its
 * reason named in the structure - and
 * TINYCPLAT_CC_E_INVAL for a NULL status.
 *
 * What the call does, per CPU, so nothing is hidden: on
 * x86_64 it reads the CPU's identity and capability leaves
 * through the platform query, and applies the settled
 * order SGX, then TDX, then SEV.  On aarch64 it asks the
 * realm manager for its state (activating it first if it
 * is still in its initial state - activation is the
 * manager's own bring-up step, and the conclusion reports
 * that it was needed), asks for its version, and if no
 * realm manager answers, asks the secure world for its
 * capabilities instead.  Where an interception station of
 * this library can front the program's management path
 * (aarch64/CCA), the call installs it with the library's
 * own call issuance as its backend and verifies the path
 * with one forwarded version call; the station stays
 * installed for the calls that follow.  On riscv64 no
 * confidential manager stack is in position in this build,
 * and the conclusion says so. */
int tinycplat_cc_detect(struct tinycplat_cc_status *st);

/* Load an image and start it, under the technology
 * tinycplat_cc_detect() selects (or options->tech
 * requires).  opts may be NULL (all defaults).  On success
 * returns 0, the handle holds the workload, and the
 * handle's status is the standing conclusion for it.  On
 * failure returns a negative code (the lower face's where
 * one produced it) and leaves no half-started workload
 * behind: whatever was built is taken down before the
 * call returns.
 *
 * What the call does, per technology, so nothing is
 * hidden: CCA walks the realm sequence the secure-world
 * face defines - delegate a granule pool, create the
 * realm, initialise its address space, create the image's
 * pages measured, create the execution context, activate -
 * with every management call travelling the interception
 * station detect installed.  SEV composes the SEV face's
 * measured launch over its fixed boot item (the caller's
 * kernel and ramfs, this package's kernel-side layout) and
 * returns the launch digest as the measurement.  SGX
 * executes on the service-Linux side by design: this call
 * describes the handover in the status (exec_form =
 * SERVICE_SIDE) and returns TINYCPLAT_CC_E_SERVICE - no
 * workload runs in this program.  TrustZone's component is
 * installed by the monitor's own composition (starting a
 * secure OS needs the monitor's seat and its hand-off
 * glue); a call here adopts an already-resident component
 * into a handle, and returns TINYCPLAT_CC_E_NOSEAT when
 * none is resident.  TDX's face is not in this build yet
 * (it lands with the platform query's TDX capability);
 * selecting it answers with the detection conclusion and
 * TINYCPLAT_CC_E_NOSTACK. */
int tinycplat_cc_load(const struct tinycplat_cc_image *img,
                      const struct tinycplat_cc_options *opts,
                      struct tinycplat_cc *cc);

/* Run the loaded workload until it ends, the caller's
 * exit hook stops the run (CCA), the exit handler
 * terminates it (SEV), or an exit the standard disposition
 * does not cover fails the run by name
 * (TINYCPLAT_CC_E_EXIT, with the exit record kept in the
 * handle).  The layer swallows no exit and decides nothing
 * beyond the lower faces' own standard dispositions.
 *
 * CCA measurement contract: a realm that wants its
 * measurement reported through this face reads its initial
 * measurement itself (RSI_MEASUREMENT_READ, index 0) and
 * places the eight result words in its host call's
 * gprs[4..11]; the run copies them into the handle's
 * measurement (64 bytes) the first time a host call
 * carries them.  This is a contract of this face, of the
 * same kind as SEV's fixed boot-item layout: it is stated
 * here, not discovered. */
int tinycplat_cc_run(struct tinycplat_cc *cc);

/* Take the workload down: the lower face's full teardown
 * (CCA: terminate, destroy the context, unmap, fold the
 * tables, destroy the realm, hand the granules back; SEV:
 * terminate and destroy), and release what load took.  The
 * interception station detect installed is the program's
 * own call path, not the workload's property, and stays
 * installed.  Safe on a handle whose load failed or was
 * never made. */
int tinycplat_cc_destroy(struct tinycplat_cc *cc);

/* Names, for printing conclusions without firmware
 * vocabulary creeping back in. */
const char *tinycplat_cc_tech_name(uint32_t tech);
const char *tinycplat_cc_reason_text(int32_t reason);

#endif /* TINYCPLAT_CC_H */
