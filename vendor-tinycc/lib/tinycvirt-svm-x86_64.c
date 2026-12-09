/* tinycvirt x86_64: the AMD SVM backend of the unified x86
 * virtualization face (tinycvirt.h).
 *
 * The face's public operations are the Intel face's; this TU
 * is what they dispatch to on an AMD CPU.  It is built on
 * the SVM substrate the SEV-SNP face (tinycvirt-sev.h)
 * already carries - the same VMCB layout, the same NPT
 * builder, the same ASID bookkeeping, the same instruction
 * wrappers' encodings - so the two faces share one SVM core
 * and cannot drift apart.  What this TU adds is the plain
 * guest machinery the SEV face does not need: the VMCB
 * assembled for a flat long-mode guest, the VMRUN run loop
 * behind the assembly glue (tinycvirt-svm-x86_64-ops.s), the
 * exit decode into the face's shared exit struct, and the
 * standard disposition for the SVM backend.
 *
 * Addresses are physical: the flat environment is identity
 * mapped, so a pointer in this code is the physical address
 * the VMCB and NPT fields name.
 */

#include "tinycvirt.h"
#include "tinycvirt-sev.h"
#include "tinycvirt-plat.h"
#include "tinycvirt-internal.h"

/* AMD MSRs */
#define MSR_EFER              0xC0000080
#define MSR_STAR              0xC0000081
#define MSR_LSTAR             0xC0000082
#define MSR_CSTAR             0xC0000083
#define MSR_SFMASK            0xC0000084
#define MSR_FS_BASE           0xC0000100
#define MSR_GS_BASE           0xC0000101
#define MSR_KERNEL_GS_BASE    0xC0000102
#define MSR_VM_CR             0xC0010114
#define MSR_VM_HSAVE_PA       0xC0010117

#define EFER_SCE              (1ull << 0)
#define EFER_LME              (1ull << 8)
#define EFER_LMA              (1ull << 10)
#define EFER_NXE              (1ull << 11)
#define EFER_SVME             (1ull << 12)
#define EFER_FFXSR            (1ull << 14)
/* the EFER bits a guest state may hold; SVME is among
 * them - the processor requires the guest state's
 * EFER.SVME set for VMRUN (the mirror image of the Intel
 * side, where the guest CR4 must not claim VMXE) */
#define EFER_GUEST_MASK       (EFER_SCE | EFER_LME | EFER_LMA \
                               | EFER_NXE | EFER_SVME | EFER_FFXSR)
#define VM_CR_SVMDIS          (1ull << 4)

/* Guest segment attributes (VMCB save-area format: type,
 * S, DPL, P in the low byte; AVL, L, D/B, G above). */
#define SEG_ATTR_CODE64       0x0A9B  /* code, L + G          */
#define SEG_ATTR_DATA         0x0C93  /* data, D/B + G        */
#define SEG_ATTR_TSS64_BUSY   0x008B  /* busy TSS64           */

/* The intercepts a plain guest runs under: the events the
 * face's exit vocabulary names, plus the SVM instructions
 * themselves (a guest has no SVM of its own in this face;
 * its EFER carries no SVME, and an SVM instruction must
 * surface here rather than fault into the guest). */
#define SVM_GUEST_INTERCEPTS ( \
      (1ull << TINYCVIRT_AMD_ICPT_INTR)    \
    | (1ull << TINYCVIRT_AMD_ICPT_NMI)     \
    | (1ull << TINYCVIRT_AMD_ICPT_CPUID)   \
    | (1ull << TINYCVIRT_AMD_ICPT_HLT)     \
    | (1ull << TINYCVIRT_AMD_ICPT_IOIO)    \
    | (1ull << TINYCVIRT_AMD_ICPT_MSR)     \
    | (1ull << TINYCVIRT_AMD_ICPT_SHUTDOWN) \
    | (1ull << TINYCVIRT_AMD_ICPT_VMRUN)   \
    | (1ull << TINYCVIRT_AMD_ICPT_VMMCALL) \
    | (1ull << TINYCVIRT_AMD_ICPT_VMLOAD)  \
    | (1ull << TINYCVIRT_AMD_ICPT_VMSAVE)  \
    | (1ull << TINYCVIRT_AMD_ICPT_STGI)    \
    | (1ull << TINYCVIRT_AMD_ICPT_CLGI))

