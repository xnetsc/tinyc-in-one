/*
 * tinycsec.h - the secure world as a pluggable component of the
 * platform library: the EL3 monitor surface (world switching, SMC
 * routing, secure memory), the OP-TEE component contract (image
 * loading, boot hand-off, the OPTEE_SMC_* client surface) and the
 * Arm CCA management surface (RMI, issued from the host side).
 * aarch64 only; the secure world it manages is EL3 + S-EL1.
 *
 * The monitor is a dispatch core the EL3 vector glue calls with a
 * struct tinycvirt_a64_smc_frame (tinycvirt.h).  Its routing is an
 * interception station: a registered interceptor sees every call
 * bound for the resident secure component first and decides per
 * call - answer it itself, or forward it to the component through
 * tinycsec_event_forward(); a forwarded call is delivered back to
 * the interceptor in a response phase before the normal world is
 * resumed, so the interceptor wraps the component, it does not
 * filter it once.
 *
 * A secure component is anything that speaks the OP-TEE monitor
 * contract (the opteed vector protocol): it is entered once at its
 * image entry with the boot arguments, reports init completion
 * with OPTEED_RETURN_ENTRY_DONE and the address of its vector
 * table, and is then entered per call at the table's yield slot
 * (offset 0, yielding calls) or fast slot (offset 4, fast calls);
 * it reports a finished call with OPTEED_RETURN_CALL_DONE and the
 * four result values.  OP-TEE itself is the reference component;
 * the monitor core knows no OP-TEE internals beyond this contract
 * and the image header.
 *
 * Layering follows the platform library rule: every operation has
 * a named layer-1 function (one register, one SMC, one structure),
 * and convenience entry points are built only from those, share
 * the same state objects and hold no private state of their own.
 */
#ifndef TINYCSEC_H
#define TINYCSEC_H

#include <stddef.h>
#include <stdint.h>

#include "tinycvirt.h"

/* The surface below is aarch64 only, as the headnote says: the
 * freestanding set ships this header to every cpu-only target,
 * so on the other targets it stands empty -- the same shape as
 * the arch-guarded intrinsic headers of the builtin set. */
#if defined(TINYCPLAT_ARCH_AARCH64)

/* =================================================================
 * 1. The EL1 system-register file of one world (monitor layer 1)
 *
 * AArch64 does not bank the EL1 registers by security state: one
 * physical register file serves both worlds, so the monitor saves
 * and restores it in software on every world switch - the same set
 * TF-A keeps in its el1_sysregs context.  SP_EL1 travels in the
 * frame (struct tinycvirt_a64_smc_frame.sp); ELR_EL1/SPSR_EL1 of a
 * world are its own exception state, saved here.
 * ================================================================= */

struct tinycsec_a64_el1_regs {
    uint64_t sctlr_el1;
    uint64_t actlr_el1;
    uint64_t cpacr_el1;
    uint64_t csselr_el1;
    uint64_t sp_el0;
    uint64_t ttbr0_el1;
    uint64_t ttbr1_el1;
    uint64_t tcr_el1;
    uint64_t elr_el1;
    uint64_t spsr_el1;
    uint64_t esr_el1;
    uint64_t far_el1;
    uint64_t mair_el1;
    uint64_t amair_el1;
    uint64_t vbar_el1;
    uint64_t contextidr_el1;
    uint64_t tpidr_el0;
    uint64_t tpidr_el1;
    uint64_t tpidrro_el0;
    uint64_t par_el1;
    uint64_t afsr0_el1;
    uint64_t afsr1_el1;
    uint64_t mdscr_el1;
    uint64_t mdccint_el1;
};

/* One named accessor per register: the complete layer-1
 * translation of the EL1 register file (tpidrro_el1's sibling
 * tpidrro_el0 is read-only by architecture and has no writer). */
