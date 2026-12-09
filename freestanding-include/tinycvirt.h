/* tinycvirt.h - virtualization layer of the platform library
 * for cpu-only (flat) targets, built on tinycplat.h.
 *
 * The user-facing surface of the hypervisor half of
 * libtinycplat.a: x86_64 VMX (VT-x), aarch64 EL2 with the
 * TrustZone / CCA (SMC / RMI / RSI) call surface, and the
 * riscv64 H extension, with CoVE riding the SBI call surface.
 * A flat program that runs a guest is plain C from top to
 * bottom, under the same interface rules as the rest of the
 * platform library:
 *
 *   - Every virtualization / privileged operation is a named
 *     C function call; every place where the hardware hands
 *     control to the hypervisor (VM-exit, guest trap, SMC
 *     delivery) enters through library assembly glue that
 *     packs the machine state into a C struct and dispatches
 *     to a registered C callback.  The user writes no
 *     assembly, no entry stub and no raw register
 *     save/restore code.
 *
 *   - The operation set is complete: create a VM, create and
 *     configure a vCPU, map and unmap guest memory, read and
 *     write guest registers, inject an interrupt, inject an
 *     exception, pause, resume, reset and terminate a guest -
 *     each is a directly callable named C function.  Actions
 *     are never encoded only in a callback's return value:
 *     inside an exit callback the user may call the injection
 *     and termination functions themselves.
 *
 *   - Exit dispatch is an interception chain - the one event
 *     model the secure-world (SMC), CCA (REC-exit / RMI) and
 *     virtualization surfaces share.  The callback wraps the
 *     backend, it does not just pre-filter: every exit reaches
 *     the user's callback first; the callback decides three
 *     ways: handle it and resume (the exit struct and the
 *     guest registers it leaves behind are the state the
 *     guest resumes with), forward it to the backend default
 *     handler (the library's default exit / device handling,
 *     possibly after editing the exit struct - the struct is
 *     the rewrite channel), or terminate the guest.
 *     Forwarding is itself a callable function
 *     (tinycvirt_<arch>_exit_forward) and it is synchronous:
 *     called from inside the callback, it runs the backend
 *     and leaves the backend's result in the same vCPU /
 *     exit struct, the callback continues after the call (its
 *     post-segment) and may inspect or rewrite that result
 *     before it answers, and the forward's verdict is
 *     advisory to a callback that called it explicitly.
 *     Returning FORWARD instead asks the run loop to forward
 *     once and take the verdict.  A handling that completes
 *     over several guest entries (a yielding bounce) transits
 *     the callback on every entry - the callback is in the
 *     loop for the whole handling, not a one-shot gate.  With
 *     no backend component registered, forwarding lands on
 *     the built-in standard disposition, which is named per
 *     exit reason in the arch sections.
 *
 *   - Two layers, interleavable (the platform library layering
 *     rule): layer 1 is the complete C translation of the
 *     architecture's virtualization operations; layer 2
 *     integrates multi-step flows (build a VM, identity-map a
 *     RAM window, load an image, run it) on top of layer 1
 *     only, with defaults in an options struct.  Both layers
 *     work on the same public vm / vcpu objects; the
 *     convenience layer keeps no shadow state, and a flow may
 *     cross between the layers at any point.
 *
 * The SMC surface on aarch64 is shaped for both of its sides
 * from the start.  The caller side is tinycvirt_a64_smc_call()
 * and the PSCI / RMI / RSI helpers built on it.  The monitor
 * side - an EL3 monitor that receives an SMC from one world,
 * routes it and switches worlds - consumes the same frame
 * type: monitor glue (round 142) packs the incoming state
 * into struct tinycvirt_a64_smc_frame and calls
 * tinycvirt_a64_smc_dispatch(); the registered handler decides
 * through the frame and its return value (resume this world,
 * or switch: the frame has been refilled from the other
 * world's saved struct tinycvirt_a64_world_ctx), and the glue
 * exception-returns with exactly the frame it is handed.
 * Nothing in the frame layout is caller-only.
 *
 * Architecture selection follows tinycplat.h.
 */
#ifndef TINYCVIRT_H
#define TINYCVIRT_H

#include "tinycplat.h"

/* Result codes (negative) shared by the layer. */
#define TINYCVIRT_OK        0
#define TINYCVIRT_E_NODEV   (-1)  /* virtualization not present */
#define TINYCVIRT_E_INVAL   (-2)  /* bad argument / alignment   */
#define TINYCVIRT_E_NOMEM   (-3)  /* page-table pool exhausted    */
#define TINYCVIRT_E_STATE   (-4)  /* object in the wrong state    */

/* Decoded exit reasons, common to the three architectures.
 * The architecture's raw code is always preserved next to it
 * (x86: basic exit reason; aarch64: ESR_EL2; riscv64:
 * scause). */
enum tinycvirt_exit_reason {
    TINYCVIRT_EXIT_UNKNOWN = 0,
    TINYCVIRT_EXIT_INTERRUPT,     /* external interrupt window  */
    TINYCVIRT_EXIT_CPUID,
    TINYCVIRT_EXIT_HLT,
    TINYCVIRT_EXIT_IO,            /* port IO (x86)              */
    TINYCVIRT_EXIT_MMIO,          /* stage-2 / EPT fault on IO  */
    TINYCVIRT_EXIT_HYPERCALL,     /* HVC / VMCALL / guest ecall */
    TINYCVIRT_EXIT_EXCEPTION,     /* guest exception / trap     */
    TINYCVIRT_EXIT_MSR,           /* MSR access (x86)           */
    TINYCVIRT_EXIT_SHUTDOWN,      /* triple fault / hard stop   */
    TINYCVIRT_EXIT_ENTRY_FAIL     /* launch itself failed       */
};

/* The exit callback's three-way decision (the interception
 * chain).  Editing the exit struct / guest registers before
 * answering FORWARD is the "rewrite, then forward" path; the
 * struct is the rewrite channel.  Termination and pausing are
 * also available as functions (below), so a decision never
 * has to be encoded only here. */
enum tinycvirt_exit_decision {
    TINYCVIRT_EXIT_RESUME = 0,    /* handled: resume as edited */
    TINYCVIRT_EXIT_FORWARD = 1,   /* backend default handler   */
    TINYCVIRT_EXIT_TERMINATE = 2  /* stop the guest            */
};

/* Return values of the vcpu_run() loops. */
#define TINYCVIRT_RUN_TERMINATED 0
#define TINYCVIRT_RUN_PAUSED     1
#define TINYCVIRT_RUN_YIELDED    2
/* negative: a TINYCVIRT_E_* code, or TINYCVIRT_EXIT_ENTRY_FAIL
 * reported as TINYCVIRT_E_STATE when a launch failed. */

/* Run budgets: a vcpu_run() call otherwise holds its calling
 * flow for as long as the guest runs, which starves every other
 * flow on the CPU (tinycplat-ev.h).  Every vCPU therefore
 * carries a run budget: the maximum continuous guest execution
 * in a single run() call.  The budget is a time value in
 * milliseconds.  Its default is TINYCVIRT_BUDGET_DEFAULT_MS;
 * it lives on the vCPU (set at vcpu_create), the layer-2 run
 * options carry it as their budget_ms field (0 there means
 * "keep the vCPU's setting"), and
 * tinycvirt_<arch>_vcpu_set_budget() overrides it per vCPU -
 * per flow - at any time (0 disables the budget).  The value
 * is never buried in the run loops.
 *
 * run() measures the slice against the CPU's own free-running
 * timer (aarch64 CNTPCT, riscv64 the CLINT mtime, x86 the TSC)
 * and evaluates the budget at exit points: when the elapsed
 * guest time reaches the budget, the library sets the vCPU's
 * yield flag and run() returns TINYCVIRT_RUN_YIELDED at that
 * exit boundary, clearing the flag.  The caller requeues the
 * vCPU flow and re-enters run() when the scheduler gives it
 * another slice.  The budget is an upper bound for the
 * no-exit extreme, not the normal time slice: voluntary
 * exits, a pause and the caller's own
 * tinycvirt_<arch>_vcpu_yield() (the same flag, set by hand)
 * all return sooner, and a guest that exits often is checked
 * at those exits.
 *
 * The no-exit extreme is still bounded because the
 * architecture's timer interrupt is itself an exit: on
 * aarch64 and riscv64 a physical interrupt is delivered as
 * an exit by construction.  On x86 a physical interrupt does
 * NOT exit unless external-interrupt exiting is on, so the
 * x86 budget relies on tinycvirt_x86_vcpu_yield_arm(): it
 * records the request and the next vcpu_run() programs the
 * pin-based control before the first entry.  The arm calls
 * on the other two architectures exist for symmetry and do
 * nothing. */