/* ---------------------------------------------------------------- */
/* ASIDs: one allocator for the face's VMs, over the shared         */
/* bookkeeping.  Capped at 1024 ASIDs of bitmap; a CPU with         */
/* more simply has its space truncated at the cap (ASID 0 is        */
/* the host's and is never handed out).                             */

#define SVM_ASID_CAP 1024

static uint64_t svm_asid_words[SVM_ASID_CAP / 64];
static struct tinycvirt_amd_asids svm_asids;
static int svm_asids_ready;

/* The host extra-state VMCB page the glue exchanges around
 * VMRUN (VMLOAD/VMSAVE state: FS/GS, TR, LDTR and the
 * syscall MSRs), and its physical address for the glue. */
static uint8_t svm_host_vmcb_page[4096] __attribute__((aligned(4096)));
uint64_t __tinycvirt_x86_svm_host_vmcb_pa;

/* ---------------------------------------------------------------- */
/* NPT: the vm object carries the builder's root and pool;          */
/* each operation assembles the builder object from them and        */
/* commits it back.                                                 */

uint64_t __tinycvirt_x86_tsc_hz(void);

static void svm_npt_view(struct tinycvirt_vm *vm,
                         struct tinycvirt_amd_npt *npt)
{
    npt->root = (uint64_t *)(unsigned long)vm->svm_npt_root;
    npt->pool = vm->svm_pool;
}

static void svm_npt_commit(struct tinycvirt_vm *vm,
                           const struct tinycvirt_amd_npt *npt)
{
    vm->svm_npt_root = (uint64_t)(unsigned long)npt->root;
    vm->svm_pool = npt->pool;
}

/* ---------------------------------------------------------------- */
/* VM lifecycle                                                      */

