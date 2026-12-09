/* tinycvirt-cove.h - CoVE operation layer (riscv64).
 *
 * Round 173.  Layer 2 over the generic RISC-V SBI transport in
 * tinycvirt.h: the transport (tinycvirt_rv_sbi_call and friends)
 * stays exactly as it was - CoVE still rides it, and the two
 * layers share state and may be interleaved freely.  What this
 * header adds is the operation layer the in-place Salus runs
 * (round 169) showed every CoVE payload otherwise has to
 * rediscover by hand: the mechanical facts of the TSM page
 * state machine and of the forwarded-call ABI, each of which
 * has exactly one correct form.  Those mechanics live here,
 * inside the library.  What stays the caller's decision is
 * everything that is actually a decision: which pages to
 * share, when to create a TVM, what image to load, which RAM
 * base and link address his own payload uses.
 *
 * The boundary, applied throughout:
 *  - A mechanism every caller must perform identically (the
 *    ordering a page must go through before the TSM will
 *    accept it, the way a forwarded guest call is answered,
 *    the way a guest reset exit is recognised) is performed
 *    by the library, silently: the caller never sees it.
 *  - An input only the caller can know (his image bytes, his
 *    chosen addresses) is never invented by the library; when
 *    such an input is wrong, the failing call fills a
 *    diagnostic (struct tinycvirt_cove_diag) that says, in
 *    terms of the caller's own artifacts, what was expected,
 *    what was given, how far apart they are, and how to fix
 *    it.  A bare error code is never the whole answer for
 *    caller-input failures.
 *
 * Shape follows the other technology faces (tinycvirt-sev.h):
 * same result codes (TINYCVIRT_OK / TINYCVIRT_E_*), same
 * three-way exit decisions, options structs for anything with
 * more than a couple of knobs, caller-supplied memory only.
 */
#ifndef TINYCVIRT_COVE_H
#define TINYCVIRT_COVE_H

#include "tinycvirt.h"

#if defined(TINYCPLAT_ARCH_RISCV64)

/* ---- extension and function ids (the ABI names) ---- */

#define TINYCVIRT_COVE_EID_HOST   0x434F5648ul  /* "COVH" */
#define TINYCVIRT_COVE_EID_GUEST  0x434F5647ul  /* "COVG" */
#define TINYCVIRT_COVE_EID_NACL   0x4E41434Cul  /* "NACL" */

#define TINYCVIRT_COVE_FID_TSM_GET_INFO        0
#define TINYCVIRT_COVE_FID_TSM_CONVERT_PAGES   1
#define TINYCVIRT_COVE_FID_TSM_RECLAIM_PAGES   2
#define TINYCVIRT_COVE_FID_TSM_INITIATE_FENCE  3
#define TINYCVIRT_COVE_FID_TSM_LOCAL_FENCE     4
#define TINYCVIRT_COVE_FID_TVM_CREATE          5
#define TINYCVIRT_COVE_FID_TVM_FINALIZE        6
#define TINYCVIRT_COVE_FID_TVM_DESTROY         7
#define TINYCVIRT_COVE_FID_TVM_ADD_REGION      8
#define TINYCVIRT_COVE_FID_TVM_ADD_PT_PAGES    9
#define TINYCVIRT_COVE_FID_TVM_ADD_MEASURED    10
#define TINYCVIRT_COVE_FID_TVM_ADD_ZERO        11
#define TINYCVIRT_COVE_FID_TVM_ADD_SHARED      12
#define TINYCVIRT_COVE_FID_TVM_CPU_CREATE      13
#define TINYCVIRT_COVE_FID_TVM_CPU_RUN         14
#define TINYCVIRT_COVE_FID_TVM_INITIATE_FENCE  15
#define TINYCVIRT_COVE_FID_TVM_BLOCK_PAGES     16
#define TINYCVIRT_COVE_FID_TVM_UNBLOCK_PAGES   17
#define TINYCVIRT_COVE_FID_TVM_REMOVE_PAGES    20