#define TINYCVIRT_BUDGET_DEFAULT_MS 20u

/* ------------------------------------------------------------------ */
/* Page-table pool: the one allocator all three stage-2 / EPT         */
/* builders draw from.  The caller supplies the memory; the pool      */
/* is a plain bump allocator over it, fully public.                   */
/* ------------------------------------------------------------------ */

struct tinycvirt_pool {
    unsigned long base;
    unsigned long size;
    unsigned long used;
};

void  tinycvirt_pool_init(struct tinycvirt_pool *p, void *mem,
                          unsigned long size);
void *tinycvirt_pool_alloc(struct tinycvirt_pool *p,
                           unsigned long size, unsigned long align);
unsigned long tinycvirt_pool_used(const struct tinycvirt_pool *p);

#if defined(TINYCPLAT_ARCH_X86_64)
/* ================================================================== */
/* x86_64: VT-x (VMX) and SVM - one face, two backends                 */
/*                                                                     */
/* The operations below are one surface over both vendors'             */
/* hardware.  vm_create selects the backend by CPUID (vendor           */
/* string first, then the vendor's own capability leaves, via           */
/* tinycvirt-plat.h): Intel with VMX runs the VMX backend, AMD         */
/* with SVM, nested paging and ASIDs runs the SVM backend.             */
/* The caller never names a vendor.  A CPU of neither vendor           */
/* fails with TINYCVIRT_E_VENDOR; a CPU of the right vendor            */
/* without the facility fails with TINYCVIRT_E_NODEV; neither          */
/* case degrades to the other vendor's backend.  The selection         */
/* is readable before creation (tinycvirt_x86_backend_probe)           */
/* and on a created VM (tinycvirt_x86_vm_backend).  The VMX-           */
/* specific layer-1 surface (the instruction wrappers, the             */
/* VMCS field enum, the EPT builder) keeps its Intel meaning;          */
/* the SVM backend's corresponding pieces (VMCB, NPT, ASID)            */
/* live in tinycvirt-sev.h, whose substrate this backend shares.       */
/* ================================================================== */

/* VMCS field encodings (Intel SDM, Appendix B).  vmread and
 * vmwrite take any field code; the enum names the architected
 * set this library and its users address. */
enum tinycvirt_x86_vmcs_field {
    TINYCVIRT_X86_F_VPID                = 0x0000,
    TINYCVIRT_X86_F_GUEST_ES_SEL        = 0x0800,
    TINYCVIRT_X86_F_GUEST_CS_SEL        = 0x0802,
    TINYCVIRT_X86_F_GUEST_SS_SEL        = 0x0804,
    TINYCVIRT_X86_F_GUEST_DS_SEL        = 0x0806,
    TINYCVIRT_X86_F_GUEST_FS_SEL        = 0x0808,
    TINYCVIRT_X86_F_GUEST_GS_SEL        = 0x080A,
    TINYCVIRT_X86_F_GUEST_LDTR_SEL      = 0x080C,
    TINYCVIRT_X86_F_GUEST_TR_SEL        = 0x080E,
    TINYCVIRT_X86_F_HOST_ES_SEL         = 0x0C00,
    TINYCVIRT_X86_F_HOST_CS_SEL         = 0x0C02,
    TINYCVIRT_X86_F_HOST_SS_SEL         = 0x0C04,
    TINYCVIRT_X86_F_HOST_DS_SEL         = 0x0C06,
    TINYCVIRT_X86_F_HOST_FS_SEL         = 0x0C08,
    TINYCVIRT_X86_F_HOST_GS_SEL         = 0x0C0A,
    TINYCVIRT_X86_F_HOST_TR_SEL         = 0x0C0C,
    TINYCVIRT_X86_F_EPT_POINTER         = 0x201A,
    TINYCVIRT_X86_F_GUEST_PHYS_ADDR     = 0x2400,
    TINYCVIRT_X86_F_GUEST_EFER          = 0x2806,
    TINYCVIRT_X86_F_HOST_EFER           = 0x2C02,
    TINYCVIRT_X86_F_PIN_CONTROLS        = 0x4000,
    TINYCVIRT_X86_F_CPU_CONTROLS        = 0x4002,
    TINYCVIRT_X86_F_EXCEPTION_BITMAP    = 0x4004,
    TINYCVIRT_X86_F_PF_MASK             = 0x4006,
    TINYCVIRT_X86_F_PF_MATCH            = 0x4008,
    TINYCVIRT_X86_F_CR3_TARGET_COUNT    = 0x400A,
    TINYCVIRT_X86_F_EXIT_CONTROLS       = 0x400C,
    TINYCVIRT_X86_F_EXIT_MSR_STORE_CNT  = 0x400E,
    TINYCVIRT_X86_F_EXIT_MSR_LOAD_CNT   = 0x4010,
    TINYCVIRT_X86_F_ENTRY_CONTROLS      = 0x4012,
    TINYCVIRT_X86_F_ENTRY_MSR_LOAD_CNT  = 0x4014,
    TINYCVIRT_X86_F_ENTRY_INTR_INFO     = 0x4016,
    TINYCVIRT_X86_F_ENTRY_EXC_ERROR     = 0x4018,
    TINYCVIRT_X86_F_ENTRY_INSTR_LEN     = 0x401A,
    TINYCVIRT_X86_F_CPU_CONTROLS2       = 0x401E,
    TINYCVIRT_X86_F_HOST_SYSENTER_CS    = 0x4C00,
    TINYCVIRT_X86_F_EXIT_REASON         = 0x4402,
    TINYCVIRT_X86_F_EXIT_INTR_INFO      = 0x4404,
    TINYCVIRT_X86_F_EXIT_INSTR_LEN      = 0x440C,
    TINYCVIRT_X86_F_GUEST_ES_LIMIT      = 0x4800,
    TINYCVIRT_X86_F_GUEST_CS_LIMIT      = 0x4802,
    TINYCVIRT_X86_F_GUEST_SS_LIMIT      = 0x4804,
    TINYCVIRT_X86_F_GUEST_DS_LIMIT      = 0x4806,
    TINYCVIRT_X86_F_GUEST_FS_LIMIT      = 0x4808,
    TINYCVIRT_X86_F_GUEST_GS_LIMIT      = 0x480A,
    TINYCVIRT_X86_F_GUEST_LDTR_LIMIT    = 0x480C,
    TINYCVIRT_X86_F_GUEST_TR_LIMIT      = 0x480E,
    TINYCVIRT_X86_F_GUEST_GDTR_LIMIT    = 0x4810,
    TINYCVIRT_X86_F_GUEST_IDTR_LIMIT    = 0x4812,
    TINYCVIRT_X86_F_GUEST_ES_AR         = 0x4814,
    TINYCVIRT_X86_F_GUEST_CS_AR         = 0x4816,
    TINYCVIRT_X86_F_GUEST_SS_AR         = 0x4818,
    TINYCVIRT_X86_F_GUEST_DS_AR         = 0x481A,
    TINYCVIRT_X86_F_GUEST_FS_AR         = 0x481C,
    TINYCVIRT_X86_F_GUEST_GS_AR         = 0x481E,
    TINYCVIRT_X86_F_GUEST_LDTR_AR       = 0x4820,
    TINYCVIRT_X86_F_GUEST_TR_AR         = 0x4822,
    TINYCVIRT_X86_F_GUEST_INTR_STATE    = 0x4824,
    TINYCVIRT_X86_F_GUEST_ACTIVITY      = 0x4826,
    TINYCVIRT_X86_F_GUEST_SYSENTER_CS   = 0x482A,
    TINYCVIRT_X86_F_CR0_MASK            = 0x6000,
    TINYCVIRT_X86_F_CR4_MASK            = 0x6002,
    TINYCVIRT_X86_F_CR0_SHADOW          = 0x6004,
    TINYCVIRT_X86_F_CR4_SHADOW          = 0x6006,
    TINYCVIRT_X86_F_GUEST_CR0           = 0x6800,
    TINYCVIRT_X86_F_GUEST_CR3           = 0x6802,
    TINYCVIRT_X86_F_GUEST_CR4           = 0x6804,
    TINYCVIRT_X86_F_GUEST_ES_BASE       = 0x6806,
    TINYCVIRT_X86_F_GUEST_CS_BASE       = 0x6808,
    TINYCVIRT_X86_F_GUEST_SS_BASE       = 0x680A,
    TINYCVIRT_X86_F_GUEST_DS_BASE       = 0x680C,
    TINYCVIRT_X86_F_GUEST_FS_BASE       = 0x680E,
    TINYCVIRT_X86_F_GUEST_GS_BASE       = 0x6810,
    TINYCVIRT_X86_F_GUEST_LDTR_BASE     = 0x6812,
    TINYCVIRT_X86_F_GUEST_TR_BASE       = 0x6814,
    TINYCVIRT_X86_F_GUEST_GDTR_BASE     = 0x6816,
    TINYCVIRT_X86_F_GUEST_IDTR_BASE     = 0x6818,
    TINYCVIRT_X86_F_GUEST_DR7           = 0x681A,
    TINYCVIRT_X86_F_GUEST_RSP           = 0x681C,
    TINYCVIRT_X86_F_GUEST_RIP           = 0x681E,
    TINYCVIRT_X86_F_GUEST_RFLAGS        = 0x6820,
    TINYCVIRT_X86_F_GUEST_SYSENTER_ESP  = 0x6824,
    TINYCVIRT_X86_F_GUEST_SYSENTER_EIP  = 0x6826,
    TINYCVIRT_X86_F_EXIT_QUAL           = 0x6400,
    TINYCVIRT_X86_F_GUEST_LINEAR_ADDR   = 0x640A,
    TINYCVIRT_X86_F_HOST_CR0            = 0x6C00,
    TINYCVIRT_X86_F_HOST_CR3            = 0x6C02,
    TINYCVIRT_X86_F_HOST_CR4            = 0x6C04,
    TINYCVIRT_X86_F_HOST_FS_BASE        = 0x6C06,
    TINYCVIRT_X86_F_HOST_GS_BASE        = 0x6C08,
    TINYCVIRT_X86_F_HOST_TR_BASE        = 0x6C0A,
    TINYCVIRT_X86_F_HOST_GDTR_BASE      = 0x6C0C,
    TINYCVIRT_X86_F_HOST_IDTR_BASE      = 0x6C0E,
    TINYCVIRT_X86_F_HOST_SYSENTER_ESP   = 0x6C10,
    TINYCVIRT_X86_F_HOST_SYSENTER_EIP   = 0x6C12,
    TINYCVIRT_X86_F_HOST_RSP            = 0x6C14,
    TINYCVIRT_X86_F_HOST_RIP            = 0x6C16
};