int __tinycvirt_x86_svm_vm_create(struct tinycvirt_vm *vm,
                                  void *host_save_page,
                                  void *pool_mem,
                                  unsigned long pool_size)
{
    struct tinycvirt_amd_svm_caps caps;
    struct tinycvirt_amd_npt npt;
    uint64_t base;
    int rc, asid, i;

    rc = tinycvirt_amd_svm_probe(&caps);
    if (rc != TINYCVIRT_OK)
        return rc;
    /* CPUID can advertise SVM while the firmware has it
     * disabled (VM_CR.SVMDIS): the enable write below would
     * fault, so the refusal is named here instead. */
    if (tinycplat_rdmsr(MSR_VM_CR) & VM_CR_SVMDIS)
        return TINYCVIRT_E_NODEV;

    if (!svm_asids_ready) {
        uint32_t nr = caps.nr_asids;
        if (nr > SVM_ASID_CAP)
            nr = SVM_ASID_CAP;
        if (nr < 2)
            return TINYCVIRT_E_NODEV;
        tinycvirt_amd_asids_init(&svm_asids, svm_asid_words, nr);
        svm_asids_ready = 1;
    }
    asid = tinycvirt_amd_asid_alloc(&svm_asids);
    if (asid < 0)
        return asid;

    rc = tinycvirt_amd_npt_init(&npt, pool_mem, pool_size);
    if (rc != TINYCVIRT_OK) {
        tinycvirt_amd_asid_free(&svm_asids, (uint32_t)asid);
        return rc;
    }
    svm_npt_commit(vm, &npt);
    vm->svm_asid = (uint32_t)asid;
    vm->svm_caps_features = caps.features;

    for (i = 0; i < 12288; i++)
        vm->svm_iopm[i] = 0xFF;      /* every port exits */
    __tinycvirt_zero(vm->svm_msrpm, sizeof vm->svm_msrpm);

    /* The guest descriptor tables, the same values the VMX
     * backend installs; on SVM they are data for the VMCB
     * only - the host keeps its own tables, VMRUN parks and
     * restores host state itself. */
    __tinycvirt_zero(vm->tss, sizeof vm->tss);
    *(uint16_t *)(vm->tss + 102) = 104;   /* IOPB offset: none */
    base = (uint64_t)(unsigned long)vm->tss;
    vm->gdt[0] = 0;
    vm->gdt[1] = 0x00AF9A000000FFFFull;   /* 64-bit code */
    vm->gdt[2] = 0x00CF92000000FFFFull;   /* data */
    vm->gdt[3] = (103 & 0xFFFF)
        | ((base & 0xFFFFFF) << 16)
        | (0x89ull << 40)                 /* available TSS64 */
        | (((uint64_t)(103 >> 16) & 0xF) << 48)
        | (((base >> 24) & 0xFF) << 56);
    vm->gdt[4] = base >> 32;

    __tinycvirt_zero(host_save_page, 4096);
    vm->vmxon_region = (unsigned long)host_save_page;

    /* SVM enable is per-CPU and global in effect: EFER.SVME
     * plus the host save area the CPU parks host state in
     * across VMRUN.  Idempotent; this library runs one VMM
     * per CPU context, so the last create's save area is
     * the live one (the SEV face's enable has the same
     * contract). */
    {
        uint64_t efer = tinycplat_rdmsr(MSR_EFER);
        if (!(efer & EFER_SVME))
            tinycplat_wrmsr(MSR_EFER, efer | EFER_SVME);
    }
    tinycplat_wrmsr(MSR_VM_HSAVE_PA,
                    (uint64_t)(unsigned long)host_save_page);
    __tinycvirt_zero(svm_host_vmcb_page, sizeof svm_host_vmcb_page);
    __tinycvirt_x86_svm_host_vmcb_pa =
        (uint64_t)(unsigned long)svm_host_vmcb_page;

    vm->svm_map_gen = 1;
    vm->backend = TINYCVIRT_X86_BACKEND_SVM;
    vm->created = 1;
    return TINYCVIRT_OK;
}

void __tinycvirt_x86_svm_vm_destroy(struct tinycvirt_vm *vm)
{
    if (vm->svm_asid) {
        tinycvirt_amd_asid_free(&svm_asids, vm->svm_asid);
        vm->svm_asid = 0;
    }
    vm->created = 0;
}

int __tinycvirt_x86_svm_vm_map(struct tinycvirt_vm *vm,
                               unsigned long gpa, unsigned long hpa,
                               unsigned flags)
{
    struct tinycvirt_amd_npt npt;
    uint64_t amd_flags;
    int rc;

    /* The face's flags are the EPT spelling: R/W/X carry
     * over bit for bit; the memory-type bits have no NPT
     * counterpart and are dropped.  Mappings are user pages
     * in NPT terms (the guest may access them at any CPL,
     * as under EPT, which has no such distinction). */
    amd_flags = (uint64_t)(flags & 0x7) | TINYCVIRT_AMD_MEM_USER;
    svm_npt_view(vm, &npt);
    rc = tinycvirt_amd_npt_map(&npt, gpa, hpa, amd_flags);
    svm_npt_commit(vm, &npt);
    if (rc == TINYCVIRT_OK)
        vm->svm_map_gen++;
    return rc;
}

int __tinycvirt_x86_svm_vm_unmap(struct tinycvirt_vm *vm,
                                 unsigned long gpa)
{
    struct tinycvirt_amd_npt npt;
    int rc;

    svm_npt_view(vm, &npt);
    rc = tinycvirt_amd_npt_unmap(&npt, gpa);
    svm_npt_commit(vm, &npt);
    if (rc == TINYCVIRT_OK)
        vm->svm_map_gen++;
    return rc;
}