#define TINYCVIRT_COVE_GFID_ADD_MMIO       0
#define TINYCVIRT_COVE_GFID_REMOVE_MMIO    1
#define TINYCVIRT_COVE_GFID_SHARE_MEMORY   2
#define TINYCVIRT_COVE_GFID_UNSHARE_MEMORY 3
/* There is no "populate" guest function.  Guest FID 4 is
 * the TSM's own AllowExternalInterrupt, and a call issued
 * with FID 4 is answered by the TSM itself (an address in
 * the interrupt-id slot is InvalidParam) without ever
 * reaching the host - measured against the real TSM in
 * round 192, after an earlier draft of this header had
 * spelled FID 4 as a populate request.  Host content
 * behind a shared range (a disk image behind a memory
 * window is the serving shape) is populated by access:
 * once the guest has converted the range with
 * GFID_SHARE_MEMORY and the host has consented, each
 * first touch of a page faults out to the host, which
 * maps its content page in with
 * TINYCVIRT_COVE_FID_TVM_ADD_SHARED and resumes the
 * guest.  The guest asks for the conversion, never for
 * the pages. */


#define TINYCVIRT_COVE_PAGE 4096ul

/* TSM state value that means Ready (TsmGetInfo). */
#define TINYCVIRT_COVE_TSM_READY 2

/* ---- diagnostics for caller-input failures ----
 *
 * When a call fails because of something only the caller
 * could have supplied differently, diag->code carries the
 * TINYCVIRT_E_* code and diag->text carries the full
 * explanation: expected value, given value, the difference,
 * and the concrete fix - written about the caller's own
 * image and addresses, never about library internals.
 * Passing diag = 0 is allowed; the code alone is returned. */
struct tinycvirt_cove_diag {
    int  code;
    char text[640];
};

void tinycvirt_cove_diag_clear(struct tinycvirt_cove_diag *d);

/* ---- caller-supplied page source ----
 *
 * The library allocates nothing of its own.  Every page it
 * needs comes through this callback, over memory the caller
 * owns (the round-169 payload's bump allocator over its RAM
 * is the reference shape).  alloc_pages returns the base
 * address of n contiguous pages, or 0 when it cannot. */
struct tinycvirt_cove_alloc {
    void *ctx;
    unsigned long (*alloc_pages)(void *ctx, unsigned long n);
};

/* ---- TSM information, decoded ---- */

struct tinycvirt_cove_tsm_info {
    unsigned int  state;             /* TINYCVIRT_COVE_TSM_READY */
    unsigned int  version;
    unsigned long tvm_state_pages;
    unsigned long tvm_max_vcpus;
    unsigned long tvm_vcpu_state_pages;
};

/* Probe the CoVE host extension: nonzero when present. */
long tinycvirt_cove_probe(void);

/* Read and decode TsmInfo.  Fails with a diagnostic when the
 * TSM does not answer or is not in the Ready state. */
int tinycvirt_cove_tsm_info(struct tinycvirt_cove_tsm_info *info,
                            struct tinycvirt_cove_diag *diag);

/* ---- page donation (layer-2 form of ConvertPages) ----
 *
 * Converts n pages at base for TSM use.  The conversion is
 * only the first half of the mechanism: the TSM accepts
 * converted pages in a following call only once the
 * conversion has been fenced through, so this operation
 * performs the complete sequence internally and returns with
 * the pages ready to hand over.  Callers never issue a fence
 * themselves.  Reclaim is the mirror operation. */
int tinycvirt_cove_convert_pages(unsigned long base, unsigned long pages,
                                 struct tinycvirt_cove_diag *diag);
int tinycvirt_cove_reclaim_pages(unsigned long base, unsigned long pages,
                                 struct tinycvirt_cove_diag *diag);

/* ---- the standard guest communication channel ----
 *
 * A channel is a guest page range the host and the TVM guest
 * agree to communicate through.  The agreement is registered
 * with the library (tinycvirt_cove_channel_create) before the
 * run; everything after that is mechanism and happens inside
 * the run loop:
 *  - the guest asks for the share through the guest-side call
 *    below; the run loop recognises the request, performs
 *    whatever the page's current state requires before the
 *    share may complete (for a page that already holds guest
 *    data that is the full withdrawal sequence; for a fresh
 *    page, consent alone), and answers for the host;
 *  - data crosses only as memory content of the channel page:
 *    the first guest access is backed by host pages the
 *    library supplies, and both sides read and write those
 *    pages.  Nothing is ever carried in call registers beyond

 *    the ABI fields themselves - the forwarding path does not
 *    preserve spare registers, and extension ids the library
 *    has not assigned are not forwarded at all, which is why
 *    the channel's ids are the library's to manage.
 * populated is caller knowledge: 1 when the page already
 * holds guest data at registration time, 0 when it is a fresh
 * page of the declared region.
 *
 * A channel the host serves content into - a disk image
 * behind a memory window is the serving shape - is filled
 * before the guest can read it: the caller names the
 * content with tinycvirt_cove_channel_supply after creating
 * the channel, and the library copies it into the backing
 * when the backing is made, instead of zero-filling it.
 * The backing is mapped whole, at the channel's base, on
 * the guest's first touch of any page of the range (round
 * 192 measured why: mapping the whole range at the first
 * touch's own page overruns the range when that touch is
 * not at its base, and the TSM refuses the call). */

