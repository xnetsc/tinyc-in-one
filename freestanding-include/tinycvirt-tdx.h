/* tinycvirt-tdx.h - the Intel TDX face of the bundled
 * virtualization library (x86_64 only).
 *
 * Where things live, same seats as the SEV face: the control
 * plane is the flat-side VMM in this library.  It drives the
 * TDX module - the firmware executor that owns the TDs'
 * control structures and private memory - through SEAMCALL.
 * The service Linux never enters the control plane; it
 * hosts collateral and images and runs the quote exchange
 * (see the attestation handoff at the bottom).  This header
 * is the ordering side only: every operation here assembles
 * one SEAMCALL's operands, issues it, and reports the
 * module's status word; no policy is decided here.
 *
 * Detection is two separate facts, kept separate.  CPUID
 * leaf 0x21 enumerates TDX (TINYCVIRT_CAP_TDX in
 * tinycvirt-plat.h); enumeration is not presence.  The SEAM
 * module is proven loaded only by a SEAMCALL that answers -
 * TDH.SYS.INFO succeeding, or failing with the architected
 * VMfailInvalid status, which is the module's own "not
 * loaded" answer.  tinycvirt_tdx_module_probe() is that
 * proof; nothing in this face treats the CPUID bit as a
 * substitute for it.
 *
 * Two layers, the house discipline:
 *   layer 1 - the SEAMCALL set as C: one function per leaf,
 *             operand assembly and status mapping only, over
 *             a replaceable transport whose default is the
 *             SEAMCALL instruction itself.
 *   layer 2 - the measured launch: a fixed sequence spelled
 *             out of layer-1 calls only (create was layer 1;
 *             then init, vCPU bring-up, SEPT population,
 *             per-page add + measurement extend, finalize,
 *             measurement readback), with full teardown on
 *             any failure.
 *
 * Error vocabulary extends tinycvirt.h's the same way the
 * SEV face's does: TINYCVIRT_E_IO carries a module or
 * transport failure, with the raw status word preserved on
 * the object (td->last_status).  A SEAMCALL answered with
 * VMfailInvalid maps to TINYCVIRT_E_NODEV - the module is
 * proven absent, which is a different fact from an error.
 */
#ifndef TINYCVIRT_TDX_H
#define TINYCVIRT_TDX_H

#include <stdint.h>
#include <stddef.h>
#include "tinycvirt.h"
#include "tinycvirt-plat.h"

#ifndef TINYCVIRT_E_IO
#define TINYCVIRT_E_IO      (-5)  /* module/transport failed   */
#endif
#ifndef TINYCVIRT_E_AGAIN
#define TINYCVIRT_E_AGAIN   (-6)  /* refused for now; retryable */
#endif

/* ---------------------------------------------------------- */
/* SEAMCALL leaves (TDH.*).  Numbers per the TDX module ABI;  */
/* the SYS family and the lifecycle core are the same        */
/* numbers the Linux host TDX code issues.                    */
/* ---------------------------------------------------------- */