/* ---------------------------------------------------------------- */
/* vCPU: the VMCB assembled field by field                           */

static void svm_set_seg(struct tinycvirt_amd_seg *s, uint16_t sel,
                        uint16_t attrib, uint32_t limit, uint64_t base)
{
    s->selector = sel;
    s->attrib = attrib;
    s->limit = limit;
    s->base = base;
}

static void svm_setup_vmcb(struct tinycvirt_vcpu *vcpu,
                           unsigned long guest_cr3)
{
    struct tinycvirt_vm *vm = vcpu->vm;
    struct tinycvirt_amd_vmcb *vmcb =
        (struct tinycvirt_amd_vmcb *)vcpu->vmcs;
    struct tinycvirt_amd_vmcb_control *ctl = &vmcb->control;
    struct tinycvirt_amd_vmcb_save *save = &vmcb->save;
    struct tinycplat_dtr dtr;
    uint64_t efer = tinycplat_rdmsr(MSR_EFER);

    ctl->intercept_cr_read = 0;
    ctl->intercept_cr_write = 0;
    ctl->intercept_dr_read = 0;
    ctl->intercept_dr_write = 0;
    ctl->intercept_exceptions = 0;
    ctl->intercept = SVM_GUEST_INTERCEPTS;
    ctl->iopm_base_pa = (uint64_t)(unsigned long)vm->svm_iopm;
    ctl->msrpm_base_pa = (uint64_t)(unsigned long)vm->svm_msrpm;
    ctl->tsc_offset = 0;
    ctl->guest_asid = vm->svm_asid;
    ctl->tlb_control = 1;          /* flush this ASID on entry */
    ctl->int_ctl = TINYCVIRT_AMD_V_GIF;
    ctl->event_inj = 0;
    ctl->event_inj_err = 0;
    ctl->nested_ctl = TINYCVIRT_AMD_NESTED_NP;
    ctl->nested_cr3 = vm->svm_npt_root;
    ctl->clean = 0;                /* nothing is cached-clean  */

    /* guest segments: flat, from this library's GDT */
    svm_set_seg(&save->cs, 0x08, SEG_ATTR_CODE64, 0xFFFFFFFFul, 0);
    svm_set_seg(&save->ss, 0x10, SEG_ATTR_DATA, 0xFFFFFFFFul, 0);
    svm_set_seg(&save->ds, 0x10, SEG_ATTR_DATA, 0xFFFFFFFFul, 0);
    svm_set_seg(&save->es, 0x10, SEG_ATTR_DATA, 0xFFFFFFFFul, 0);
    svm_set_seg(&save->fs, 0x10, SEG_ATTR_DATA, 0xFFFFFFFFul,
                tinycplat_rdmsr(MSR_FS_BASE));
    svm_set_seg(&save->gs, 0x10, SEG_ATTR_DATA, 0xFFFFFFFFul,
                tinycplat_rdmsr(MSR_GS_BASE));
    svm_set_seg(&save->tr, 0x18, SEG_ATTR_TSS64_BUSY, 103,
                (uint64_t)(unsigned long)vm->tss);
    /* an unused LDTR still carries a present LDT-type
     * descriptor shape (the KVM initialisation does the
     * same): a zero attribute word is not a loadable
     * system-segment state */
    svm_set_seg(&save->ldtr, 0, 0x82, 0, 0);
    svm_set_seg(&save->gdtr, 0, 0, 5 * 8 - 1,
                (uint64_t)(unsigned long)vm->gdt);
    tinycplat_sidt(&dtr);
    svm_set_seg(&save->idtr, 0, 0, dtr.limit, dtr.base);
    save->cpl = 0;

    /* guest control registers: the host's own values,
     * masked to the guest-loadable set (the EFER mask
     * above; the guest state keeps SVME, which VMRUN
     * requires set).  Two host CR4 bits do not carry over:
     * CET and PCIDE describe host facilities the assembled
     * guest state has no counterpart for - the VMCB save
     * area holds no CET state (no S_CET / SSP) and the
     * face's CR3 contract carries no PCID - and VMRUN
     * rejects a guest state that claims them */
    /* the guest EFER is the host's masked to the bits a
     * guest state may hold: SVME belongs to the host, and
     * host-only bits the host happens to run with (LMSLE,
     * TCE) are not loadable guest state - VMRUN rejects
     * the state if they are carried over */
    save->efer = efer & EFER_GUEST_MASK;
    save->cr0 = tinycplat_read_cr0();
    save->cr4 = tinycplat_read_cr4()
        & ~((1ull << 23) | (1ull << 17));
    save->cr3 = guest_cr3;
    save->cr2 = 0;
    save->dr7 = 0x400;
    save->dr6 = 0;
    save->g_pat = 0x0007040600070406ull;    /* WB/WT/U-/WB */
    save->star = tinycplat_rdmsr(MSR_STAR);
    save->lstar = tinycplat_rdmsr(MSR_LSTAR);
    save->cstar = tinycplat_rdmsr(MSR_CSTAR);
    save->sfmask = tinycplat_rdmsr(MSR_SFMASK);
    save->kernel_gs_base = tinycplat_rdmsr(MSR_KERNEL_GS_BASE);
    save->sysenter_cs = 0;
    save->sysenter_esp = 0;
    save->sysenter_eip = 0;
    save->rflags = 2;
    save->rip = vcpu->entry_point;
    save->rsp = vcpu->entry_stack;
}