/* VMX capability report, filled by the probe.  When the CPU
 * has no VMX the probe returns TINYCVIRT_E_NODEV and only
 * supported/revision_id are meaningful (both zero): the probe
 * never touches a VMX MSR the CPU does not have. */
struct tinycvirt_x86_vmx_caps {
    int      supported;
    uint32_t revision_id;         /* IA32_VMX_BASIC [30:0]   */
    uint64_t basic;               /* IA32_VMX_BASIC          */
    uint64_t pinbased_ctls;       /* IA32_VMX_TRUE_PINBASED  */
    uint64_t procbased_ctls;      /* IA32_VMX_TRUE_PROCBASED */
    uint64_t procbased_ctls2;     /* IA32_VMX_PROCBASED_CTLS2*/
    uint64_t exit_ctls;           /* IA32_VMX_TRUE_EXIT      */
    uint64_t entry_ctls;          /* IA32_VMX_TRUE_ENTRY     */
    uint64_t ept_vpid_cap;        /* IA32_VMX_EPT_VPID_CAP   */
    uint64_t cr0_fixed0, cr0_fixed1;
    uint64_t cr4_fixed0, cr4_fixed1;
};

/* Layer 1: detection and pure adjustments (no VMX state). */
int      tinycvirt_x86_vmx_probe(struct tinycvirt_x86_vmx_caps *caps);
uint64_t tinycvirt_x86_adjust_controls(uint64_t requested,
                                       uint64_t cap_msr);
uint64_t tinycvirt_x86_adjust_cr(uint64_t value, uint64_t fixed0,
                                 uint64_t fixed1);

/* Layer 1: the VMX instructions themselves.  The status
 * returns are 0 on success, 1 on VMfailValid (ZF), 2 on
 * VMfailInvalid (CF); the higher faces below fold them into
 * the layer's result codes. */
int      tinycvirt_x86_vmxon(unsigned long vmxon_region_pa);
int      tinycvirt_x86_vmxoff(void);
int      tinycvirt_x86_vmclear(unsigned long vmcs_pa);
int      tinycvirt_x86_vmptrld(unsigned long vmcs_pa);
uint64_t tinycvirt_x86_vmptrst(void);
uint64_t tinycvirt_x86_vmread(unsigned long field, int *status);
int      tinycvirt_x86_vmwrite(unsigned long field, uint64_t value);
int      tinycvirt_x86_invept(unsigned type, unsigned long eptp,
                              unsigned long gpa);
int      tinycvirt_x86_invvpid(unsigned type, unsigned vpid,
                               unsigned long gla);

/* Layer 1: EPT.  A pure table builder - mapping, unmapping
 * and lookup are data operations and are usable before (and
 * without) VMX operation; invalidation is the separate named
 * step a running system performs through invept. */
#define TINYCVIRT_S2_R   0x001
#define TINYCVIRT_S2_W   0x002
#define TINYCVIRT_S2_X   0x004
#define TINYCVIRT_S2_RWX 0x007
#define TINYCVIRT_S2_MT_UC (0u << 3)
#define TINYCVIRT_S2_MT_WB (6u << 3)

struct tinycvirt_s2 {
    uint64_t *root;               /* PML4, 4 KiB aligned      */
    uint64_t  eptp;               /* value for the VMCS field */
    struct tinycvirt_pool pool;
};

int tinycvirt_s2_init(struct tinycvirt_s2 *e,
                           void *pool_mem, unsigned long pool_size);
int tinycvirt_s2_map(struct tinycvirt_s2 *e,
                          unsigned long gpa, unsigned long hpa,
                          unsigned flags);
int tinycvirt_s2_unmap(struct tinycvirt_s2 *e,
                            unsigned long gpa);
int tinycvirt_s2_lookup(struct tinycvirt_s2 *e,
                             unsigned long gpa, unsigned long *hpa,
                             unsigned *flags);
int tinycvirt_s2_invalidate(struct tinycvirt_s2 *e);

/* Guest general-purpose registers, the set the exit glue
 * exchanges.  RIP / RSP / RFLAGS / CR3 live in the VMCS and
 * are reached through the named accessors below.  Field order
 * is the glue's store order. */
struct tinycvirt_regs {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rbx, rdx, rcx, rax;
};

struct tinycvirt_exit {
    uint32_t basic;               /* raw exit code: the VMX
                                   * basic reason, or the SVM
                                   * exit code                */
    enum tinycvirt_exit_reason reason;
    uint64_t qualification;
    uint64_t guest_phys;          /* EPT fault GPA, when any  */
    uint64_t guest_linear;
    uint32_t intr_info;           /* VM-exit interruption info */
    uint32_t instr_len;
    unsigned io_port;             /* decoded for IO exits     */
    unsigned io_size;
    int      io_is_in;
    int      io_is_string;
    unsigned forwarded;           /* chain: backend ran once  */
};

/* The backend a VM runs on, selected by CPUID at creation.
 * NONE is a VM object no backend has claimed. */
enum tinycvirt_x86_backend {
    TINYCVIRT_X86_BACKEND_NONE = 0,
    TINYCVIRT_X86_BACKEND_VMX  = 1,   /* Intel VT-x */
    TINYCVIRT_X86_BACKEND_SVM  = 2    /* AMD SVM  */
};

/* The selection vm_create will make on this CPU, as data:
 * an enum tinycvirt_x86_backend value, or a negative code -
 * TINYCVIRT_E_VENDOR (neither vendor) or TINYCVIRT_E_NODEV
 * (the vendor's facility absent). */
int tinycvirt_x86_backend_probe(void);