enum tinycvirt_tdx_leaf {
    TINYCVIRT_TDH_VP_ENTER            = 0,
    TINYCVIRT_TDH_MNG_ADDCX           = 1,
    TINYCVIRT_TDH_MEM_PAGE_ADD        = 2,
    TINYCVIRT_TDH_MEM_SEPT_ADD        = 3,
    TINYCVIRT_TDH_VP_ADDCX            = 4,
    TINYCVIRT_TDH_MEM_PAGE_RELOCATE   = 5,
    TINYCVIRT_TDH_MEM_PAGE_AUG        = 6,
    TINYCVIRT_TDH_MEM_RANGE_BLOCK     = 7,
    TINYCVIRT_TDH_MNG_KEY_CONFIG      = 8,
    TINYCVIRT_TDH_MNG_CREATE          = 9,
    TINYCVIRT_TDH_VP_CREATE           = 10,
    TINYCVIRT_TDH_MNG_RD              = 11,
    TINYCVIRT_TDH_MEM_RD              = 12,
    TINYCVIRT_TDH_MNG_WR              = 13,
    TINYCVIRT_TDH_MEM_WR              = 14,
    TINYCVIRT_TDH_MEM_PAGE_DEMOTE     = 15,
    TINYCVIRT_TDH_MR_EXTEND           = 16,
    TINYCVIRT_TDH_MR_FINALIZE         = 17,
    TINYCVIRT_TDH_VP_FLUSH            = 18,
    TINYCVIRT_TDH_MNG_VPFLUSHDONE     = 19,
    TINYCVIRT_TDH_MNG_KEY_FREEID      = 20,
    TINYCVIRT_TDH_MNG_INIT            = 21,
    TINYCVIRT_TDH_VP_INIT             = 22,
    TINYCVIRT_TDH_MEM_PAGE_PROMOTE    = 23,
    TINYCVIRT_TDH_PHYMEM_PAGE_RDMD    = 24,
    TINYCVIRT_TDH_MEM_SEPT_RD         = 25,
    TINYCVIRT_TDH_VP_RD               = 26,
    TINYCVIRT_TDH_MNG_KEY_RECLAIMID   = 27,
    TINYCVIRT_TDH_PHYMEM_PAGE_RECLAIM = 28,
    TINYCVIRT_TDH_MEM_PAGE_REMOVE     = 29,
    TINYCVIRT_TDH_MEM_SEPT_REMOVE     = 30,
    TINYCVIRT_TDH_SYS_KEY_CONFIG      = 31,
    TINYCVIRT_TDH_SYS_INFO            = 32,
    TINYCVIRT_TDH_SYS_INIT            = 33,
    TINYCVIRT_TDH_SYS_RD              = 34,
    TINYCVIRT_TDH_SYS_LP_INIT         = 35,
    TINYCVIRT_TDH_SYS_TDMR_INIT       = 36,
    TINYCVIRT_TDH_SYS_RDALL           = 37,
    TINYCVIRT_TDH_MEM_TRACK           = 38,
    TINYCVIRT_TDH_MEM_RANGE_UNBLOCK   = 39,
    TINYCVIRT_TDH_PHYMEM_CACHE_WB     = 40,
    TINYCVIRT_TDH_PHYMEM_PAGE_WBINVD  = 41,
    TINYCVIRT_TDH_MEM_SEPT_WR         = 42,
    TINYCVIRT_TDH_VP_WR               = 43,
    TINYCVIRT_TDH_SYS_LP_SHUTDOWN     = 44,
    TINYCVIRT_TDH_SYS_CONFIG          = 45,
    TINYCVIRT_TDH_SYS_SHUTDOWN        = 52,
    TINYCVIRT_TDH_SYS_UPDATE          = 53
};

/* The migration family (TDH.EXPORT.* / TDH.IMPORT.*, leaves
 * 64-87) is not part of this face: live migration is a
 * separate facility with its own state machine, and no leaf
 * here pretends to cover it. */

/* ---------------------------------------------------------- */
/* The status word.  Every SEAMCALL answers in RAX: bit 63   */
/* is the error flag, bit 62 non-recoverable, bit 61 fatal   */
/* (the TD must be destroyed), bits 47:40 the error class,   */
/* bits 39:32 details, bits 31:0 the operand / detail word.  */
/* The all-ones class 0xFF is reserved for software status   */
/* the module never produces; VMfailInvalid is its member    */
/* for "SEAM firmware not loaded" - the CPU raises it when   */
/* SEAMCALL executes with no module in place.                */
/* ---------------------------------------------------------- */

#define TINYCVIRT_TDX_STATUS_VMFAILINVALID 0x8000FF00FFFF0000ull

enum tinycvirt_tdx_status_class {
    TINYCVIRT_TDX_ST_OK = 0,
    TINYCVIRT_TDX_ST_VMFAILINVALID, /* module proven absent    */
    TINYCVIRT_TDX_ST_ERROR,         /* error, TD may continue  */
    TINYCVIRT_TDX_ST_NON_RECOVERABLE,
    TINYCVIRT_TDX_ST_FATAL          /* error, TD must die      */
};

static inline int tinycvirt_tdx_status_is_error(uint64_t st)
{
    return (int)(st >> 63);
}
static inline uint32_t tinycvirt_tdx_status_error_class(uint64_t st)
{
    return (uint32_t)((st >> 40) & 0xffu);
}
static inline uint32_t tinycvirt_tdx_status_operand(uint64_t st)
{
    return (uint32_t)(st & 0xffffffffu);
}
static inline enum tinycvirt_tdx_status_class
tinycvirt_tdx_status_classify(uint64_t st)
{
    if (st == 0)
        return TINYCVIRT_TDX_ST_OK;
    if (st == TINYCVIRT_TDX_STATUS_VMFAILINVALID)
        return TINYCVIRT_TDX_ST_VMFAILINVALID;
    if (st & (1ull << 61))
        return TINYCVIRT_TDX_ST_FATAL;
    if (st & (1ull << 62))
        return TINYCVIRT_TDX_ST_NON_RECOVERABLE;
    return TINYCVIRT_TDX_ST_ERROR;
}