#define TINYCVIRT_COVE_MAX_CHANNELS 4

struct tinycvirt_cove_channel {
    unsigned long gpa;         /* guest address of the range */
    unsigned long len;         /* bytes (page multiple)      */
    int           populated;   /* caller-declared, see above */
    int           established; /* library: share completed   */
    unsigned long backing;     /* library: host page address
                                * backing the channel, 0 until
                                * the guest first touches it   */
    const unsigned char *content; /* caller: bytes the library
                                * fills the backing with at
                                * first touch (channel_supply),
                                * 0 = zero-filled backing     */

};

struct tinycvirt_cove_tvm {
    unsigned long id;
    int           created;
    int           finalized;
    struct tinycvirt_cove_tsm_info info;
    unsigned long *shmem;      /* NACL shared memory (3 pages) */
    unsigned long region_base; /* declared guest RAM region  */
    unsigned long region_pages;
    unsigned long file_pages;  /* populated by the image     */
    unsigned long footprint_pages; /* file + zero-filled tail */
    /* the split load's progress (begin / feed / finalize
     * below): the region is declared at begin, load_fed
     * counts the pages measured in so far, and the entry
     * pair begin recorded is what finalize seals with */
    int           load_active;
    unsigned long load_fed;
    unsigned long load_entry;
    unsigned long load_entry_arg;
    struct tinycvirt_cove_channel channels[TINYCVIRT_COVE_MAX_CHANNELS];
    int           nchannels;
};

int tinycvirt_cove_channel_create(struct tinycvirt_cove_tvm *tvm,
                                  unsigned long gpa, unsigned long len,
                                  int populated,
                                  struct tinycvirt_cove_diag *diag);
/* Name the content a channel's backing is filled with when
 * the guest first touches the range: len bytes are copied
 * from bytes at that moment.  Call after create, before (or
 * during) the run, and before the guest's first touch; a
 * channel with no supply is zero-filled.  This is how a
 * host serves read content - a disk image - into a range
 * the guest converted: the guest asks for the conversion,
 * never for the pages, and reads the content as memory. */
void tinycvirt_cove_channel_supply(struct tinycvirt_cove_channel *ch,
                                   const unsigned char *bytes);

/* The channel's host-side data pointer once backed, else 0. */
unsigned long *tinycvirt_cove_channel_data(
    struct tinycvirt_cove_channel *ch);

/* Guest side of the channel: probe the guest extension and
 * issue the share request the host run loop answers.  The
 * extension and function ids are the library's assignment;
 * the guest never names them itself. */
long tinycvirt_cove_guest_probe(void);
struct tinycvirt_rv_sbi_ret tinycvirt_cove_guest_share_memory(
    unsigned long gpa, unsigned long len);

/* ---- TVM lifecycle ---- */

/* Create the TVM: takes the create block (page directory +
 * state pages, sized from the TSM's own geometry) from the
 * caller's page source, prepares it, and creates.  On failure
 * nothing is left half-created. */
int tinycvirt_cove_tvm_create(struct tinycvirt_cove_tvm *tvm,
                              const struct tinycvirt_cove_alloc *alloc,
                              struct tinycvirt_cove_diag *diag);
/* Register the shared-memory area the exit path reads guest
 * registers from.  Pages come from the caller's source and
 * are ordinary host memory. */
int tinycvirt_cove_tvm_attach_shmem(struct tinycvirt_cove_tvm *tvm,
                                    const struct tinycvirt_cove_alloc *alloc,
                                    struct tinycvirt_cove_diag *diag);
/* Donate n page-table pages to the TVM. */
int tinycvirt_cove_tvm_add_pt_pages(struct tinycvirt_cove_tvm *tvm,
                                    const struct tinycvirt_cove_alloc *alloc,
                                    unsigned long pages,
                                    struct tinycvirt_cove_diag *diag);
int tinycvirt_cove_tvm_destroy(struct tinycvirt_cove_tvm *tvm,
                               struct tinycvirt_cove_diag *diag);