uint64_t tinycsec_a64_sctlr_el1_read(void);
void     tinycsec_a64_sctlr_el1_write(uint64_t v);
uint64_t tinycsec_a64_actlr_el1_read(void);
void     tinycsec_a64_actlr_el1_write(uint64_t v);
uint64_t tinycsec_a64_cpacr_el1_read(void);
void     tinycsec_a64_cpacr_el1_write(uint64_t v);
uint64_t tinycsec_a64_csselr_el1_read(void);
void     tinycsec_a64_csselr_el1_write(uint64_t v);
uint64_t tinycsec_a64_sp_el0_read(void);
void     tinycsec_a64_sp_el0_write(uint64_t v);
uint64_t tinycsec_a64_ttbr0_el1_read(void);
void     tinycsec_a64_ttbr0_el1_write(uint64_t v);
uint64_t tinycsec_a64_ttbr1_el1_read(void);
void     tinycsec_a64_ttbr1_el1_write(uint64_t v);
uint64_t tinycsec_a64_tcr_el1_read(void);
void     tinycsec_a64_tcr_el1_write(uint64_t v);
uint64_t tinycsec_a64_elr_el1_read(void);
void     tinycsec_a64_elr_el1_write(uint64_t v);
uint64_t tinycsec_a64_spsr_el1_read(void);
void     tinycsec_a64_spsr_el1_write(uint64_t v);
uint64_t tinycsec_a64_esr_el1_read(void);
void     tinycsec_a64_esr_el1_write(uint64_t v);
uint64_t tinycsec_a64_far_el1_read(void);
void     tinycsec_a64_far_el1_write(uint64_t v);
uint64_t tinycsec_a64_mair_el1_read(void);
void     tinycsec_a64_mair_el1_write(uint64_t v);
uint64_t tinycsec_a64_amair_el1_read(void);
void     tinycsec_a64_amair_el1_write(uint64_t v);
uint64_t tinycsec_a64_vbar_el1_read(void);
void     tinycsec_a64_vbar_el1_write(uint64_t v);
uint64_t tinycsec_a64_contextidr_el1_read(void);
void     tinycsec_a64_contextidr_el1_write(uint64_t v);
uint64_t tinycsec_a64_tpidr_el0_read(void);
void     tinycsec_a64_tpidr_el0_write(uint64_t v);
uint64_t tinycsec_a64_tpidr_el1_read(void);
void     tinycsec_a64_tpidr_el1_write(uint64_t v);
uint64_t tinycsec_a64_tpidrro_el0_read(void);
uint64_t tinycsec_a64_par_el1_read(void);
void     tinycsec_a64_par_el1_write(uint64_t v);
uint64_t tinycsec_a64_afsr0_el1_read(void);
void     tinycsec_a64_afsr0_el1_write(uint64_t v);
uint64_t tinycsec_a64_afsr1_el1_read(void);
void     tinycsec_a64_afsr1_el1_write(uint64_t v);
uint64_t tinycsec_a64_mdscr_el1_read(void);
void     tinycsec_a64_mdscr_el1_write(uint64_t v);
uint64_t tinycsec_a64_mdccint_el1_read(void);
void     tinycsec_a64_mdccint_el1_write(uint64_t v);

/* The whole file at once, built from the accessors above. */
void tinycsec_a64_el1_capture(struct tinycsec_a64_el1_regs *regs);
void tinycsec_a64_el1_restore(const struct tinycsec_a64_el1_regs *regs);

/* =================================================================
 * 2. The monitor
 * ================================================================= */

/* One world as the monitor keeps it: the general-purpose frame
 * plus the EL1 system-register file. */
struct tinycsec_world_state {
    struct tinycvirt_a64_smc_frame gp;
    struct tinycsec_a64_el1_regs   el1;
    int                            valid;
};

/* What tinycsec_dispatch() tells the vector glue to do next.  The
 * first two values are tinycvirt's; the third is the monitor's
 * own: a synchronous entry (below) has completed, so the glue
 * restores the monitor context tinycsec_sync_enter() saved instead
 * of exception-returning into a world. */