/* ---------------------------------------------------------- */
/* The transport.  A SEAMCALL's register image, in and out:  */
/* RAX carries the leaf in and the status word out; the      */
/* operand registers are the struct's fields.  The default   */
/* transport is the instruction (tinycvirt-tdx-ops.s); a     */
/* registered transport replaces it wholesale, which is how  */
/* the command stream is exercised as data where no module   */
/* exists.  Transports return 0 when the call was issued     */
/* (the status word then decides), negative for a transport  */
/* that could not issue at all.                              */
/*                                                           */
/* The hardware transport executes SEAMCALL, which faults    */
/* outside VMX root operation with a module in place: it is  */
/* reached only behind this face's gates (module probe, TD   */
/* creation) or behind a TD object those gates produced.     */
/* The raw tinycvirt_tdx_seamcall() itself is plumbing and   */
/* does not gate, exactly like the SEV face's PSP issue.     */
/*                                                           */
/* One consequence of the replaceable transport, for the     */
/* gates: registering a transport is the platform layer's    */
/* own declaration that a SEAMCALL path exists, so the       */
/* creation gate accepts that declaration in place of the    */
/* CPUID enumeration - the SEV face's rule for a registered  */
/* PSP transport, applied here.  The vendor check is not     */
/* replaced: it stands in front of both.  With no transport  */
/* registered, the enumeration and the probe's SYS.INFO      */
/* answer are the only presence evidence, exactly as the     */
/* top of this header describes.                             */
/* ---------------------------------------------------------- */

struct tinycvirt_tdx_args {
    uint64_t rcx, rdx, r8, r9, r10, r11;
};

typedef int (*tinycvirt_tdx_seamcall_fn)(void *ctx, uint32_t leaf,
                                         struct tinycvirt_tdx_args *args,
                                         uint64_t *status);

void tinycvirt_tdx_seamcall_register(tinycvirt_tdx_seamcall_fn fn,
                                     void *ctx);
int tinycvirt_tdx_seamcall(uint32_t leaf, struct tinycvirt_tdx_args *args,
                           uint64_t *status);
/* The instruction itself; the default transport. */
int tinycvirt_tdx_seamcall_hw(uint32_t leaf, struct tinycvirt_tdx_args *args,
                              uint64_t *status);

/* ---------------------------------------------------------- */
/* ABI structures                                             */
/* ---------------------------------------------------------- */

/* TD_PARAMS: the 1024-byte, 1024-aligned input to
 * TDH.MNG.INIT.  The CPUID configuration tail holds up to
 * 48 (leaf, subleaf) value sets; which leaves are
 * configurable is the module's list, read from SYS.INFO. */
struct tinycvirt_tdx_cpuid_value {
    uint32_t eax, ebx, ecx, edx;
};

struct tinycvirt_tdx_params {
    uint64_t attributes;    /* 0x00 */
    uint64_t xfam;          /* 0x08 */
    uint32_t max_vcpus;     /* 0x10 */
    uint32_t reserved0;     /* 0x14 */
    uint64_t eptp_controls; /* 0x18 */
    uint64_t exec_controls; /* 0x20 */
    uint16_t tsc_frequency; /* 0x28, in units of 25 MHz */
    uint8_t  reserved1[38]; /* 0x2A */
    uint64_t mrconfigid[6];    /* 0x50 */
    uint64_t mrowner[6];       /* 0x80 */
    uint64_t mrownerconfig[6]; /* 0xB0 */
    uint64_t reserved2[4];     /* 0xE0 */
    union {                    /* 0x100 */
        struct tinycvirt_tdx_cpuid_value cpuid_values[48];
        uint8_t reserved3[768];
    };
} __attribute__((packed, aligned(1024)));

#define TINYCVIRT_TDX_PARAMS_SIZE 1024

/* TD attributes (TD_PARAMS.attributes and the SYS.INFO
 * fixed masks). */
#define TINYCVIRT_TDX_ATTR_DEBUG   (1ull << 0)
#define TINYCVIRT_TDX_ATTR_PKS     (1ull << 30)
#define TINYCVIRT_TDX_ATTR_KL      (1ull << 31)
#define TINYCVIRT_TDX_ATTR_PERFMON (1ull << 63)

/* TD execution controls (TD_PARAMS.exec_controls). */
#define TINYCVIRT_TDX_EXEC_MAX_GPAW (1ull << 0)

/* TDSYSINFO_STRUCT: what TDH.SYS.INFO writes - a 1024-byte,
 * 1024-aligned buffer whose fixed part is below; the CPUID
 * configuration entries follow num_cpuid_config, each 24
 * bytes.  The CMR array is a separate caller buffer of
 * TINYCVIRT_TDX_MAX_CMRS entries (512-byte aligned). */
struct tinycvirt_tdx_cpuid_config {
    uint32_t leaf, sub_leaf;
    uint32_t eax, ebx, ecx, edx;
};