struct tinycvirt_vm {
    struct tinycvirt_x86_vmx_caps caps;
    struct tinycvirt_s2 ept;
    unsigned long vmxon_region;   /* caller-owned 4 KiB page  */
    int vmx_on;
    int created;
    int backend;                  /* enum tinycvirt_x86_backend */
    /* SVM backend state (backend == SVM; the VMX fields
     * above are then unused).  The NPT builder's object is
     * assembled from svm_npt_root / svm_pool on each use -
     * its layout is tinycvirt-sev.h's struct
     * tinycvirt_amd_npt. */
    uint32_t svm_asid;
    uint32_t svm_caps_features;   /* Fn8000_000A EDX          */
    uint64_t svm_npt_root;
    struct tinycvirt_pool svm_pool;
    unsigned long svm_map_gen;    /* bumped by map / unmap    */
    /* IO bitmaps and MSR bitmap, owned by the VM: with the
     * controls vcpu_create installs, every guest port access
     * exits and no guest MSR access is bitmap-filtered. */
    uint8_t io_bitmap_a[4096] __attribute__((aligned(4096)));
    uint8_t io_bitmap_b[4096] __attribute__((aligned(4096)));
    uint8_t msr_bitmap[4096]  __attribute__((aligned(4096)));
    /* The host descriptor tables vm_create installs, so the
     * VMCS host state names tables this library owns: a
     * 64-bit code and data descriptor and one TSS. */
    uint64_t gdt[5];
    uint8_t  tss[104] __attribute__((aligned(16)));
    unsigned long saved_cr0;      /* restored by vm_destroy */
    unsigned long saved_cr4;
    /* SVM backend state, continued (see the note at the
     * backend field): the IO permission map (every port
     * exits, as on the VMX side) and the MSR permission map
     * (no MSR filtered, as on the VMX side). */
    uint8_t svm_iopm[12288]  __attribute__((aligned(4096)));
    uint8_t svm_msrpm[8192]  __attribute__((aligned(4096)));
};

struct tinycvirt_vcpu {
    struct tinycvirt_regs regs;      /* glue-visible: first */
    unsigned long host_rsp;              /* glue: saved host sp */
    unsigned long launched;              /* glue: vmlaunch done */
    struct tinycvirt_vm *vm;
    unsigned long vmcs_pa;
    void *vmcs;                          /* caller-owned page   */
    struct tinycvirt_exit exit;
    unsigned long entry_point;           /* reset state         */
    unsigned long entry_stack;
    unsigned long exits;
    int created;
    int terminate;                       /* set by _terminate() */
    int pause;                           /* set by _pause()     */
    int yield;                           /* set by _yield()     */
    int yield_armed;                     /* _yield_arm() seen   */
    int yield_pin_done;                  /* pin ctl programmed  */
    unsigned budget_ms;                  /* _set_budget(); 0=off */
    uint64_t budget_base;                /* TSC at run() entry  */
    uint64_t tsc_hz;                     /* cached TSC rate     */
    int inject_pending;                  /* entry-info staged   */
    int inject_has_error;                /* exception has code  */
    uint32_t inject_info;
    uint32_t inject_error;
    unsigned long exit_stack[32];        /* VM-exit landing pad */
    unsigned long svm_seen_gen;          /* SVM: map gen entered */
};

typedef enum tinycvirt_exit_decision (*tinycvirt_exit_handler)(
    struct tinycvirt_vcpu *vcpu, void *ctx);

/* VM / vCPU lifecycle (layer 1 operations, named one by one).
 * vm_create probes the CPU and enters the selected backend's
 * operation on the caller-owned page (the VMXON region on
 * the VMX backend, the host save area on the SVM backend);
 * the pool memory backs the backend's second-level tables
 * (EPT or NPT).  vm_destroy leaves that operation.  The
 * page-table flags of vm_map are the EPT spelling; on the
 * SVM backend the RWX bits carry over and the memory-type
 * bits have no NPT counterpart and are dropped. */
int  tinycvirt_vm_create(struct tinycvirt_vm *vm,
                             void *vmxon_region,
                             void *ept_pool,
                             unsigned long ept_pool_size);
/* The backend a created VM runs on (enum
 * tinycvirt_x86_backend); NONE for an uncreated VM. */
int  tinycvirt_x86_vm_backend(const struct tinycvirt_vm *vm);
void tinycvirt_vm_destroy(struct tinycvirt_vm *vm);
int  tinycvirt_vm_map(struct tinycvirt_vm *vm,
                          unsigned long gpa, unsigned long hpa,
                          unsigned flags);
int  tinycvirt_vm_unmap(struct tinycvirt_vm *vm,
                            unsigned long gpa);
int  tinycvirt_vcpu_create(struct tinycvirt_vm *vm,
                               struct tinycvirt_vcpu *vcpu,
                               void *vmcs_page,
                               unsigned long guest_cr3);
void tinycvirt_vcpu_destroy(struct tinycvirt_vcpu *vcpu);
void tinycvirt_vcpu_reset(struct tinycvirt_vcpu *vcpu,
                              unsigned long entry,
                              unsigned long stack_top);
int  tinycvirt_vcpu_run(struct tinycvirt_vcpu *vcpu,
                            tinycvirt_exit_handler fn,
                            void *ctx);
/* Cooperative yield + run budget (round 163), as on the
 * other architectures: _yield() asks the run loop to return
 * TINYCVIRT_RUN_YIELDED at the next exit point, _yield_arm()
 * enables the interrupt-window machinery the yield needs,
 * and _set_budget() bounds one run() call in wall time. */
void tinycvirt_x86_vcpu_yield(struct tinycvirt_vcpu *vcpu);
void tinycvirt_x86_vcpu_yield_arm(struct tinycvirt_vcpu *vcpu);
void tinycvirt_x86_vcpu_set_budget(struct tinycvirt_vcpu *vcpu,
                                   unsigned budget_ms);

void tinycvirt_vcpu_terminate(struct tinycvirt_vcpu *vcpu);
void tinycvirt_vcpu_pause(struct tinycvirt_vcpu *vcpu);

/* The interception chain's backend leg, callable from inside
 * the exit callback (and used by the run loop itself when a
 * callback answers FORWARD): the exit - as edited in the
 * vcpu's exit struct and registers - goes to the registered
 * backend handler; with no backend, or when the backend also
 * answers FORWARD, the library's built-in standard disposition
 * for the reason applies.  The call is synchronous and the
 * backend's result is left in the same vCPU / exit struct:
 * the caller continues after it and may inspect or rewrite
 * the result before answering.  Returns 0 when the guest
 * resumes, nonzero when the disposition stops it; the
 * verdict binds only the run loop's own FORWARD path - a
 * callback that called forward explicitly may still answer
 * RESUME.  Runs at most once per exit (the exit struct's
 * forwarded flag). */
int  tinycvirt_exit_forward(struct tinycvirt_vcpu *vcpu);
void tinycvirt_exit_backend_register(
    tinycvirt_exit_handler fn, void *ctx);

/* Guest register access by id.  GPR ids read/write the regs
 * struct (valid at exit boundaries); RIP/RSP/RFLAGS/CR3 go
 * through the VMCS of the loaded vCPU. */
enum tinycvirt_reg {
    TINYCVIRT_REG_RAX = 0, TINYCVIRT_REG_RCX,
    TINYCVIRT_REG_RDX, TINYCVIRT_REG_RBX,
    TINYCVIRT_REG_RBP, TINYCVIRT_REG_RSI,
    TINYCVIRT_REG_RDI, TINYCVIRT_REG_R8,
    TINYCVIRT_REG_R9,  TINYCVIRT_REG_R10,
    TINYCVIRT_REG_R11, TINYCVIRT_REG_R12,
    TINYCVIRT_REG_R13, TINYCVIRT_REG_R14,
    TINYCVIRT_REG_R15,
    TINYCVIRT_REG_RIP, TINYCVIRT_REG_RSP,
    TINYCVIRT_REG_RFLAGS, TINYCVIRT_REG_CR3
};
uint64_t tinycvirt_vcpu_get_reg(struct tinycvirt_vcpu *vcpu,
                                    int reg);
void     tinycvirt_vcpu_set_reg(struct tinycvirt_vcpu *vcpu,
                                    int reg, uint64_t value);
void     tinycvirt_x86_vcpu_advance_rip(struct tinycvirt_vcpu *vcpu);

/* Injection: staged into the VM-entry fields, applied on the
 * next entry; callable from inside the exit callback. */
void tinycvirt_vcpu_inject_irq(struct tinycvirt_vcpu *vcpu,
                                   unsigned vector);
void tinycvirt_vcpu_inject_exception(
    struct tinycvirt_vcpu *vcpu, unsigned vector,
    int has_error_code, uint32_t error_code);

/* Layer 2: one-call guest run.  Creates the VM on opts->vm
 * (unless it already exists - a layer-1 preset wins),
 * identity-maps [guest_base, guest_base + ram_size), copies
 * the image in, resets the vCPU onto opts->vcpu and runs it
 * under the caller's exit handler. */