enum tinycsec_action {
    TINYCSEC_ACTION_RESUME      = 0, /* eret back, frame as edited */
    TINYCSEC_ACTION_SWITCH      = 1, /* frame holds the other world */
    TINYCSEC_ACTION_SYNC_RETURN = 2  /* resume the monitor's caller */
};

#define TINYCSEC_OK          0
#define TINYCSEC_E_INVAL   (-1)
#define TINYCSEC_E_MAGIC   (-2)  /* component image: bad magic     */
#define TINYCSEC_E_VERSION (-3)  /* component image: bad version   */
#define TINYCSEC_E_ARCH    (-4)  /* component image: not aarch64   */
#define TINYCSEC_E_RANGE   (-5)  /* outside the secure window      */
#define TINYCSEC_E_NOCOMP  (-6)  /* no component resident          */
#define TINYCSEC_E_ENTRY   (-7)  /* component did not report done  */
#define TINYCSEC_E_NO_RMM  (-8)  /* RMI answered SMC_UNK           */

/* Reset the monitor: no component resident, no interceptor, and
 * both worlds' EL1 register files initialised from the current
 * (reset) register state, so the first entry into each world
 * presents the architectural reset state rather than whatever the
 * other world left behind.  Call once, from EL3, before any world
 * is entered. */
void tinycsec_monitor_init(void);

/* The secure memory window: the only physical range component
 * images may be loaded into and entered from. */
void tinycsec_secure_window_set(uint64_t base, uint64_t size);
int  tinycsec_secure_range_ok(uint64_t addr, uint64_t size);

/* The dispatch core the vector glue calls, one frame in, one
 * action out.  Routes: component-bound calls (Trusted OS and
 * Trusted OS API owners) through the interception station to the
 * resident component; the component's returns back to the waiting
 * caller; PSCI version at the monitor itself; the RMI function
 * range to "no RMM resident" (SMC_UNK) until a realm management
 * component is installed; everything else SMC_UNK. */
enum tinycsec_action tinycsec_dispatch(
    struct tinycvirt_a64_smc_frame *frame);

/* --- synchronous entry: the monitor calls into a world -------- */

/* Saved monitor context for a synchronous entry.  The fixed
 * layout is a contract with the vector glue: x19..x30 at offsets
 * 0..88, the monitor's stack pointer at offset 96; result holds
 * the returning SMC's x[0..7] once the entry completes. */
struct tinycsec_sync_ctx {
    uint64_t saved[13];   /* x19..x30, then the monitor's sp */
    uint64_t result[8];
};

/* Enter the world described by frame (entry, stack, arguments,
 * world) and return when that world issues the completion SMC the
 * dispatch routes back here (for a component: its init-done
 * return).  handoff_table is the firmware hand-off area the glue
 * also uses; slot 3 carries the context pointer while the entry
 * is outstanding.  Returns 0 on completion; the world's return
 * values are in ctx->result. */
int tinycsec_sync_enter(struct tinycsec_sync_ctx *ctx,
                        const struct tinycvirt_a64_smc_frame *frame,
                        volatile uint64_t *handoff_table);

/* --- the interception station ---------------------------------- */

enum tinycsec_phase {
    TINYCSEC_PHASE_REQUEST  = 0,
    TINYCSEC_PHASE_RESPONSE = 1
};

enum tinycsec_decision {
    TINYCSEC_FORWARD = 0, /* route the call to the component      */
    TINYCSEC_ANSWER  = 1  /* the frame already holds the results  */
};

struct tinycsec_smc_event {
    /* Request phase: the incoming call frame (arguments in
     * x[0..7]; edit x[0..3] and return TINYCSEC_ANSWER to answer
     * the call in place).  Response phase: a frame whose x[0..3]
     * hold the component's results, editable before delivery. */
    struct tinycvirt_a64_smc_frame *frame;
    uint32_t fid;
    int      phase;      /* enum tinycsec_phase                  */
    int      forwarded;  /* tinycsec_event_forward() was called  */
};

typedef enum tinycsec_decision (*tinycsec_interceptor_fn)(
    struct tinycsec_smc_event *ev, void *ctx);