struct tinycvirt_tdx_sys_info {
    uint32_t attributes;              /* 0x00 */
    uint32_t vendor_id;               /* 0x04 */
    uint32_t build_date;              /* 0x08 */
    uint16_t build_num;               /* 0x0C */
    uint16_t minor_version;           /* 0x0E */
    uint16_t major_version;           /* 0x10 */
    uint8_t  reserved0[14];           /* 0x12 */
    uint16_t max_tdmrs;               /* 0x20 */
    uint16_t max_reserved_per_tdmr;   /* 0x22 */
    uint16_t pamt_entry_size;         /* 0x24 */
    uint8_t  reserved1[10];           /* 0x26 */
    uint16_t tdcs_base_size;          /* 0x30, in 4 KiB units */
    uint8_t  reserved2[2];            /* 0x32 */
    uint16_t tdvps_base_size;         /* 0x34, in 4 KiB units */
    uint8_t  tdvps_xfam_dependent_size; /* 0x36 */
    uint8_t  reserved3[9];            /* 0x37 */
    uint64_t attributes_fixed0;       /* 0x40 */
    uint64_t attributes_fixed1;       /* 0x48 */
    uint64_t xfam_fixed0;             /* 0x50 */
    uint64_t xfam_fixed1;             /* 0x58 */
    uint8_t  reserved4[32];           /* 0x60 */
    uint32_t num_cpuid_config;        /* 0x80 */
    /* struct tinycvirt_tdx_cpuid_config entries follow */
};

#define TINYCVIRT_TDX_SYS_INFO_SIZE 1024
#define TINYCVIRT_TDX_MAX_CMRS 32

struct tinycvirt_tdx_cmr {
    uint64_t base;
    uint64_t size;
};

/* Metadata field identifiers (TDH.MNG.RD/WR, TDH.VP.RD/WR,
 * TDH.SYS.RD): bit 63 marks a non-architectural field, bits
 * 62:56 the field class, bits 31:0 the field code, whose
 * low bits index multi-element fields.  The class codes
 * below are the architected ones; the field codes
 * themselves are the module ABI's tables, supplied by the
 * caller like the TD_PARAMS CPUID values are. */
#define TINYCVIRT_TDX_FIELD_ID(cls, field) \
    ((((uint64_t)(cls)) << 56) | ((uint64_t)(uint32_t)(field)))
#define TINYCVIRT_TDX_FIELD_NON_ARCH (1ull << 63)
#define TINYCVIRT_TDX_CLASS_TDVPS_VMCS         0
#define TINYCVIRT_TDX_CLASS_TDVPS_GUEST_GPR    16
#define TINYCVIRT_TDX_CLASS_TDVPS_OTHER_GUEST  17
#define TINYCVIRT_TDX_CLASS_TDVPS_MANAGEMENT   32
#define TINYCVIRT_TDX_CLASS_TD_EXEC_CONTROLS   17 /* TD-scope class */

/* GPA + SEPT level operand shared by the MEM leaves:
 * level 0 is a 4 KiB mapping, 1 is 2 MiB, 2 is 1 GiB. */
#define TINYCVIRT_TDX_GPA_LEVEL(gpa, level) \
    (((uint64_t)(gpa) & 0x000FFFFFFFFFF000ull) | ((uint64_t)(level) & 7ull))
#define TINYCVIRT_TDX_LEVEL_4K 0
#define TINYCVIRT_TDX_LEVEL_2M 1
#define TINYCVIRT_TDX_LEVEL_1G 2

/* MR.EXTEND measures a page in chunks of this size. */
#define TINYCVIRT_TDX_EXTEND_CHUNK 256

/* ---------------------------------------------------------- */
/* Objects                                                    */
/* ---------------------------------------------------------- */

enum tinycvirt_tdx_td_state {
    TINYCVIRT_TDX_TD_EMPTY = 0,  /* no module state            */
    TINYCVIRT_TDX_TD_CREATED,    /* TDR + TDCS + key configured */
    TINYCVIRT_TDX_TD_LAUNCHED,   /* measured and finalized      */
    TINYCVIRT_TDX_TD_RUNNING,
    TINYCVIRT_TDX_TD_TORN_DOWN   /* reclaimed; pages returned   */
};

#define TINYCVIRT_TDX_MAX_VCPUS 16
/* Pages one TD's bookkeeping can track for teardown
 * reclaim: control pages, SEPT pages and private pages the
 * launch added. */
#define TINYCVIRT_TDX_MAX_PAGES 1024

struct tinycvirt_tdx_td;
struct tinycvirt_tdx_vp {
    struct tinycvirt_regs regs; /* glue-visible GPR view   */

    struct tinycvirt_tdx_td *td;
    uint64_t tdvpr_pa;
    int created;
    int id;
};