int __tinycvirt_x86_svm_vcpu_create(struct tinycvirt_vm *vm,
                                    struct tinycvirt_vcpu *vcpu,
                                    void *vmcb_page,
                                    unsigned long guest_cr3)
{
    __tinycvirt_zero(vmcb_page, 4096);
    __tinycvirt_zero(&vcpu->regs, sizeof vcpu->regs);
    vcpu->vm = vm;
    vcpu->vmcs = vmcb_page;
    vcpu->vmcs_pa = (unsigned long)vmcb_page;
    vcpu->launched = 0;
    vcpu->terminate = 0;
    vcpu->pause = 0;
    vcpu->yield = 0;
    vcpu->yield_armed = 0;
    vcpu->yield_pin_done = 0;
    vcpu->budget_ms = TINYCVIRT_BUDGET_DEFAULT_MS;
    vcpu->budget_base = 0;
    vcpu->tsc_hz = 0;
    vcpu->inject_pending = 0;
    vcpu->exits = 0;
    vcpu->svm_seen_gen = 0;
    svm_setup_vmcb(vcpu, guest_cr3 ? guest_cr3
                                   : tinycplat_read_cr3());
    vcpu->created = 1;
    return TINYCVIRT_OK;
}

void __tinycvirt_x86_svm_vcpu_destroy(struct tinycvirt_vcpu *vcpu)
{
    vcpu->created = 0;
    vcpu->launched = 0;
}

void __tinycvirt_x86_svm_vcpu_reset(struct tinycvirt_vcpu *vcpu,
                                    unsigned long entry,
                                    unsigned long stack_top)
{
    struct tinycvirt_amd_vmcb *vmcb =
        (struct tinycvirt_amd_vmcb *)vcpu->vmcs;
    unsigned long cr3;

    vcpu->entry_point = entry;
    vcpu->entry_stack = stack_top;
    vcpu->terminate = 0;
    vcpu->pause = 0;
    vcpu->inject_pending = 0;
    /* A reset starts the guest state over but keeps its
     * CR3, as on the VMX side. */
    cr3 = vmcb->save.cr3;
    svm_setup_vmcb(vcpu, cr3 ? cr3 : tinycplat_read_cr3());
    vcpu->launched = 0;
}

/* ---------------------------------------------------------------- */
/* register access: RIP / RSP / RFLAGS / CR3 live in the VMCB        */