struct tinycvirt_run_options {
    struct tinycvirt_vm   *vm;
    struct tinycvirt_vcpu *vcpu;
    void *vmxon_region;           /* SVM backend: host save page */
    void *vmcs_page;
    void *ept_pool;
    unsigned long ept_pool_size;
    unsigned long guest_base;     /* GPA of the RAM window   */
    unsigned long ram_size;
    const void *image;            /* host bytes to copy in   */
    unsigned long image_size;
    unsigned long entry;          /* GPA; 0 = guest_base     */
    unsigned long stack_top;      /* GPA; 0 = window top     */
    unsigned long guest_cr3;      /* 0 = the host's own CR3  */
    unsigned budget_ms;           /* 0 = keep the vCPU's      */
    tinycvirt_exit_handler on_exit;
    void *ctx;
};
int tinycvirt_guest_run(const struct tinycvirt_run_options *opts,
                            unsigned long *exits_out);

#endif /* x86_64 */

#if defined(TINYCPLAT_ARCH_AARCH64)
/* ================================================================== */
/* aarch64: EL2 hypervisor, TrustZone / CCA call surface               */
/* ================================================================== */

/* Layer 1: EL2 system registers, named (one function per
 * register, read and write). */
uint64_t tinycvirt_a64_hcr_el2_read(void);
void     tinycvirt_a64_hcr_el2_write(uint64_t v);
uint64_t tinycvirt_a64_vtcr_el2_read(void);
void     tinycvirt_a64_vtcr_el2_write(uint64_t v);
uint64_t tinycvirt_a64_vttbr_el2_read(void);
void     tinycvirt_a64_vttbr_el2_write(uint64_t v);
uint64_t tinycvirt_a64_elr_el2_read(void);
void     tinycvirt_a64_elr_el2_write(uint64_t v);
uint64_t tinycvirt_a64_spsr_el2_read(void);
void     tinycvirt_a64_spsr_el2_write(uint64_t v);
uint64_t tinycvirt_a64_esr_el2_read(void);
uint64_t tinycvirt_a64_far_el2_read(void);
uint64_t tinycvirt_a64_hpfar_el2_read(void);
uint64_t tinycvirt_a64_vbar_el2_read(void);
void     tinycvirt_a64_vbar_el2_write(uint64_t v);
/* The timer file the hypervisor schedules against: the EL1
 * physical-timer access grant, the guest's virtual timer as
 * EL2 observes it, and the hypervisor's own physical timer. */
uint64_t tinycvirt_a64_cnthctl_el2_read(void);
void     tinycvirt_a64_cnthctl_el2_write(uint64_t v);
uint64_t tinycvirt_a64_cntvoff_el2_read(void);
uint64_t tinycvirt_a64_cntv_ctl_el0_read(void);
uint64_t tinycvirt_a64_cntv_cval_el0_read(void);
uint64_t tinycvirt_a64_cntvct_el0_read(void);
uint64_t tinycvirt_a64_cnthp_ctl_el2_read(void);
void     tinycvirt_a64_cnthp_ctl_el2_write(uint64_t v);
uint64_t tinycvirt_a64_cnthp_cval_el2_read(void);
void     tinycvirt_a64_cnthp_cval_el2_write(uint64_t v);
void     tinycvirt_a64_cnthp_tval_el2_write(uint64_t v);
void     tinycvirt_a64_sp_el1_write(uint64_t v);
/* EL1 registers of the guest, staged by the hypervisor for
 * exception injection. */
void     tinycvirt_a64_elr_el1_write(uint64_t v);
void     tinycvirt_a64_spsr_el1_write(uint64_t v);
void     tinycvirt_a64_esr_el1_write(uint64_t v);
void     tinycvirt_a64_far_el1_write(uint64_t v);
/* The EL1 configuration state a vCPU reset restores: the
 * translation regime, the vector base, the trap controls
 * and the EL1 timers.  The entry glue carries none of
 * these in the vCPU object; they live in the hardware and
 * are read and written around a reset. */
uint64_t tinycvirt_a64_sctlr_el1_read(void);
void     tinycvirt_a64_sctlr_el1_write(uint64_t v);
uint64_t tinycvirt_a64_tcr_el1_read(void);
void     tinycvirt_a64_tcr_el1_write(uint64_t v);
uint64_t tinycvirt_a64_ttbr0_el1_read(void);
void     tinycvirt_a64_ttbr0_el1_write(uint64_t v);
uint64_t tinycvirt_a64_ttbr1_el1_read(void);
void     tinycvirt_a64_ttbr1_el1_write(uint64_t v);
uint64_t tinycvirt_a64_mair_el1_read(void);
void     tinycvirt_a64_mair_el1_write(uint64_t v);
uint64_t tinycvirt_a64_vbar_el1_read(void);
void     tinycvirt_a64_vbar_el1_write(uint64_t v);
uint64_t tinycvirt_a64_cpacr_el1_read(void);
void     tinycvirt_a64_cpacr_el1_write(uint64_t v);
uint64_t tinycvirt_a64_contextidr_el1_read(void);
void     tinycvirt_a64_contextidr_el1_write(uint64_t v);
uint64_t tinycvirt_a64_tpidr_el1_read(void);
void     tinycvirt_a64_tpidr_el1_write(uint64_t v);
uint64_t tinycvirt_a64_sp_el0_read(void);
void     tinycvirt_a64_sp_el0_write(uint64_t v);
uint64_t tinycvirt_a64_mdscr_el1_read(void);
void     tinycvirt_a64_mdscr_el1_write(uint64_t v);
void     tinycvirt_a64_cntv_ctl_el0_write(uint64_t v);
uint64_t tinycvirt_a64_cntp_ctl_el0_read(void);
void     tinycvirt_a64_cntp_ctl_el0_write(uint64_t v);
/* GIC hypervisor interface (GICH): memory-mapped registers
 * at vm.gich_base + offset, accessed with the platform MMIO
 * helpers (tinycplat_mmio_read32 / write32).  This is the
 * GICv2 hypervisor interface; the system-register form
 * (ICH_*) belongs to GICv3 and does not exist on a GICv2. */
#define TINYCVIRT_A64_GICH_HCR    0x000
#define TINYCVIRT_A64_GICH_VTR    0x004
#define TINYCVIRT_A64_GICH_VMCR   0x008
#define TINYCVIRT_A64_GICH_MISR   0x010
#define TINYCVIRT_A64_GICH_EISR0  0x020
#define TINYCVIRT_A64_GICH_ELRSR0 0x030
#define TINYCVIRT_A64_GICH_APR    0x0F0
#define TINYCVIRT_A64_GICH_AP0R0  0x040
#define TINYCVIRT_A64_GICH_AP1R0  0x050
#define TINYCVIRT_A64_GICH_LR0    0x100
/* stage-2 TLB maintenance */
void     tinycvirt_a64_tlbi_stage2_all(void);
void     tinycvirt_a64_tlbi_stage2_ipa(unsigned long ipa);
/* EL2 vector table (the guest-exit glue), installed once. */
void     tinycvirt_vectors_install(void);

/* Layer 1: stage-2 translation (VTTBR/VTCR programmed by
 * vm_create from this structure).  Mapping is a pure data
 * operation; vm_create arms the tables. */
#define TINYCVIRT_S2_R      0x1
#define TINYCVIRT_S2_W      0x2
#define TINYCVIRT_S2_X      0x4
#define TINYCVIRT_S2_RW     0x3
#define TINYCVIRT_S2_RWX    0x7
#define TINYCVIRT_S2_DEVICE 0x8  /* nGnRnE instead of WB   */

struct tinycvirt_s2 {
    uint64_t *root;               /* level-1 table            */
    uint64_t  vttbr;              /* root | VMID              */
    struct tinycvirt_pool pool;
};

int tinycvirt_s2_init(struct tinycvirt_s2 *s, void *pool_mem,
                          unsigned long pool_size, unsigned vmid);
int tinycvirt_s2_map(struct tinycvirt_s2 *s,
                         unsigned long ipa, unsigned long pa,
                         unsigned flags);
int tinycvirt_s2_unmap(struct tinycvirt_s2 *s,
                           unsigned long ipa);
int tinycvirt_s2_lookup(struct tinycvirt_s2 *s,
                            unsigned long ipa, unsigned long *pa,
                            unsigned *flags);

/* Guest registers exchanged with the exit glue.  Field order
 * after x[] is the glue's: sp is SP_EL1, pc is ELR_EL2, spsr
 * is SPSR_EL2. */
struct tinycvirt_regs {
    uint64_t x[31];
    uint64_t sp;
    uint64_t pc;
    uint64_t spsr;
};

struct tinycvirt_exit {
    uint64_t kind_raw;            /* glue: vector kind code   */
    uint64_t esr;
    uint64_t far;
    uint64_t hpfar;
    enum tinycvirt_exit_reason reason;
    unsigned ec;                  /* ESR_EL2 exception class  */
    unsigned imm;                 /* HVC immediate, when any  */
    unsigned forwarded;           /* chain: backend ran once  */
};