enum tinycvirt_tdx_decision {
    TINYCVIRT_TDX_RESUME = 0,
    TINYCVIRT_TDX_FORWARD,
    TINYCVIRT_TDX_TERMINATE
};

/* A backend-only answer, never a handler decision (the
 * SEV face's yield, same discipline): the run loop re-enters
 * the handler with the same exit, or re-enters the guest
 * when no handler is registered. */
#define TINYCVIRT_TDX_YIELD 3

typedef int (*tinycvirt_tdx_exit_fn)(void *ctx,
                                     struct tinycvirt_tdx_vp *vp,
                                     struct tinycvirt_exit *exit);


struct tinycvirt_tdx_exit_handler {
    tinycvirt_tdx_exit_fn cb;
    void *ctx;
};

struct tinycvirt_tdx_td {
    struct tinycvirt_pool pool;  /* caller's memory, from create */
    uint64_t tdr_pa;
    uint16_t hkid;
    int state;                   /* enum tinycvirt_tdx_td_state */
    uint64_t last_status;        /* raw status of the last leaf */
    tinycvirt_tdx_seamcall_fn transport; /* NULL: the global one */
    void *transport_ctx;
    /* Every non-TDR page handed to the module, in hand-out
     * order; teardown reclaims in reverse.  The TDR is
     * reclaimed separately, last, after the key. */
    uint64_t pages[TINYCVIRT_TDX_MAX_PAGES];
    unsigned npages;
    struct tinycvirt_tdx_vp *vps[TINYCVIRT_TDX_MAX_VCPUS];
    unsigned nvps;
    struct tinycvirt_tdx_exit_handler handler;
    struct tinycvirt_tdx_exit_handler backend;
};

/* Replace a TD's transport (the test seam; production TDs
 * leave it NULL and ride the global transport). */
void tinycvirt_tdx_td_set_transport(struct tinycvirt_tdx_td *td,
                                    tinycvirt_tdx_seamcall_fn fn,
                                    void *ctx);
void tinycvirt_tdx_set_handler(struct tinycvirt_tdx_td *td,
                               tinycvirt_tdx_exit_fn cb, void *ctx);
void tinycvirt_tdx_backend_register(struct tinycvirt_tdx_td *td,
                                    tinycvirt_tdx_exit_fn cb, void *ctx);

/* ---------------------------------------------------------- */
/* Layer 1: system leaves                                     */
/* ---------------------------------------------------------- */

/* The presence proof.  Gates on the vendor and the CPUID
 * enumeration first (TINYCVIRT_E_VENDOR / TINYCVIRT_E_NODEV
 * without issuing anything), then issues TDH.SYS.INFO:
 * success is the module present and answering; a
 * VMfailInvalid status is the module proven absent
 * (TINYCVIRT_E_NODEV, *raw_status carries the proof); any
 * other error status is TINYCVIRT_E_IO.  info_buf is the
 * caller's 1024-byte, 1024-aligned TDSYSINFO buffer, cmr_buf
 * the caller's TINYCVIRT_TDX_MAX_CMRS-entry CMR buffer. */
int tinycvirt_tdx_module_probe(struct tinycvirt_tdx_sys_info *info_buf,
                               struct tinycvirt_tdx_cmr *cmr_buf,
                               uint64_t *raw_status);

/* The remaining SYS leaves take the leaf's RCX operand
 * directly where the ABI gives them one; each gates like
 * the probe before issuing. */
int tinycvirt_tdx_sys_init(uint64_t version);
int tinycvirt_tdx_sys_lp_init(void);
int tinycvirt_tdx_sys_lp_shutdown(void);
int tinycvirt_tdx_sys_key_config(uint64_t rcx_operand);
int tinycvirt_tdx_sys_config(uint64_t tdmr_info_pa, uint32_t num_tdmrs,
                             uint64_t options);
int tinycvirt_tdx_sys_tdmr_init(uint64_t tdmr_entry_pa);
int tinycvirt_tdx_sys_rd(uint64_t field, uint64_t *value);
int tinycvirt_tdx_sys_rdall(uint64_t buffer_pa);
int tinycvirt_tdx_sys_shutdown(uint64_t rcx_operand);
int tinycvirt_tdx_sys_update(uint64_t rcx_operand);

/* ---------------------------------------------------------- */
/* Layer 1: TD and vCPU leaves                                */
/* ---------------------------------------------------------- */

/* Create a TD: gate, TDR page from the caller's pool,
 * TDH.MNG.CREATE with the caller's HKID, nr_tdcs_pages
 * TDCS pages (TDH.MNG.ADDCX), TDH.MNG.KEY.CONFIG.  On any
 * failure everything allocated is reclaimed and the TD is
 * back to EMPTY. */