/* Register the interceptor that sits in front of the resident
 * component (one at a time; NULL removes it).  With an
 * interceptor registered, every component-bound call is offered
 * to it in the request phase, and every forwarded call is offered
 * again in the response phase before the caller resumes.  With
 * none, calls forward directly. */
void tinycsec_interceptor_set(tinycsec_interceptor_fn fn, void *ctx);

/* Forwarding as a callable function: an interceptor may call this
 * itself during the request phase (and then return
 * TINYCSEC_FORWARD), instead of relying on the default route.
 * Performs the world-switch setup for this dispatch; the response
 * phase still runs when the component answers.  Returns 0, or
 * TINYCSEC_E_NOCOMP with no component resident. */
int tinycsec_event_forward(struct tinycsec_smc_event *ev);

/* The RMI range's station.  No RMM is resident in this
 * monitor, so RMI calls answer SMC_UNK; a registered RMI
 * interceptor is offered each RMI call first, in the same
 * event shape as the component station, and may answer it in
 * place (return TINYCSEC_ANSWER with the results in the
 * frame).  Returning TINYCSEC_FORWARD leaves the call with no
 * backend: the range answers SMC_UNK all the same - there is
 * no response phase for this class.  NULL (the default) keeps
 * the plain SMC_UNK behaviour.  The callback framework
 * (tinycsecfw.h) holds this station next to the component
 * one, so the RMI class dispatches through the same registry
 * as every other class. */
void tinycsec_rmi_interceptor_set(tinycsec_interceptor_fn fn,
                                  void *ctx);

/* --- the resident component ------------------------------------- */

struct tinycsec_component_info {
    const char *name;
    uint64_t    entry;   /* init entry (the image load address)   */
    uint64_t    vectors; /* vector table published at init-done   */
    int         ready;   /* init completed, runtime entries live  */
};

const struct tinycsec_component_info *tinycsec_component(void);

/* The monitor's saved state of one world
 * (TINYCVIRT_A64_WORLD_SECURE / _NONSECURE). */
const struct tinycsec_world_state *tinycsec_world_state(int world);

/* Install a component in the slot by its init entry.  One
 * component is resident at a time; installing replaces the
 * previous one and marks it not started.  Image loaders (the
 * OP-TEE loader below) install what they load; a component
 * already in memory installs directly. */
int tinycsec_component_install(const char *name, uint64_t entry);

struct tinycsec_start_options {
    uint64_t                 arg0;    /* boot argument 0 (below)   */
    uint64_t                 arg2;    /* boot argument 2 (below)   */
    uint64_t                 init_sp; /* S-EL1 stack for the entry */
    struct tinycsec_sync_ctx *sync;   /* scratch sync context      */
    volatile uint64_t       *handoff; /* the glue's hand-off table */
};

/* Start the resident component: synchronous entry at its init
 * entry with the component contract's boot arguments (x0 = arg0,
 * x2 = arg2, the rest zero), returning once the component
 * reports ENTRY_DONE with its vector table.  Built only from
 * tinycsec_sync_enter(). */
int tinycsec_component_start(const struct tinycsec_start_options *opts);

/* =================================================================
 * 3. The OP-TEE component
 *
 * Image format and call surface follow OP-TEE's public monitor
 * contract: the version-2 image header (the layout TF-A's
 * optee_utils parses), the boot argument convention of its
 * generic entry point, and the OPTEE_SMC_* function ids of
 * optee_smc.h / optee_msg.h.
 * ================================================================= */

#define TINYCSEC_OPTEE_MAGIC   0x4554504fu /* 'OPTE' */
#define TINYCSEC_OPTEE_VERSION 2u
#define TINYCSEC_OPTEE_ARCH64  1u          /* 0 = aarch32, 1 = 64 */

struct tinycsec_optee_image {
    uint32_t load_addr_hi;
    uint32_t load_addr_lo;
    uint32_t image_id;                     /* 0 = pager, 1 = paged */
    uint32_t size;
};