/* ---- image loading ----
 *
 * The caller hands over his image as bytes plus the two
 * lengths only he knows: file_len (the bytes the image file
 * actually carries) and footprint_len (the image's whole
 * memory footprint - file bytes plus the zero-filled tail
 * his linker reserves after them, i.e. _end minus the load
 * base, rounded up to a page).  The library declares the
 * guest region from these, fills the file part as measured
 * pages, and leaves the tail to be zero-filled on first
 * touch from inside the run loop; the caller never counts
 * tail pages himself.  region_pages optionally widens the
 * declared region beyond the footprint (0 = exactly the
 * footprint): pages in the widened part are neither measured
 * nor zero-filled - they exist so a channel page can live
 * inside the declared region.
 *
 * Validation failures are caller-input failures and fill the
 * diagnostic in full (expected / given / difference / fix). */
struct tinycvirt_cove_load_options {
    const unsigned char *image;
    unsigned long file_len;
    unsigned long footprint_len;
    unsigned long guest_base;
    unsigned long region_pages;  /* 0 = footprint pages */
    unsigned long entry;         /* guest address; 0 = guest_base */
    unsigned long entry_arg;
};

/* Validate load options without touching the TSM: the same
 * checks tinycvirt_cove_tvm_load_image performs first. */
int tinycvirt_cove_load_validate(const struct tinycvirt_cove_load_options *o,
                                 struct tinycvirt_cove_diag *diag);
int tinycvirt_cove_tvm_load_image(struct tinycvirt_cove_tvm *tvm,
                                  const struct tinycvirt_cove_alloc *alloc,
                                  const struct tinycvirt_cove_load_options *o,
                                  struct tinycvirt_cove_diag *diag);

/* The image load in its split form, for a caller that
 * feeds the image in pieces as the pieces arrive (the
 * assistant face's batches): begin performs the load
 * validation that does not depend on holding the bytes
 * (load_image adds the byte-source requirement on top)
 * and declares the guest region; each feed measures one
 * contiguous run of the file's bytes in at the feed
 * cursor, in order; finalize seals the TVM with the
 * entry begin recorded, and fails TINYCVIRT_E_STATE
 * while file pages are still owed.  A whole load_image
 * is exactly begin + one feed of the whole file +
 * finalize, and shares their code. */
int tinycvirt_cove_tvm_begin_load(struct tinycvirt_cove_tvm *tvm,
                                  const struct tinycvirt_cove_load_options *o,
                                  struct tinycvirt_cove_diag *diag);
int tinycvirt_cove_tvm_feed(struct tinycvirt_cove_tvm *tvm,
                            const struct tinycvirt_cove_alloc *alloc,
                            const void *src, unsigned long n_bytes,
                            struct tinycvirt_cove_diag *diag);
int tinycvirt_cove_tvm_finalize(struct tinycvirt_cove_tvm *tvm,
                                struct tinycvirt_cove_diag *diag);

/* ---- the run loop and its exit decoding ----
 *
 * The guest's exits are classified by the library before any
 * caller code sees them, in the order the hardware facts
 * demand: the raw cause decides the class first (a guest
 * system-reset request arrives as a fatal ecall exit and is
 * the normal end of a run, not an error), and only then is
 * the decoded message read.  The handler receives the decoded
 * struct - the shared reason, the CoVE class, and for ecall
 * exits the decoded extension/function ids and ABI arguments
 * (the fields that survive forwarding; no other register is
 * promised content) - and answers with the shared three-way
 * decision.  Exits the library completes by itself (channel
 * shares for registered channels, channel backing, zero-fill
 * of the image tail) never reach the handler at all.
 *
 * On a share exit for a range no channel covers, the handler
 * is consulted first; if it registers a matching channel and
 * answers RESUME, the library performs the share.  Otherwise
 * the standard disposition answers the guest with a
 * not-supported result and the run continues. */
enum tinycvirt_cove_exit_class {
    TINYCVIRT_COVE_EXIT_TERMINATED = 0, /* vCPU ended, not an ecall */
    TINYCVIRT_COVE_EXIT_RESET,          /* guest reset/shutdown    */
    TINYCVIRT_COVE_EXIT_SHARE,          /* channel share request   */
    TINYCVIRT_COVE_EXIT_ECALL,          /* other forwarded ecall   */
    TINYCVIRT_COVE_EXIT_PAGE_FAULT,     /* fault the library could
                                         * not place: outside the
                                         * region and every channel */
    TINYCVIRT_COVE_EXIT_UNKNOWN
};