struct tinycvirt_vm {
    struct tinycvirt_s2 s2;
    unsigned vmid;
    unsigned long gich_base;    /* hypervisor GIC interface   */
    int created;
};

struct tinycvirt_vcpu {
    struct tinycvirt_regs regs;      /* glue-visible: first */
    unsigned long host_sp;               /* glue: saved host sp */
    struct tinycvirt_exit exit;      /* glue: raw fields    */
    struct tinycvirt_vm *vm;
    unsigned long entry_point;
    unsigned long entry_stack;
    unsigned long exits;
    int created;
    int terminate;
    int pause;
    int yield;                           /* set by _yield()     */
    unsigned budget_ms;                  /* _set_budget(); 0=off */
    uint64_t budget_base;                /* CNTPCT at run entry */
    /* staged exception injection for the next entry */
    int inject_exc_pending;
    uint64_t inject_esr;
    uint64_t inject_far;
    unsigned long inject_continuation;
};

typedef enum tinycvirt_exit_decision (*tinycvirt_exit_handler)(
    struct tinycvirt_vcpu *vcpu, void *ctx);

int  tinycvirt_supported(void);   /* CurrentEL reads EL2  */
int  tinycvirt_vm_create(struct tinycvirt_vm *vm,
                             void *s2_pool,
                             unsigned long s2_pool_size,
                             unsigned vmid);
void tinycvirt_vm_destroy(struct tinycvirt_vm *vm);
int  tinycvirt_vm_map(struct tinycvirt_vm *vm,
                          unsigned long ipa, unsigned long pa,
                          unsigned flags);
int  tinycvirt_vm_unmap(struct tinycvirt_vm *vm,
                            unsigned long ipa);
int  tinycvirt_vcpu_create(struct tinycvirt_vm *vm,
                               struct tinycvirt_vcpu *vcpu);
void tinycvirt_vcpu_destroy(struct tinycvirt_vcpu *vcpu);
void tinycvirt_vcpu_reset(struct tinycvirt_vcpu *vcpu,
                              unsigned long entry,
                              unsigned long stack_top);
int  tinycvirt_vcpu_run(struct tinycvirt_vcpu *vcpu,
                            tinycvirt_exit_handler fn,
                            void *ctx);
void tinycvirt_vcpu_terminate(struct tinycvirt_vcpu *vcpu);
void tinycvirt_vcpu_pause(struct tinycvirt_vcpu *vcpu);
void tinycvirt_a64_vcpu_yield(struct tinycvirt_vcpu *vcpu);
void tinycvirt_a64_vcpu_yield_arm(struct tinycvirt_vcpu *vcpu);
void tinycvirt_a64_vcpu_set_budget(struct tinycvirt_vcpu *vcpu,
                                   unsigned budget_ms);

/* The interception chain's backend leg (same contract as the
 * other architectures): callable from inside the trap
 * callback, or by the run loop on a FORWARD answer; the
 * registered backend gets the exit as edited, otherwise the
 * built-in standard disposition applies.  Returns 0 when the
 * guest resumes, nonzero when it stops. */
int  tinycvirt_exit_forward(struct tinycvirt_vcpu *vcpu);
void tinycvirt_exit_backend_register(
    tinycvirt_exit_handler fn, void *ctx);

enum tinycvirt_reg {
    TINYCVIRT_REG_X0 = 0,  /* 0..30 = x0..x30 */
    TINYCVIRT_REG_SP = 31, TINYCVIRT_REG_PC = 32,
    TINYCVIRT_REG_SPSR = 33
};
uint64_t tinycvirt_vcpu_get_reg(struct tinycvirt_vcpu *vcpu,
                                    int reg);
void     tinycvirt_vcpu_set_reg(struct tinycvirt_vcpu *vcpu,
                                    int reg, uint64_t value);

/* Injection, callable from inside the exit callback too.
 * The interrupt goes through a GIC list register (the intid
 * is delivered to the guest's virtual CPU interface); the
 * pending-bit form needs no list register.  The exception is
 * staged: the next entry lands on the guest's own synchronous
 * vector with the given syndrome and fault address, resuming
 * at the continuation address afterwards.
 * The pending-bit form below is aarch64-only, and named so on
 * purpose: the pending state it drives is the GIC list-
 * register pending model, which only this architecture has.
 * The x86 and riscv64 sections have no counterpart
 * declaration - on x86 the pending state is carried in the
 * VM-entry fields tinycvirt_vcpu_inject_irq() stages, and on
 * riscv64 in the hvip bits it sets. */
int  tinycvirt_vcpu_inject_irq(struct tinycvirt_vcpu *vcpu,
                                   unsigned intid, unsigned priority);
void tinycvirt_a64_vcpu_inject_irq_pending(
    struct tinycvirt_vcpu *vcpu, int on);
void tinycvirt_vcpu_inject_exception(
    struct tinycvirt_vcpu *vcpu, unsigned ec, uint64_t iss,
    uint64_t far, unsigned long continuation);

/* Layer 2: one-call guest run (same shape as the other
 * architectures: existing VM honoured, identity map, image
 * copied in, vCPU reset and run). */
struct tinycvirt_run_options {
    struct tinycvirt_vm   *vm;
    struct tinycvirt_vcpu *vcpu;
    void *s2_pool;
    unsigned long s2_pool_size;
    unsigned vmid;                /* 0 = default 1            */
    unsigned long guest_base;     /* IPA of the RAM window    */
    unsigned long ram_size;
    const void *image;
    unsigned long image_size;
    unsigned long entry;          /* IPA; 0 = guest_base      */
    unsigned long stack_top;      /* IPA; 0 = window top      */
    unsigned budget_ms;           /* 0 = keep the vCPU's      */
    tinycvirt_exit_handler on_exit;
    void *ctx;
};
int tinycvirt_guest_run(const struct tinycvirt_run_options *opts,
                            unsigned long *exits_out);

/* ------------------------------------------------------------------ */
/* SMC: caller side, monitor side, and the CCA surface                 */
/* ------------------------------------------------------------------ */

/* Caller side: the SMC / HVC instructions as a function call.
 * x[0] is the function id, x[1..7] arguments; the full
 * register set is returned in place. */
struct tinycvirt_a64_smc_args {
    uint64_t x[8];
};
void tinycvirt_a64_smc_call(struct tinycvirt_a64_smc_args *a);
void tinycvirt_a64_hvc_call(struct tinycvirt_a64_smc_args *a);

/* Monitor side: the complete context an SMC arrives with,
 * packed by monitor glue (round 142) and handed to
 * tinycvirt_a64_smc_dispatch().  The same struct is the unit
 * of a world switch: a saved world is one of these, and
 * switching worlds is refilling the outgoing frame from the
 * other world's saved struct.  world says which world the
 * call came from, as the monitor's glue read it (SCR_EL3.NS). */
#define TINYCVIRT_A64_WORLD_SECURE    0
#define TINYCVIRT_A64_WORLD_NONSECURE 1

struct tinycvirt_a64_smc_frame {
    uint64_t x[31];
    uint64_t sp;                  /* calling context's stack  */
    uint64_t elr;                 /* return address           */
    uint64_t spsr;
    uint64_t esr;                 /* syndrome at the monitor  */
    int      world;               /* TINYCVIRT_A64_WORLD_*    */
};

enum tinycvirt_a64_smc_action {
    TINYCVIRT_A64_SMC_RESUME = 0, /* eret back, frame as edited */
    TINYCVIRT_A64_SMC_SWITCH = 1  /* frame now holds the other
                                   * world's context: the glue
                                   * flips the world and erets */
};

typedef enum tinycvirt_a64_smc_action (*tinycvirt_a64_smc_handler)(
    struct tinycvirt_a64_smc_frame *frame, void *ctx);

void tinycvirt_a64_smc_handler_register(tinycvirt_a64_smc_handler fn,
                                        void *ctx);
/* The C dispatch core the monitor glue calls.  With no
 * handler registered it answers SMC_UNK in x[0] and resumes. */
enum tinycvirt_a64_smc_action tinycvirt_a64_smc_dispatch(
    struct tinycvirt_a64_smc_frame *frame);

/* A saved world: one frame plus its validity.  World switches
 * in a handler are expressed with these two functions and a
 * SMC_SWITCH return. */
struct tinycvirt_a64_world_ctx {
    struct tinycvirt_a64_smc_frame frame;
    int valid;
};
void tinycvirt_a64_world_save(struct tinycvirt_a64_world_ctx *w,
                              const struct tinycvirt_a64_smc_frame *f);