struct tinycsec_optee_header {
    uint32_t magic;
    uint8_t  version;
    uint8_t  arch;
    uint16_t flags;
    uint32_t nb_images;
    /* struct tinycsec_optee_image images[nb_images] follow */
};

/* OPTEED return function ids (owner 62): the component reports
 * monitor-protocol events with these, in x[0]. */
#define TINYCSEC_OPTEED_OWNER          62u
#define TINYCSEC_OPTEED_RETURN_ENTRY_DONE 0xbe000000u
#define TINYCSEC_OPTEED_RETURN_CALL_DONE  0xbe000005u

/* Parse and validate a version-2 header at blob.  On success
 * *entry holds the pager image's load address and the image list
 * has been checked against the secure window; nothing is copied
 * yet. */
int tinycsec_optee_parse(const void *blob, uint64_t *entry);

/* Copy the image parts to their load addresses and register the
 * component as resident (not yet started).  The parts lie in the
 * blob directly after the full header, in image-list order. */
int tinycsec_optee_load(const void *blob);

/* Boot arguments for the init entry, following the generic boot
 * convention OP-TEE's entry point documents: x0 = pageable part
 * address when the parts are not contiguous (0 here - the parts
 * are loaded contiguously, the pager part at the entry, the
 * pageable part directly behind it), x2 = system device tree
 * address or 0. */
struct tinycsec_optee_start_options {
    const void                   *blob; /* staged image (header first) */
    uint64_t                      dtb;  /* system DTB address, or 0    */
    struct tinycsec_start_options start; /* entry scratch (stack,
                                          * sync context, hand-off)   */
};

/* Convenience: load + synchronous init entry + verify the
 * component reported ENTRY_DONE with a vector table.  Built only
 * from the layer-1 pieces above and tinycsec_sync_enter(). */
int tinycsec_optee_start(const struct tinycsec_optee_start_options *opts);

/* --- the normal-world client surface (OPTEE_SMC_*) -------------- */

/* Return values a component call can produce in x[0]. */
#define TINYCSEC_OPTEE_RETURN_OK            0x0u
#define TINYCSEC_OPTEE_RETURN_EBADADDR      0xffff0008u
#define TINYCSEC_OPTEE_RETURN_EBADCMD       0xffff0009u

/* OPTEE_SMC_CALLS_COUNT: how many standard calls the core
 * implements (a fast call, Trusted OS API owner). */
uint32_t tinycsec_optee_calls_count(void);

/* OPTEE_SMC_CALLS_UID: the Trusted OS API UID, four words. */
void tinycsec_optee_calls_uid(uint32_t uid[4]);

/* OPTEE_SMC_GET_OS_REVISION: the resident core's own version
 * report - major, minor and the implementation build identifier. */
void tinycsec_optee_get_os_revision(uint32_t *major, uint32_t *minor,
                                    uint32_t *build_id);

/* OPTEE_SMC_EXCHANGE_CAPABILITIES: which optional core
 * capabilities are present (secure data path, dynamic shared
 * memory, ...).  Returns the call's return code; *caps is valid
 * when it is TINYCSEC_OPTEE_RETURN_OK. */
uint32_t tinycsec_optee_exchange_capabilities(uint32_t *caps);

/* OPTEE_SMC_GET_SHM_CONFIG: the static shared-memory carveout
 * the core was built with.  Returns the call's return code. */
uint32_t tinycsec_optee_get_shm_config(uint64_t *start, uint64_t *size,
                                       int *cached);

/* The function ids, for callers composing their own calls. */
#define TINYCSEC_OPTEE_SMC_CALLS_COUNT    0xbf00ff00u
#define TINYCSEC_OPTEE_SMC_CALLS_UID      0xbf00ff01u
#define TINYCSEC_OPTEE_SMC_GET_OS_UUID    0xb200ff04u
#define TINYCSEC_OPTEE_SMC_GET_OS_REVISION 0xb2000001u
#define TINYCSEC_OPTEE_SMC_GET_SHM_CONFIG 0xb2000007u
#define TINYCSEC_OPTEE_SMC_EXCHANGE_CAPS  0xb2000009u