int tinycvirt_tdx_td_create(struct tinycvirt_tdx_td *td,
                            void *pool_mem, unsigned long pool_size,
                            uint16_t hkid, unsigned nr_tdcs_pages);

/* Full teardown, the ABI's order: flush every vCPU,
 * TDH.MNG.VPFLUSHDONE, TDH.MEM.TRACK, reclaim the tracked
 * pages in reverse hand-out order, TDH.MNG.KEY.RECLAIMID,
 * reclaim the TDR.  Best effort per step; returns the first
 * error met.  Safe on an EMPTY or TORN_DOWN TD (a no-op). */
int tinycvirt_tdx_td_destroy(struct tinycvirt_tdx_td *td);

/* The individual leaves, for callers driving their own
 * sequence.  Each stores the raw status in td->last_status
 * and maps it (0, TINYCVIRT_E_NODEV for VMfailInvalid,
 * TINYCVIRT_E_IO otherwise). */
int tinycvirt_tdx_mng_addcx(struct tinycvirt_tdx_td *td, uint64_t tdcs_pa);
int tinycvirt_tdx_mng_key_config(struct tinycvirt_tdx_td *td);
int tinycvirt_tdx_mng_key_freeid(struct tinycvirt_tdx_td *td);
int tinycvirt_tdx_mng_key_reclaimid(struct tinycvirt_tdx_td *td);
int tinycvirt_tdx_mng_vpflushdone(struct tinycvirt_tdx_td *td);
int tinycvirt_tdx_mng_init(struct tinycvirt_tdx_td *td, uint64_t params_pa);
int tinycvirt_tdx_mng_rd(struct tinycvirt_tdx_td *td, uint64_t field,
                         uint64_t *value, uint64_t *next_field);
int tinycvirt_tdx_mng_wr(struct tinycvirt_tdx_td *td, uint64_t field,
                         uint64_t value, uint64_t mask);
int tinycvirt_tdx_mr_extend(struct tinycvirt_tdx_td *td, uint64_t gpa);
int tinycvirt_tdx_mr_finalize(struct tinycvirt_tdx_td *td);

int tinycvirt_tdx_vp_create(struct tinycvirt_tdx_td *td,
                            struct tinycvirt_tdx_vp *vp,
                            unsigned nr_tdcx_pages);
void tinycvirt_tdx_vp_destroy(struct tinycvirt_tdx_vp *vp);
int tinycvirt_tdx_vp_addcx(struct tinycvirt_tdx_vp *vp, uint64_t tdcx_pa);
int tinycvirt_tdx_vp_init(struct tinycvirt_tdx_vp *vp, uint64_t initial_rcx,
                          uint32_t x2apic_id);
int tinycvirt_tdx_vp_flush(struct tinycvirt_tdx_vp *vp);
int tinycvirt_tdx_vp_rd(struct tinycvirt_tdx_vp *vp, uint64_t field,
                        uint64_t *value, uint64_t *next_field);
int tinycvirt_tdx_vp_wr(struct tinycvirt_tdx_vp *vp, uint64_t field,
                        uint64_t value, uint64_t mask);

/* Memory leaves.  ext_err outputs of TDH.MEM.PAGE.ADD are
 * the module's extended error words; either may be NULL. */
int tinycvirt_tdx_mem_sept_add(struct tinycvirt_tdx_td *td, uint64_t gpa,
                               unsigned level, uint64_t sept_pa);
int tinycvirt_tdx_mem_page_add(struct tinycvirt_tdx_td *td, uint64_t gpa,
                               uint64_t hpa, uint64_t source_pa,
                               uint64_t *ext_err1, uint64_t *ext_err2);
int tinycvirt_tdx_mem_page_aug(struct tinycvirt_tdx_td *td, uint64_t gpa,
                               uint64_t hpa, uint64_t source_pa);
int tinycvirt_tdx_mem_page_remove(struct tinycvirt_tdx_td *td, uint64_t gpa,
                                  unsigned level);
int tinycvirt_tdx_mem_sept_remove(struct tinycvirt_tdx_td *td, uint64_t gpa,
                                  unsigned level, uint64_t *sept_pa_out);
int tinycvirt_tdx_mem_page_relocate(struct tinycvirt_tdx_td *td,
                                    uint64_t gpa, uint64_t new_hpa);
int tinycvirt_tdx_mem_page_promote(struct tinycvirt_tdx_td *td,
                                   uint64_t gpa, unsigned level);
int tinycvirt_tdx_mem_page_demote(struct tinycvirt_tdx_td *td, uint64_t gpa,
                                  unsigned level, uint64_t sept_pa);
int tinycvirt_tdx_mem_range_block(struct tinycvirt_tdx_td *td, uint64_t gpa,
                                  unsigned level);