uint64_t __tinycvirt_x86_svm_get_reg(struct tinycvirt_vcpu *vcpu,
                                     int reg)
{
    struct tinycvirt_amd_vmcb *vmcb =
        (struct tinycvirt_amd_vmcb *)vcpu->vmcs;
    switch (reg) {
    case TINYCVIRT_REG_RIP:    return vmcb->save.rip;
    case TINYCVIRT_REG_RSP:    return vmcb->save.rsp;
    case TINYCVIRT_REG_RFLAGS: return vmcb->save.rflags;
    case TINYCVIRT_REG_CR3:    return vmcb->save.cr3;
    default: return 0;
    }
}

void __tinycvirt_x86_svm_set_reg(struct tinycvirt_vcpu *vcpu,
                                 int reg, uint64_t value)
{
    struct tinycvirt_amd_vmcb *vmcb =
        (struct tinycvirt_amd_vmcb *)vcpu->vmcs;
    switch (reg) {
    case TINYCVIRT_REG_RIP:    vmcb->save.rip = value; break;
    case TINYCVIRT_REG_RSP:    vmcb->save.rsp = value; break;
    case TINYCVIRT_REG_RFLAGS: vmcb->save.rflags = value; break;
    case TINYCVIRT_REG_CR3:    vmcb->save.cr3 = value; break;
    default: break;
    }
}

/* ---------------------------------------------------------------- */
/* exits: decode, standard disposition, the run loop                 */

/* The SVM exit code space against the face's shared reason
 * vocabulary.  Codes with no shared counterpart keep
 * TINYCVIRT_EXIT_UNKNOWN with the raw code preserved in
 * exit.basic: NMI folds into INTERRUPT (the shared
 * vocabulary has no NMI reason; the disposition resumes),
 * VMGEXIT (0x403) belongs to the SEV face's GHCB protocol
 * and the SVM-instruction exits (VMRUN and friends) name
 * operations this face does not give its guests - both stay
 * UNKNOWN here, and the standard disposition stops the
 * guest on them. */
enum tinycvirt_exit_reason tinycvirt_x86_svm_decode_reason(
    uint32_t exit_code)
{
    if (exit_code >= 0x40 && exit_code <= 0x5F)
        return TINYCVIRT_EXIT_EXCEPTION;   /* one code per vector */
    switch (exit_code) {
    case TINYCVIRT_SVM_EXIT_INTR:    return TINYCVIRT_EXIT_INTERRUPT;
    case TINYCVIRT_SVM_EXIT_NMI:     return TINYCVIRT_EXIT_INTERRUPT;
    case TINYCVIRT_SVM_EXIT_CPUID:   return TINYCVIRT_EXIT_CPUID;
    case TINYCVIRT_SVM_EXIT_HLT:     return TINYCVIRT_EXIT_HLT;
    case TINYCVIRT_SVM_EXIT_IOIO:    return TINYCVIRT_EXIT_IO;
    case TINYCVIRT_SVM_EXIT_MSR:     return TINYCVIRT_EXIT_MSR;
    case TINYCVIRT_SVM_EXIT_SHUTDOWN: return TINYCVIRT_EXIT_SHUTDOWN;
    case TINYCVIRT_SVM_EXIT_VMMCALL: return TINYCVIRT_EXIT_HYPERCALL;
    case TINYCVIRT_SVM_EXIT_NPF:     return TINYCVIRT_EXIT_MMIO;
    default:                         return TINYCVIRT_EXIT_UNKNOWN;
    }
}

/* The face stages injections in the VM-entry encoding
 * (tinycvirt_x86_vcpu_inject_*); the VMCB's EVENTINJ field
 * takes the same bit layout for the two producers the face
 * has - vector [7:0], type [10:8] (external interrupt 0 and
 * hardware exception 3 number identically on both vendors),
 * error-code-valid [11], valid [31]. */