/* =================================================================
 * 4. CCA: the RMI management surface (host side)
 *
 * The realm management interface of the Arm RMM architecture
 * (RMI version 1.0, as TF-RMM v0.5.0's smc-rmi.h states it): the
 * host delegates granules, creates a realm and its translation
 * tables, populates data, creates RECs and enters them; the realm
 * talks back over RSI.  Every operation is one named function
 * issuing the SMC with the interface's argument order; the
 * parameter blocks below are the interface's own layouts, field
 * offsets as the specification fixes them.
 *
 * With no RMM resident the monitor answers the whole RMI range
 * SMC_UNK; the wrappers surface that as TINYCSEC_E_NO_RMM, and
 * the convenience sequence reports the exact step that found no
 * backend instead of failing silently.
 * ================================================================= */

#define TINYCSEC_RMI_VERSION        0xc4000150u
#define TINYCSEC_RMI_GRANULE_DELEGATE   0xc4000151u
#define TINYCSEC_RMI_GRANULE_UNDELEGATE 0xc4000152u
#define TINYCSEC_RMI_DATA_CREATE    0xc4000153u
#define TINYCSEC_RMI_DATA_CREATE_UNKNOWN 0xc4000154u
#define TINYCSEC_RMI_DATA_DESTROY   0xc4000155u
#define TINYCSEC_RMI_REALM_ACTIVATE 0xc4000157u
#define TINYCSEC_RMI_REALM_CREATE   0xc4000158u
#define TINYCSEC_RMI_REALM_DESTROY  0xc4000159u
#define TINYCSEC_RMI_REC_CREATE     0xc400015au
#define TINYCSEC_RMI_REC_DESTROY    0xc400015bu
#define TINYCSEC_RMI_REC_ENTER      0xc400015cu
#define TINYCSEC_RMI_RTT_CREATE     0xc400015du
#define TINYCSEC_RMI_RTT_DESTROY    0xc400015eu
#define TINYCSEC_RMI_RTT_MAP_UNPROTECTED   0xc400015fu
#define TINYCSEC_RMI_RTT_UNMAP_UNPROTECTED 0xc4000160u
#define TINYCSEC_RMI_RTT_READ_ENTRY 0xc4000161u
#define TINYCSEC_RMI_PSCI_COMPLETE  0xc4000164u
#define TINYCSEC_RMI_FEATURES       0xc4000165u
#define TINYCSEC_RMI_RTT_FOLD       0xc4000166u
#define TINYCSEC_RMI_RTT_INIT_RIPAS 0xc4000168u
#define TINYCSEC_RMI_RTT_SET_RIPAS  0xc4000169u

/* RMI command return status values (x[0] of the reply). */
#define TINYCSEC_RMI_SUCCESS        0u
#define TINYCSEC_RMI_ERROR_INPUT    1u
#define TINYCSEC_RMI_ERROR_REALM    2u
#define TINYCSEC_RMI_ERROR_REC      3u
#define TINYCSEC_RMI_ERROR_RTT      4u

/* RMI version packing: (major << 16) | minor. */
#define TINYCSEC_RMI_VERSION_MAJOR(v) ((uint32_t)(v) >> 16)
#define TINYCSEC_RMI_VERSION_MINOR(v) ((uint32_t)(v) & 0xffffu)