int tinycvirt_tdx_mem_range_unblock(struct tinycvirt_tdx_td *td,
                                    uint64_t gpa, unsigned level);
int tinycvirt_tdx_mem_track(struct tinycvirt_tdx_td *td);
int tinycvirt_tdx_mem_rd(struct tinycvirt_tdx_td *td, uint64_t gpa,
                         uint64_t *value);
int tinycvirt_tdx_mem_wr(struct tinycvirt_tdx_td *td, uint64_t gpa,
                         uint64_t value);
int tinycvirt_tdx_mem_sept_rd(struct tinycvirt_tdx_td *td, uint64_t gpa,
                              unsigned level, uint64_t *entry,
                              uint64_t *ext_info);
int tinycvirt_tdx_mem_sept_wr(struct tinycvirt_tdx_td *td, uint64_t gpa,
                              unsigned level, uint64_t value);

/* The measured launch's two composed steps, public so a
 * caller driving the launch one operation at a time issues
 * exactly the steps launch_measured issues: each draws its
 * page from the TD's pool and tracks it for teardown, then
 * issues its leaves.  sept_add_new hands the module a fresh
 * SEPT page at (gpa, level); page_add_measured adds the
 * source page's contents at gpa as a private page and
 * extends the measurement over its 16 chunks. */
int tinycvirt_tdx_mem_sept_add_new(struct tinycvirt_tdx_td *td,
                                   uint64_t gpa, unsigned level);
int tinycvirt_tdx_mem_page_add_measured(struct tinycvirt_tdx_td *td,
                                        uint64_t gpa,
                                        uint64_t source_pa);

/* Physical-memory leaves (host-wide; issued through a TD's
 * transport because teardown is their main caller). */
int tinycvirt_tdx_phymem_page_reclaim(struct tinycvirt_tdx_td *td,
                                      uint64_t page_pa);
int tinycvirt_tdx_phymem_page_rdmd(struct tinycvirt_tdx_td *td,
                                   uint64_t page_pa, unsigned level,
                                   uint64_t entry_out[2]);
int tinycvirt_tdx_phymem_cache_wb(struct tinycvirt_tdx_td *td,
                                  uint64_t page_pa, unsigned level);
int tinycvirt_tdx_phymem_page_wbinvd(struct tinycvirt_tdx_td *td,
                                     uint64_t page_pa, unsigned level);

/* ---------------------------------------------------------- */
/* Exits: TDH.VP.ENTER and the shared decode                  */
/* ---------------------------------------------------------- */

/* What TDH.VP.ENTER hands back on a TD exit: RAX is the
 * status word (0 when the TD exited), RCX the exit
 * qualification word (the basic exit reason, in the VMX
 * numbering, in its low half, with the reason's flag bits
 * above it), RDX the extended exit qualification, R8 the
 * faulting GPA, R9 the VM-exit interruption information. */
struct tinycvirt_tdx_enter_out {
    uint64_t status;
    uint64_t rcx;
    uint64_t rdx;
    uint64_t r8;
    uint64_t r9;
};

/* Issue TDH.VP.ENTER once.  Returns 0 with *out filled when
 * the TD exited (out->status == 0); TINYCVIRT_E_NODEV when
 * the module is proven absent; TINYCVIRT_E_IO for any other
 * status, with td->last_status set. */
int tinycvirt_tdx_vp_enter(struct tinycvirt_tdx_vp *vp,
                           struct tinycvirt_tdx_enter_out *out);

/* Decode one TD exit into the shared x86 exit struct (the
 * 141 face's struct, raw reason preserved in basic).  The
 * mapping, TD reason to shared class:
 *   0 exception/NMI -> EXCEPTION (intr_info tells which)
 *   1 external interrupt -> INTERRUPT
 *   2 triple fault -> SHUTDOWN
 *   10 CPUID -> CPUID
 *   12 HLT -> HLT
 *   18 VMCALL, 52 TDCALL -> HYPERCALL
 *   30 I/O -> IO (port/size/direction from the qualification)
 *   31/32 RDMSR/WRMSR -> MSR
 *   48 EPT violation, 49 EPT misconfiguration -> MMIO
 *     (guest_phys carries the faulting GPA)
 * Every other TD reason has no counterpart in the shared
 * classification and decodes to TINYCVIRT_EXIT_UNKNOWN with
 * the raw code preserved.  Pure: no hardware is touched. */
void tinycvirt_tdx_decode_exit(const struct tinycvirt_tdx_enter_out *raw,
                               struct tinycvirt_exit *exit);