uint32_t __tinycvirt_x86_svm_eventinj(uint32_t inject_info)
{
    return (inject_info & 0xFF)
        | (inject_info & (7u << 8))
        | (inject_info & (1u << 11))
        | (inject_info & (1u << 31));
}

/* The built-in standard disposition for the SVM backend,
 * named per reason, mirroring the VMX side's:
 *   CPUID     - answered from the host CPUID, RIP advanced
 *   IO in     - returns zeroes, RIP advanced
 *   IO out    - discarded, RIP advanced
 *   MSR read  - returns zeroes, RIP advanced
 *   MSR write - discarded, RIP advanced
 *   HYPERCALL - result register set to -1, RIP advanced
 *   INTERRUPT - nothing pending in this library: resume
 *   HLT / EXCEPTION / MMIO (NPF) / SHUTDOWN / unknown - the
 *     guest stops. */
int __tinycvirt_x86_svm_disposition(struct tinycvirt_vcpu *vcpu)
{
    uint32_t a, b, c, d;
    switch (vcpu->exit.reason) {
    case TINYCVIRT_EXIT_CPUID:
        tinycplat_cpuid((uint32_t)vcpu->regs.rax,
                        (uint32_t)vcpu->regs.rcx, &a, &b, &c, &d);
        vcpu->regs.rax = a; vcpu->regs.rbx = b;
        vcpu->regs.rcx = c; vcpu->regs.rdx = d;
        tinycvirt_x86_vcpu_advance_rip(vcpu);
        return 0;
    case TINYCVIRT_EXIT_IO:
        if (vcpu->exit.io_is_in) {
            uint64_t mask = vcpu->exit.io_size >= 8 ? ~0ull
                : ((1ull << (vcpu->exit.io_size * 8)) - 1);
            vcpu->regs.rax &= ~mask;
        }
        tinycvirt_x86_vcpu_advance_rip(vcpu);
        return 0;
    case TINYCVIRT_EXIT_MSR:
        if (!(vcpu->exit.qualification & 1)) {   /* read */
            vcpu->regs.rax = 0;
            vcpu->regs.rdx = 0;
        }
        tinycvirt_x86_vcpu_advance_rip(vcpu);
        return 0;
    case TINYCVIRT_EXIT_HYPERCALL:
        vcpu->regs.rax = ~0ull;
        tinycvirt_x86_vcpu_advance_rip(vcpu);
        return 0;
    case TINYCVIRT_EXIT_INTERRUPT:
        return 0;
    default:
        return 1;
    }
}