/* struct RmiRealmParams (RMI_REALM_CREATE's params block). */
struct tinycsec_rmi_realm_params {
    uint64_t flags;            /* 0x000 */
    uint32_t s2sz;             /* 0x008: requested IPA width     */
    uint32_t _rsv0;
    uint32_t sve_vl;           /* 0x010 */
    uint32_t _rsv1;
    uint32_t num_bps;          /* 0x018 */
    uint32_t _rsv2;
    uint32_t num_wps;          /* 0x020 */
    uint32_t _rsv3;
    uint32_t pmu_num_ctrs;     /* 0x028 */
    uint32_t _rsv4;
    uint8_t  algorithm;        /* 0x030: measurement algorithm   */
    uint8_t  _pad0[0x400 - 0x31];
    uint8_t  rpv[64];          /* 0x400: personalisation value   */
    uint8_t  _pad1[0x800 - 0x440];
    uint16_t vmid;             /* 0x800 */
    uint8_t  _pad2[0x808 - 0x802];
    uint64_t rtt_base;         /* 0x808 */
    int64_t  rtt_level_start;  /* 0x810 */
    uint32_t rtt_num_start;    /* 0x818 */
    uint8_t  _pad3[0x1000 - 0x81c];
};

/* struct RmiRecParams (RMI_REC_CREATE's params block). */
struct tinycsec_rmi_rec_params {
    uint64_t flags;            /* 0x000 */
    uint8_t  _pad0[0x100 - 0x8];
    uint64_t mpidr;            /* 0x100 */
    uint8_t  _pad1[0x200 - 0x108];
    uint64_t pc;               /* 0x200 */
    uint8_t  _pad2[0x300 - 0x208];
    uint64_t gprs[8];          /* 0x300 */
    uint8_t  _pad3[0x800 - 0x340];
    uint64_t num_aux;          /* 0x800 */
    uint64_t aux[16];          /* 0x808 */
    uint8_t  _pad4[0x1000 - 0x888];
};

/* struct RmiRecRun (RMI_REC_ENTER's shared block): entry values
 * the host fills, exit values the RMM reports. */
struct tinycsec_rmi_rec_enter {
    uint64_t flags;            /* 0x000 */
    uint8_t  _pad0[0x200 - 0x8];
    uint64_t gprs[31];         /* 0x200 */
    uint8_t  _pad1[0x300 - 0x2f8];
    uint64_t gicv3_hcr;        /* 0x300 */
    uint64_t gicv3_lrs[16];    /* 0x308 */
    uint8_t  _pad2[0x800 - 0x388];
};

struct tinycsec_rmi_rec_exit {
    uint64_t exit_reason;      /* 0x000 */
    uint8_t  _pad0[0x100 - 0x8];
    uint64_t esr;              /* 0x100 */
    uint64_t far;              /* 0x108 */
    uint64_t hpfar;            /* 0x110 */
    uint8_t  _pad1[0x200 - 0x118];
    uint64_t gprs[31];         /* 0x200 */
    uint8_t  _pad2[0x800 - 0x2f8];
};

struct tinycsec_rmi_rec_run {
    struct tinycsec_rmi_rec_enter enter; /* 0x000 */
    struct tinycsec_rmi_rec_exit  exit;  /* 0x800 */
};

/* REC exit reasons (exit.exit_reason). */
#define TINYCSEC_RMI_EXIT_SYNC     0u
#define TINYCSEC_RMI_EXIT_IRQ      1u
#define TINYCSEC_RMI_EXIT_FIQ      2u
#define TINYCSEC_RMI_EXIT_PSCI     3u
#define TINYCSEC_RMI_EXIT_RIPAS_CHANGE 4u
#define TINYCSEC_RMI_EXIT_HOST_CALL    5u
#define TINYCSEC_RMI_EXIT_SERROR   6u

/* The operations, one function each.  Each returns the RMI
 * status (TINYCSEC_RMI_SUCCESS, ...), or TINYCSEC_E_NO_RMM when
 * the SMC came back SMC_UNK. */
int tinycsec_rmi_version(uint32_t requested, uint32_t *lower,
                         uint32_t *higher);
int tinycsec_rmi_features(uint64_t index, uint64_t *value);
int tinycsec_rmi_granule_delegate(uint64_t addr);
int tinycsec_rmi_granule_undelegate(uint64_t addr);
int tinycsec_rmi_realm_create(uint64_t rd, uint64_t params_addr);
int tinycsec_rmi_realm_activate(uint64_t rd);
int tinycsec_rmi_realm_destroy(uint64_t rd);
int tinycsec_rmi_rtt_create(uint64_t rd, uint64_t rtt, uint64_t ipa,
                            int64_t level);