/* Run a launched TD's vCPU through the interception chain:
 * the handler decides first, FORWARD runs the registered
 * backend (or the default, which refuses everything by
 * name), a backend yield re-enters the handler.  An
 * interrupt-window exit re-enters without consulting the
 * chain; a shutdown exit tears the TD down and returns 0.
 * Returns 0 on termination, negative on error. */
int tinycvirt_tdx_vp_run(struct tinycvirt_tdx_vp *vp);
int tinycvirt_tdx_exit_forward(struct tinycvirt_tdx_vp *vp,
                               struct tinycvirt_exit *exit);


/* ---------------------------------------------------------- */
/* Layer 2: measured launch                                   */
/* ---------------------------------------------------------- */

struct tinycvirt_tdx_image_page {
    uint64_t gpa;
    const uint8_t *data;  /* one 4 KiB page; its address is the
                           * PAGE.ADD source address */
};

struct tinycvirt_tdx_launch {
    /* TD_PARAMS content, 1024 bytes at a 1024-aligned
     * address; the address is the MNG.INIT operand. */
    const struct tinycvirt_tdx_params *params;
    /* The image: npages 4 KiB pages, GPA-contiguous from
     * base_gpa, in GPA order. */
    const struct tinycvirt_tdx_image_page *pages;
    unsigned npages;
    uint64_t base_gpa;
    unsigned nr_vp_pages;    /* TDVPS pages for vCPU 0 (VP.ADDCX
                              * count), from the SYS.INFO sizes */
    uint64_t vp_init_rcx;    /* VP.INIT initial RCX operand */
    uint32_t vp_x2apic_id;   /* VP.INIT x2APIC ID operand */
    /* The TDCS field identifier of MRTD, from the module
     * ABI's TDCS field table for the module in use - ABI
     * data the caller supplies, like the TD_PARAMS CPUID
     * values; the readback reads its 6 elements in order. */
    uint64_t mrtd_field;
};

/* The one-key sequence, layer-1 calls only:
 *   MNG.INIT -> VP.CREATE + VP.ADDCX x nr_vp_pages +
 *   VP.INIT -> SEPT population for the image span (level 2
 *   once, level 1 per 2 MiB chunk) -> per page PAGE.ADD +
 *   MR.EXTEND over its 16 chunks -> MR.FINALIZE -> MRTD
 *   readback into mrtd_out (48 bytes).
 * Private and SEPT pages come from the TD's pool and are
 * tracked for teardown.  Any failure tears the TD down
 * completely and returns the failing step's code; the TD is
 * then TORN_DOWN, not half-launched. */
int tinycvirt_tdx_launch_measured(struct tinycvirt_tdx_td *td,
                                  const struct tinycvirt_tdx_launch *desc,
                                  struct tinycvirt_tdx_vp *vp0,
                                  uint8_t mrtd_out[48]);

/* ---------------------------------------------------------- */
/* Attestation handoff                                        */
/*                                                             */
/* A TD report is the guest's own product: the TD issues    */
/* TDG.MR.REPORT (TDCALL leaf 4) inside itself, binding 64   */
/* bytes of report data into a 1024-byte TDREPORT.  Nothing  */
/* on the host side can mint one.  What the host side owns   */
/* is the handoff: take a TDREPORT the guest produced, hand  */
/* it to the quote exchange, get a quote back.  The exchange */
/* itself - talking to the quoting service, fetching         */
/* collateral over the network - is the service side's work; */
/* this face provides the handoff point and the data shapes */
/* only, and refuses by name (TINYCVIRT_E_NODEV) when no     */
/* exchange is wired in.                                     */
/* ---------------------------------------------------------- */

#define TINYCVIRT_TDX_TDG_MR_REPORT 4 /* guest-side TDCALL leaf */
#define TINYCVIRT_TDX_REPORTDATA_SIZE 64
#define TINYCVIRT_TDX_TDREPORT_SIZE 1024

struct tinycvirt_tdx_report {
    uint8_t reportdata[TINYCVIRT_TDX_REPORTDATA_SIZE];
    uint8_t tdreport[TINYCVIRT_TDX_TDREPORT_SIZE];
};

/* The exchange callback the service side supplies: consume
 * a TDREPORT, produce a quote into the caller's buffer,
 * setting *quote_len to its size (in: capacity, out: used).
 * Returns 0 or a negative TINYCVIRT_E_* code. */
typedef int (*tinycvirt_tdx_quote_fn)(void *ctx, const uint8_t *tdreport,
                                      uint32_t tdreport_len,
                                      uint8_t *quote, uint32_t *quote_len);

int tinycvirt_tdx_quote_handoff(const struct tinycvirt_tdx_report *report,
                                tinycvirt_tdx_quote_fn exchange, void *ctx,
                                uint8_t *quote, uint32_t *quote_len);

#endif /* TINYCVIRT_TDX_H */