int __tinycvirt_x86_svm_vcpu_run(struct tinycvirt_vcpu *vcpu,
                                 tinycvirt_exit_handler fn,
                                 void *ctx)
{
    struct tinycvirt_vm *vm = vcpu->vm;
    struct tinycvirt_amd_vmcb *vmcb =
        (struct tinycvirt_amd_vmcb *)vcpu->vmcs;
    struct tinycvirt_amd_vmcb_control *ctl = &vmcb->control;
    enum tinycvirt_exit_decision d;
    uint32_t code;

    if (!vcpu->created)
        return TINYCVIRT_E_STATE;
    if (vcpu->budget_ms && !vcpu->tsc_hz)
        vcpu->tsc_hz = __tinycvirt_x86_tsc_hz();
    vcpu->budget_base = tinycplat_rdtsc();
    for (;;) {
        if (vcpu->terminate) {
            vcpu->terminate = 0;
            return TINYCVIRT_RUN_TERMINATED;
        }
        if (vcpu->pause) {
            vcpu->pause = 0;
            return TINYCVIRT_RUN_PAUSED;
        }
        /* the budget, evaluated at this exit point against
         * the TSC, as on the VMX side (tinycvirt.h) */
        if (vcpu->budget_ms && vcpu->tsc_hz && !vcpu->yield
            && tinycplat_rdtsc() - vcpu->budget_base
               >= (uint64_t)vcpu->budget_ms * (vcpu->tsc_hz / 1000))
            vcpu->yield = 1;
        if (vcpu->yield) {
            vcpu->yield = 0;
            return TINYCVIRT_RUN_YIELDED;
        }
        if (vcpu->inject_pending) {
            ctl->event_inj =
                __tinycvirt_x86_svm_eventinj(vcpu->inject_info);
            ctl->event_inj_err = vcpu->inject_has_error
                ? vcpu->inject_error : 0;
            vcpu->inject_pending = 0;
        }
        if (vcpu->svm_seen_gen != vm->svm_map_gen) {
            ctl->tlb_control = 1;   /* flush this ASID on entry */
            vcpu->svm_seen_gen = vm->svm_map_gen;
        }
        /* Everything the callback may have edited since the
         * last entry - registers, event injection, TLB
         * control - must reach the hardware: no VMCB field
         * is marked clean across an entry. */
        ctl->clean = 0;
        vmcb->save.rax = vcpu->regs.rax;
        __tinycvirt_x86_svm_enter(vcpu);
        code = ctl->exit_code;
        if (code == TINYCVIRT_SVM_EXIT_INVALID) {
            /* the launch itself failed: no callback, the
             * raw code is the report */
            vcpu->exit.reason = TINYCVIRT_EXIT_ENTRY_FAIL;
            vcpu->exit.basic = code;
            vcpu->exit.qualification = 0;
            return TINYCVIRT_E_STATE;
        }
        vcpu->regs.rax = vmcb->save.rax;
        vcpu->launched = 1;
        vcpu->exits++;
        __tinycvirt_zero(&vcpu->exit, sizeof vcpu->exit);
        vcpu->exit.basic = code;
        vcpu->exit.reason = tinycvirt_x86_svm_decode_reason(code);
        /* instruction length: the next-RIP field when the
         * CPU provides it, else the decoded length; exits
         * that resume in place (interrupts, faults) leave
         * it 0 */
        if (ctl->next_rip)
            vcpu->exit.instr_len =
                (uint32_t)(ctl->next_rip - vmcb->save.rip);
        else
            vcpu->exit.instr_len = ctl->insn_len;
        switch (vcpu->exit.reason) {
        case TINYCVIRT_EXIT_IO: {
            uint64_t info1 = ctl->exit_info_1;
            vcpu->exit.qualification = info1;
            vcpu->exit.io_is_in = (int)(info1 & 1);
            vcpu->exit.io_is_string = (int)((info1 >> 2) & 1);
            vcpu->exit.io_size = (unsigned)((info1 >> 4) & 7);
            vcpu->exit.io_port = (unsigned)(info1 >> 16) & 0xFFFF;
            /* EXITINFO2 for IOIO is the next RIP itself */
            vcpu->exit.instr_len =
                (uint32_t)(ctl->exit_info_2 - vmcb->save.rip);
            break;
        }
        case TINYCVIRT_EXIT_MMIO:      /* nested page fault */
            vcpu->exit.qualification = ctl->exit_info_1;
            vcpu->exit.guest_phys = ctl->exit_info_2;
            break;
        case TINYCVIRT_EXIT_EXCEPTION:
            vcpu->exit.intr_info = ctl->exit_int_info;
            vcpu->exit.guest_linear = vmcb->save.cr2;
            break;
        case TINYCVIRT_EXIT_MSR:
            /* EXITINFO1 bit 0: 1 = write, 0 = read */
            vcpu->exit.qualification = ctl->exit_info_1;
            break;
        default:
            break;
        }
        d = fn ? fn(vcpu, ctx) : TINYCVIRT_EXIT_FORWARD;
        if (d == TINYCVIRT_EXIT_TERMINATE)
            return TINYCVIRT_RUN_TERMINATED;
        if (d == TINYCVIRT_EXIT_FORWARD
            && tinycvirt_exit_forward(vcpu))
            return TINYCVIRT_RUN_TERMINATED;
    }
}