int tinycsec_rmi_rtt_destroy(uint64_t rd, uint64_t ipa, int64_t level,
                             uint64_t *rtt_out, int64_t *level_out);
int tinycsec_rmi_data_create(uint64_t rd, uint64_t data, uint64_t ipa,
                             uint64_t src, uint64_t flags);
int tinycsec_rmi_data_create_unknown(uint64_t rd, uint64_t data,
                                     uint64_t ipa);
int tinycsec_rmi_data_destroy(uint64_t rd, uint64_t ipa,
                              uint64_t *data_out, uint64_t *ipa_out);
int tinycsec_rmi_rec_create(uint64_t rd, uint64_t rec,
                            uint64_t params_addr);
int tinycsec_rmi_rec_destroy(uint64_t rec);
int tinycsec_rmi_rec_enter(uint64_t rec,
                           struct tinycsec_rmi_rec_run *run);
int tinycsec_rmi_rtt_init_ripas(uint64_t rd, uint64_t base,
                                uint64_t top);
int tinycsec_rmi_rtt_set_ripas(uint64_t rd, uint64_t rec,
                               uint64_t base, uint64_t top);

/* --- convenience: a realm, set up and entered -------------------- */

/* A realm under management.  The fields are the live state (the
 * granules delegated so far are the caller's own pool bookkeeping,
 * mirrored here); the layer-1 functions above operate on the same
 * addresses and may be interleaved with the convenience calls at
 * any step. */
struct tinycsec_realm {
    uint64_t rd;               /* realm descriptor granule        */
    uint64_t rec;              /* first REC granule               */
    uint64_t rtt_base;         /* starting RTT granule            */
    int      stage;            /* how far setup progressed        */
};

/* Setup stages, also the failure report: tinycsec_realm_setup()
 * returns TINYCSEC_E_NO_RMM (or an RMI status) and leaves
 * realm->stage at the last stage that completed, so the caller
 * can see exactly how far the sequence got. */
enum tinycsec_realm_stage {
    TINYCSEC_REALM_EMPTY      = 0,
    TINYCSEC_REALM_DELEGATED  = 1, /* pool granules delegated      */
    TINYCSEC_REALM_CREATED    = 2, /* RMI_REALM_CREATE done        */
    TINYCSEC_REALM_POPULATED  = 3, /* image data granules created  */
    TINYCSEC_REALM_REC_READY  = 4, /* REC created                  */
    TINYCSEC_REALM_ACTIVE     = 5  /* RMI_REALM_ACTIVATE done      */
};

struct tinycsec_realm_options {
    uint64_t pool_base;        /* granules to delegate, in order: */
    uint64_t pool_count;       /*   [0]=rd, [1]=rtt, then data,   */
                               /*   the last one is the REC       */
    uint64_t image_addr;       /* realm image in host memory      */
    uint64_t image_ipa;        /* where it maps in the realm      */
    uint64_t image_size;       /* bytes; whole granules           */
    uint64_t entry_ipa;        /* REC start address               */
    uint32_t ipa_bits;         /* realm IPA width (s2sz)          */
};

/* One-shot setup: delegate the pool, create the realm, create
 * the image's data granules, create the REC, activate.  Built
 * only from the layer-1 operations above. */
int tinycsec_realm_setup(struct tinycsec_realm *realm,
                         const struct tinycsec_realm_options *opts,
                         struct tinycsec_rmi_realm_params *params,
                         struct tinycsec_rmi_rec_params *rec_params);

/* Enter the realm's REC once; the run block carries the entry
 * values in and the exit report out. */
int tinycsec_realm_enter(struct tinycsec_realm *realm,
                         struct tinycsec_rmi_rec_run *run);

#endif /* TINYCPLAT_ARCH_AARCH64 */

#endif /* TINYCSEC_H */