void tinycvirt_a64_world_restore(const struct tinycvirt_a64_world_ctx *w,
                                 struct tinycvirt_a64_smc_frame *f);

/* Function-id decoding (pure): an SMCCC function id in x[0]. */
#define TINYCVIRT_A64_SMC_UNK 0xFFFFFFFFull
uint32_t tinycvirt_a64_smc_fid(const struct tinycvirt_a64_smc_frame *f);
int      tinycvirt_a64_smc_fid_is_64(uint32_t fid);
unsigned tinycvirt_a64_smc_fid_owner(uint32_t fid);  /* OEN  */
unsigned tinycvirt_a64_smc_fid_number(uint32_t fid);

/* Monitor-side layer-1 primitives the round-142 monitor is
 * built from: the EL3 register file, named. */
uint64_t tinycvirt_a64_scr_el3_read(void);
void     tinycvirt_a64_scr_el3_write(uint64_t v);
uint64_t tinycvirt_a64_vbar_el3_read(void);
void     tinycvirt_a64_vbar_el3_write(uint64_t v);
uint64_t tinycvirt_a64_elr_el3_read(void);
uint64_t tinycvirt_a64_spsr_el3_read(void);
uint64_t tinycvirt_a64_esr_el3_read(void);

/* PSCI (SMCCC): the named calls a normal-world client makes. */
#define TINYCVIRT_A64_PSCI_VERSION   0x84000000u
#define TINYCVIRT_A64_PSCI_CPU_OFF   0x84000002u
#define TINYCVIRT_A64_PSCI_CPU_ON    0xC4000003u
#define TINYCVIRT_A64_PSCI_SYSTEM_OFF 0x84000008u
#define TINYCVIRT_A64_PSCI_SYSTEM_RESET 0x84000009u
uint64_t tinycvirt_a64_psci_version(void);

/* CCA: the RMI (normal-world EL2 -> RMM, over SMC) and RSI
 * (realm -> RMM, over HVC) function ids, principal set, and
 * the named version calls.  This is the interface surface
 * only: the RMM itself is a third-party image the EL3 side
 * loads (round 142), not something this library implements. */
#define TINYCVIRT_A64_RMI_VERSION            0xC4000150u
#define TINYCVIRT_A64_RMI_GRANULE_DELEGATE   0xC4000151u
#define TINYCVIRT_A64_RMI_GRANULE_UNDELEGATE 0xC4000152u
#define TINYCVIRT_A64_RMI_DATA_CREATE        0xC4000153u
#define TINYCVIRT_A64_RMI_DATA_CREATE_UNKNOWN 0xC4000154u
#define TINYCVIRT_A64_RMI_DATA_DESTROY       0xC4000155u
#define TINYCVIRT_A64_RMI_REALM_ACTIVATE     0xC4000157u
#define TINYCVIRT_A64_RMI_REALM_CREATE       0xC4000158u
#define TINYCVIRT_A64_RMI_REALM_DESTROY      0xC4000159u
#define TINYCVIRT_A64_RMI_REC_CREATE         0xC400015Au
#define TINYCVIRT_A64_RMI_REC_ENTER          0xC400015Bu
#define TINYCVIRT_A64_RMI_RTT_CREATE         0xC400015Cu
#define TINYCVIRT_A64_RSI_VERSION            0xC4000190u
#define TINYCVIRT_A64_RSI_FEATURES           0xC4000191u
#define TINYCVIRT_A64_RSI_MEASUREMENT_READ   0xC4000192u
#define TINYCVIRT_A64_RSI_MEASUREMENT_EXTEND 0xC4000193u
#define TINYCVIRT_A64_RSI_ATTESTATION_TOKEN_INIT 0xC4000194u
#define TINYCVIRT_A64_RSI_ATTESTATION_TOKEN_CONTINUE 0xC4000195u
#define TINYCVIRT_A64_RSI_REALM_CONFIG       0xC4000196u
#define TINYCVIRT_A64_RSI_IPA_STATE_GET      0xC4000197u
#define TINYCVIRT_A64_RSI_IPA_STATE_SET      0xC4000198u
#define TINYCVIRT_A64_RSI_HOST_CALL          0xC4000199u
uint64_t tinycvirt_a64_rmi_version(void);  /* SMC_UNK: no RMM */
uint64_t tinycvirt_a64_rsi_version(void);  /* realm context   */

#endif /* aarch64 */

#if defined(TINYCPLAT_ARCH_RISCV64)
/* ================================================================== */
/* riscv64: H extension (HS-mode hypervisor)                           */
/* ================================================================== */

/* Layer 1: the S/HS/VS CSR file, named.  A CSR instruction
 * takes an immediate number, so one function per CSR is the
 * complete translation (the convention of tinycplat.h).  The
 * s* names access the supervisor file of the mode the caller
 * runs in: from HS they are the hypervisor's own, from VS the
 * guest's (hardware redirects them to the vs* registers). */
uint64_t tinycvirt_rv_sstatus_read(void);
void     tinycvirt_rv_sstatus_write(uint64_t v);
uint64_t tinycvirt_rv_sie_read(void);
void     tinycvirt_rv_sie_write(uint64_t v);
uint64_t tinycvirt_rv_stvec_read(void);
void     tinycvirt_rv_stvec_write(uint64_t v);
uint64_t tinycvirt_rv_sepc_read(void);
void     tinycvirt_rv_sepc_write(uint64_t v);
uint64_t tinycvirt_rv_scause_read(void);
uint64_t tinycvirt_rv_sip_read(void);
void     tinycvirt_rv_satp_write(uint64_t v);
/* HS-only file (the hypervisor's own registers). */
uint64_t tinycvirt_rv_hstatus_read(void);
void     tinycvirt_rv_hstatus_write(uint64_t v);
uint64_t tinycvirt_rv_hedeleg_read(void);
void     tinycvirt_rv_hedeleg_write(uint64_t v);
uint64_t tinycvirt_rv_hie_read(void);
void     tinycvirt_rv_hie_write(uint64_t v);
uint64_t tinycvirt_rv_hideleg_read(void);
void     tinycvirt_rv_hideleg_write(uint64_t v);
uint64_t tinycvirt_rv_hvip_read(void);
void     tinycvirt_rv_hvip_write(uint64_t v);
uint64_t tinycvirt_rv_hip_read(void);
uint64_t tinycvirt_rv_hgatp_read(void);
void     tinycvirt_rv_hgatp_write(uint64_t v);
uint64_t tinycvirt_rv_htval_read(void);
uint64_t tinycvirt_rv_hcounteren_read(void);
void     tinycvirt_rv_hcounteren_write(uint64_t v);
uint64_t tinycvirt_rv_henvcfg_read(void);
void     tinycvirt_rv_henvcfg_write(uint64_t v);
/* The Sstc timer-compare file: stimecmp is the caller's own
 * (HS from HS, the guest's virtual one is vstimecmp).  Both
 * exist only when the platform implements Sstc; henvcfg.STCE
 * is the hypervisor's enable for the guest's register. */
void     tinycvirt_rv_stimecmp_write(uint64_t v);
uint64_t tinycvirt_rv_vstimecmp_read(void);
void     tinycvirt_rv_vstimecmp_write(uint64_t v);
/* The guest's (VS) register file, reached from HS. */
uint64_t tinycvirt_rv_vsstatus_read(void);
void     tinycvirt_rv_vsstatus_write(uint64_t v);
uint64_t tinycvirt_rv_vstvec_read(void);
void     tinycvirt_rv_vstvec_write(uint64_t v);
uint64_t tinycvirt_rv_vsepc_read(void);
void     tinycvirt_rv_vsepc_write(uint64_t v);
uint64_t tinycvirt_rv_vscause_read(void);
void     tinycvirt_rv_vscause_write(uint64_t v);
uint64_t tinycvirt_rv_vstval_read(void);
void     tinycvirt_rv_vstval_write(uint64_t v);
uint64_t tinycvirt_rv_vsip_read(void);
uint64_t tinycvirt_rv_vsatp_read(void);
void     tinycvirt_rv_vsatp_write(uint64_t v);
/* Translation fences for the guest stage. */
void     tinycvirt_rv_hfence_gvma(void);
void     tinycvirt_rv_hfence_gvma_gpa(unsigned long gpa);
/* HS vector (trap) glue install: stvec to the library glue. */
void     tinycvirt_vectors_install(void);
/* The ecall instruction as a function call: a0..a7 in/out.
 * From VS this is the guest's hypercall channel; from HS it
 * is the SBI transport (below). */