struct tinycvirt_cove_exit {
    enum tinycvirt_exit_reason reason;  /* shared decoding      */
    enum tinycvirt_cove_exit_class cls; /* CoVE classification  */
    unsigned long cause;                /* raw exit cause       */
    long          run_value;            /* raw run return value */
    unsigned long eid;                  /* ecall exits: decoded */
    unsigned long fid;
    unsigned long args[6];              /* ecall ABI fields     */
    unsigned long fault_gpa;            /* page-fault exits     */
};

struct tinycvirt_cove_vcpu {
    struct tinycvirt_cove_tvm *tvm;
    unsigned long index;
    int           created;
    struct tinycvirt_cove_exit exit;    /* last decoded exit    */
    unsigned long exits;
    unsigned long zero_pages_filled;    /* library counters:    */
    unsigned long shared_pages_backed;  /* observable results   */
    int           terminate;
};

typedef enum tinycvirt_exit_decision (*tinycvirt_cove_exit_handler)(
    struct tinycvirt_cove_vcpu *vcpu,
    struct tinycvirt_cove_exit *exit, void *ctx);

int tinycvirt_cove_vcpu_create(struct tinycvirt_cove_tvm *tvm,
                               struct tinycvirt_cove_vcpu *vcpu,
                               const struct tinycvirt_cove_alloc *alloc,
                               unsigned long index,
                               struct tinycvirt_cove_diag *diag);
/* Run until the guest terminates (reset included), the
 * handler answers TERMINATE, or a call fails.  Returns
 * TINYCVIRT_RUN_TERMINATED, TINYCVIRT_RUN_PAUSED (handler
 * asked to pause via tinycvirt_cove_vcpu_pause), or a
 * negative TINYCVIRT_E_* code with the diagnostic filled. */
int tinycvirt_cove_vcpu_run(struct tinycvirt_cove_vcpu *vcpu,
                            const struct tinycvirt_cove_alloc *alloc,
                            tinycvirt_cove_exit_handler fn, void *ctx,
                            struct tinycvirt_cove_diag *diag);
void tinycvirt_cove_vcpu_terminate(struct tinycvirt_cove_vcpu *vcpu);
void tinycvirt_cove_vcpu_pause(struct tinycvirt_cove_vcpu *vcpu);

/* Answer an uncovered share exit from inside the handler:
 * accept performs the share for the exit's range (the range
 * must be registered as a channel first); reject answers the
 * guest with not-supported.  Outside a share exit both are
 * no-ops returning TINYCVIRT_E_STATE. */
int tinycvirt_cove_share_accept(struct tinycvirt_cove_vcpu *vcpu);
int tinycvirt_cove_share_reject(struct tinycvirt_cove_vcpu *vcpu);

/* ---- host placement contract ----
 *
 * A host payload under this TSM is entered at the address its
 * image occupies inside the host VM's RAM, which is not the
 * physical address the loader placed it at: the TSM copies
 * the loaded image to (RAM base + TINYCVIRT_COVE_KERNEL_OFFSET)
 * and enters it there.  The payload must therefore be linked
 * at the in-VM execution address.  This is a property of the
 * caller's own link, so the library does not choose it - but
 * it owns the contract: the library entry stub
 * (tinycvirt-cove-entry.s, staged as the payload's flatstart)
 * records the address the payload actually executes at, and
 * the check below compares it with the address the payload
 * was linked at.  A payload that uses the library stub and
 * calls this check once at entry never has to know either
 * address by hand; a payload that brings its own loader and
 * entry code keeps the contract as its own responsibility -
 * no library surface can discharge it from outside. */
#define TINYCVIRT_COVE_KERNEL_OFFSET 0x200000ul

/* The in-VM execution base for a machine RAM base. */
unsigned long tinycvirt_cove_host_exec_base(unsigned long ram_base);
/* Check a (linked-at, ram-base) pair against the contract;
 * on mismatch the diagnostic names both addresses, their
 * difference, and the relink that fixes it. */
int tinycvirt_cove_host_placement_check(unsigned long linked_base,
                                        unsigned long ram_base,
                                        struct tinycvirt_cove_diag *diag);
/* Check the running payload: compares the execution address
 * the library stub recorded with the linked address of the
 * stub itself.  Returns TINYCVIRT_OK when they agree. */
int tinycvirt_cove_host_check_placement(unsigned long ram_base,
                                        struct tinycvirt_cove_diag *diag);

/* Set by the library entry stub: the boot registers and the
 * address execution actually began at. */
extern unsigned long tinycvirt_cove_boot_a0;
extern unsigned long tinycvirt_cove_boot_a1;
extern unsigned long tinycvirt_cove_exec_base;

#endif /* riscv64 */
#endif /* TINYCVIRT_COVE_H */