struct tinycvirt_rv_ecall_args {
    uint64_t a[8];
};
void tinycvirt_rv_ecall(struct tinycvirt_rv_ecall_args *a);

/* SBI: the firmware call surface (ecall with a7 = extension
 * id, a6 = function id).  CoVE - the confidential-computing
 * interface - rides this transport as SBI extensions.  The
 * generic call below is the transport layer; the CoVE
 * operation layer built on it (the mechanical facts every
 * CoVE payload otherwise rediscovers by hand) lives in
 * tinycvirt-cove.h, and the two layers interleave freely.
 * The TEE security monitor itself is firmware, not this
 * library - the same position CCA's RMI/RSI occupy on
 * aarch64. */
struct tinycvirt_rv_sbi_ret {
    long error;
    long value;
};
#define TINYCVIRT_RV_SBI_BASE       0x10
#define TINYCVIRT_RV_SBI_SRST       0x53525354ul  /* "SRST" */
struct tinycvirt_rv_sbi_ret tinycvirt_rv_sbi_call(
    unsigned long eid, unsigned long fid,
    unsigned long a0, unsigned long a1, unsigned long a2,
    unsigned long a3, unsigned long a4, unsigned long a5);
long tinycvirt_rv_sbi_spec_version(void);   /* base fid 0    */
long tinycvirt_rv_sbi_probe_extension(unsigned long eid);

/* Layer 1: G-stage translation (hgatp programmed by
 * vm_create).  Sv39x4: the root is four pages.  Mapping is a
 * pure data operation. */
#define TINYCVIRT_S2_R 0x1
#define TINYCVIRT_S2_W 0x2
#define TINYCVIRT_S2_X 0x4
#define TINYCVIRT_S2_RW 0x3
#define TINYCVIRT_S2_RWX 0x7

struct tinycvirt_s2 {
    uint64_t *root;               /* 4 pages, 16 KiB aligned  */
    uint64_t  hgatp;              /* MODE=Sv39x4 | root ppn   */
    struct tinycvirt_pool pool;
};

int tinycvirt_s2_init(struct tinycvirt_s2 *g, void *pool_mem,
                        unsigned long pool_size);
int tinycvirt_s2_map(struct tinycvirt_s2 *g,
                       unsigned long gpa, unsigned long hpa,
                       unsigned flags);
int tinycvirt_s2_unmap(struct tinycvirt_s2 *g,
                         unsigned long gpa);
int tinycvirt_s2_lookup(struct tinycvirt_s2 *g,
                          unsigned long gpa, unsigned long *hpa,
                          unsigned *flags);

/* Guest registers exchanged with the trap glue: x1..x31 in
 * order, then the guest program counter (vsepc at entry, the
 * exit PC afterwards). */
struct tinycvirt_regs {
    uint64_t ra, sp, gp, tp;
    uint64_t t0, t1, t2;
    uint64_t s0, s1;
    uint64_t a0, a1, a2, a3, a4, a5, a6, a7;
    uint64_t s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;
    uint64_t t3, t4, t5, t6;
    uint64_t pc;
};

struct tinycvirt_exit {
    uint64_t cause;               /* glue: raw scause         */
    uint64_t tval;                /* glue: raw stval          */
    uint64_t htval;               /* glue: raw htval          */
    uint64_t status;              /* glue: raw hstatus        */
    enum tinycvirt_exit_reason reason;
    int      from_guest;          /* hstatus.SPV was set      */
    unsigned code;                /* ecall code (guest a0)    */
    unsigned forwarded;           /* chain: backend ran once  */
};

struct tinycvirt_vm {
    struct tinycvirt_s2 g;
    int created;
};

struct tinycvirt_vcpu {
    struct tinycvirt_regs regs;       /* glue-visible: first */
    unsigned long host_sp;               /* glue: saved host sp */
    struct tinycvirt_exit exit;       /* glue: raw fields    */
    struct tinycvirt_vm *vm;
    unsigned long entry_point;
    unsigned long entry_stack;
    unsigned long exits;
    int created;
    int terminate;
    int pause;
    int yield;                           /* set by _yield()     */
    unsigned budget_ms;                  /* _set_budget(); 0=off */
    uint64_t budget_base;                /* mtime at run entry  */
    /* staged exception injection for the next entry */
    int inject_exc_pending;
    uint64_t inject_cause;
    uint64_t inject_tval;
    unsigned long inject_continuation;
};

typedef enum tinycvirt_exit_decision (*tinycvirt_exit_handler)(
    struct tinycvirt_vcpu *vcpu, void *ctx);

int  tinycvirt_supported(void);    /* hstatus is readable  */
int  tinycvirt_vm_create(struct tinycvirt_vm *vm,
                            void *g_pool, unsigned long g_pool_size);
void tinycvirt_vm_destroy(struct tinycvirt_vm *vm);
int  tinycvirt_vm_map(struct tinycvirt_vm *vm,
                         unsigned long gpa, unsigned long hpa,
                         unsigned flags);
int  tinycvirt_vm_unmap(struct tinycvirt_vm *vm,
                           unsigned long gpa);
int  tinycvirt_vcpu_create(struct tinycvirt_vm *vm,
                              struct tinycvirt_vcpu *vcpu);
void tinycvirt_vcpu_destroy(struct tinycvirt_vcpu *vcpu);
void tinycvirt_vcpu_reset(struct tinycvirt_vcpu *vcpu,
                             unsigned long entry,
                             unsigned long stack_top);
int  tinycvirt_vcpu_run(struct tinycvirt_vcpu *vcpu,
                           tinycvirt_exit_handler fn, void *ctx);
void tinycvirt_vcpu_terminate(struct tinycvirt_vcpu *vcpu);
void tinycvirt_vcpu_pause(struct tinycvirt_vcpu *vcpu);
void tinycvirt_rv_vcpu_yield(struct tinycvirt_vcpu *vcpu);
void tinycvirt_rv_vcpu_yield_arm(struct tinycvirt_vcpu *vcpu);
void tinycvirt_rv_vcpu_set_budget(struct tinycvirt_vcpu *vcpu,
                                  unsigned budget_ms);

/* The interception chain's backend leg (same contract as the
 * other architectures): callable from inside the trap
 * callback, or by the run loop on a FORWARD answer; the
 * registered backend gets the exit as edited, otherwise the
 * built-in standard disposition applies.  Returns 0 when the
 * guest resumes, nonzero when it stops. */
int  tinycvirt_exit_forward(struct tinycvirt_vcpu *vcpu);
void tinycvirt_exit_backend_register(
    tinycvirt_exit_handler fn, void *ctx);

/* Register access by x-number (1..31) plus PC. */
#define TINYCVIRT_REG_PC 32
uint64_t tinycvirt_vcpu_get_reg(struct tinycvirt_vcpu *vcpu,
                                   int reg);
void     tinycvirt_vcpu_set_reg(struct tinycvirt_vcpu *vcpu,
                                   int reg, uint64_t value);

/* Injection, callable from inside the exit callback too.
 * Interrupts are the standard virtual-interrupt bits in hvip
 * (VSSIP / VSTIP / VSEIP).  The exception is staged: the next
 * entry lands on the guest's own trap vector with the given
 * cause and tval, resuming at the continuation afterwards. */
void tinycvirt_vcpu_inject_irq(struct tinycvirt_vcpu *vcpu,
                                  int which);  /* TINYCVIRT_VI_* */
#define TINYCVIRT_VI_SOFTWARE 0
#define TINYCVIRT_VI_TIMER    1
#define TINYCVIRT_VI_EXTERNAL 2
void tinycvirt_vcpu_inject_exception(
    struct tinycvirt_vcpu *vcpu, uint64_t cause, uint64_t tval,
    unsigned long continuation);

/* Layer 2: one-call guest run. */
struct tinycvirt_run_options {
    struct tinycvirt_vm   *vm;
    struct tinycvirt_vcpu *vcpu;
    void *g_pool;
    unsigned long g_pool_size;
    unsigned long guest_base;     /* GPA of the RAM window    */
    unsigned long ram_size;
    const void *image;
    unsigned long image_size;
    unsigned long entry;          /* GPA; 0 = guest_base      */
    unsigned long stack_top;      /* GPA; 0 = window top      */
    unsigned budget_ms;           /* 0 = keep the vCPU's      */
    tinycvirt_exit_handler on_exit;
    void *ctx;
};
int tinycvirt_guest_run(const struct tinycvirt_run_options *opts,
                           unsigned long *exits_out);

#endif /* riscv64 */

#endif /* TINYCVIRT_H */
