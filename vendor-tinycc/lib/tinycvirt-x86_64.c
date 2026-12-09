/* tinycvirt x86_64: the unified face and its VMX (VT-x)
 * backend.
 *
 * The face's public operations live here; on an AMD CPU
 * vm_create selects the SVM backend (tinycvirt-svm-x86_64.c)
 * and the lifecycle / run / register operations dispatch to
 * it per VM, so a caller drives either vendor's hardware
 * through the one surface.  The VMX backend below is the
 * complete translation of the VMX operation set: probe,
 * VMXON / VMXOFF, the VMCS assembled field by field through
 * vmread / vmwrite, the EPT built as data, vmlaunch /
 * vmresume behind the run loop, and injection through the
 * VM-entry fields.  The instruction wrappers and the exit
 * glue live in tinycvirt-x86_64-ops.s.
 *
 * Layer 2 (guest_run) is built only from layer 1 and works on
 * the same vm / vcpu objects.
 *
 * Exit dispatch is the interception chain: the run loop
 * decodes the exit into vcpu->exit, the user's callback
 * decides first, and a FORWARD answer (or an explicit
 * exit_forward call) routes the exit - as edited - to the
 * registered backend, or to the built-in standard disposition
 * named in x86_disposition() when no backend is registered.
 *
 * Addresses are physical: the flat environment is identity
 * mapped, so a pointer in this code is the physical address
 * the VMCS and EPT fields name.
 */

#include "tinycvirt.h"
#include "tinycvirt-internal.h"

/* the freestanding header set has no <string.h>; the runtime
 * archive provides these two */

/* VMX MSRs */
#define MSR_VMX_BASIC         0x480
#define MSR_VMX_PINBASED      0x481
#define MSR_VMX_PROCBASED     0x482
#define MSR_VMX_EXIT_CTLS     0x483
#define MSR_VMX_ENTRY_CTLS    0x484
#define MSR_VMX_CR0_FIXED0    0x486
#define MSR_VMX_CR0_FIXED1    0x487
#define MSR_VMX_CR4_FIXED0    0x488
#define MSR_VMX_CR4_FIXED1    0x489
#define MSR_VMX_PROCBASED2    0x48B
#define MSR_VMX_EPT_VPID_CAP  0x48C
#define MSR_VMX_TRUE_PINBASED 0x48D
#define MSR_VMX_TRUE_PROCBASED 0x48E
#define MSR_VMX_TRUE_EXIT     0x48F
#define MSR_VMX_TRUE_ENTRY    0x490
#define MSR_EFER              0xC0000080
#define MSR_FS_BASE           0xC0000100
#define MSR_GS_BASE           0xC0000101

/* VMCS fields not named in the public enum (the enum names
 * the set users address; these are structural). */
#define F_IO_BITMAP_A         0x2000
#define F_IO_BITMAP_B         0x2002
#define F_MSR_BITMAP          0x2004
#define F_VMCS_LINK_POINTER   0x2800
#define F_GUEST_DEBUGCTL      0x2802
#define F_GUEST_PAT           0x2804
#define F_HOST_PAT            0x2C00
#define F_VM_INSTRUCTION_ERROR 0x4400

/* control bits */
#define PIN_NONE              0u
#define PROC_USE_IO_BITMAPS   (1u << 25)
#define PROC_USE_MSR_BITMAPS  (1u << 28)
#define PROC_ACTIVATE_SECONDARY (1u << 31)
#define SEC_ENABLE_EPT        (1u << 1)
#define EXIT_HOST_64          (1u << 9)
#define EXIT_SAVE_EFER        (1u << 20)
#define EXIT_LOAD_EFER        (1u << 21)
#define ENTRY_IA32E_GUEST     (1u << 9)
#define ENTRY_LOAD_EFER       (1u << 15)

/* basic exit reasons decoded by the run loop */
#define EXIT_REASON_EXCEPTION 0
#define EXIT_REASON_INTERRUPT 1
#define EXIT_REASON_TRIPLE    2
#define EXIT_REASON_CPUID     10
#define EXIT_REASON_HLT       12
#define EXIT_REASON_VMCALL    18
#define EXIT_REASON_CR_ACCESS 28
#define EXIT_REASON_IO        30
#define EXIT_REASON_RDMSR     31
#define EXIT_REASON_WRMSR     32
#define EXIT_REASON_EPT_VIOLATION 48
#define EXIT_REASON_EPT_MISCONFIG 49

/* ---------------------------------------------------------------- */
/* probe and pure adjustments                                        */

int tinycvirt_x86_vmx_probe(struct tinycvirt_x86_vmx_caps *caps)
{
    uint32_t a, b, c, d;
    uint64_t legacy;

    if (!caps)
        return TINYCVIRT_E_INVAL;
    __tinycvirt_zero(caps, sizeof *caps);
    tinycplat_cpuid(1, 0, &a, &b, &c, &d);
    if (!(c & (1u << 5)))            /* CPUID.1:ECX.VMX */
        return TINYCVIRT_E_NODEV;

    caps->supported = 1;
    caps->basic = tinycplat_rdmsr(MSR_VMX_BASIC);
    caps->revision_id = (uint32_t)(caps->basic & 0x7FFFFFFFull);
    caps->procbased_ctls2 = tinycplat_rdmsr(MSR_VMX_PROCBASED2);
    caps->ept_vpid_cap = tinycplat_rdmsr(MSR_VMX_EPT_VPID_CAP);
    if (caps->basic & (1ull << 55)) {
        caps->pinbased_ctls  = tinycplat_rdmsr(MSR_VMX_TRUE_PINBASED);
        caps->procbased_ctls = tinycplat_rdmsr(MSR_VMX_TRUE_PROCBASED);
        caps->exit_ctls      = tinycplat_rdmsr(MSR_VMX_TRUE_EXIT);
        caps->entry_ctls     = tinycplat_rdmsr(MSR_VMX_TRUE_ENTRY);
    } else {
        /* Legacy capability MSRs report "may be 0" in the low
         * half instead of "must be 1"; synthesise the TRUE
         * form so adjust_controls has one contract.  A bit can
         * be must-be-1 only when it may also be 1. */
        legacy = tinycplat_rdmsr(MSR_VMX_PINBASED);
        caps->pinbased_ctls = ((legacy >> 32) << 32)
            | (uint32_t)(~(uint32_t)legacy & (uint32_t)(legacy >> 32));
        legacy = tinycplat_rdmsr(MSR_VMX_PROCBASED);
        caps->procbased_ctls = ((legacy >> 32) << 32)
            | (uint32_t)(~(uint32_t)legacy & (uint32_t)(legacy >> 32));
        legacy = tinycplat_rdmsr(MSR_VMX_EXIT_CTLS);
        caps->exit_ctls = ((legacy >> 32) << 32)
            | (uint32_t)(~(uint32_t)legacy & (uint32_t)(legacy >> 32));
        legacy = tinycplat_rdmsr(MSR_VMX_ENTRY_CTLS);
        caps->entry_ctls = ((legacy >> 32) << 32)
            | (uint32_t)(~(uint32_t)legacy & (uint32_t)(legacy >> 32));
    }
    caps->cr0_fixed0 = tinycplat_rdmsr(MSR_VMX_CR0_FIXED0);
    caps->cr0_fixed1 = tinycplat_rdmsr(MSR_VMX_CR0_FIXED1);
    caps->cr4_fixed0 = tinycplat_rdmsr(MSR_VMX_CR4_FIXED0);
    caps->cr4_fixed1 = tinycplat_rdmsr(MSR_VMX_CR4_FIXED1);
    return TINYCVIRT_OK;
}

uint64_t tinycvirt_x86_adjust_controls(uint64_t requested, uint64_t cap_msr)
{
    return (requested | (uint32_t)cap_msr) & (cap_msr >> 32);
}

uint64_t tinycvirt_x86_adjust_cr(uint64_t value, uint64_t fixed0,
                                 uint64_t fixed1)
{
    return (value | fixed0) & fixed1;
}

/* ---------------------------------------------------------------- */
/* EPT: a pure four-level table builder over the caller's pool       */

#define EPT_LEAF_FLAGS 0x3Full    /* RWX + memory type, as stored */

int tinycvirt_s2_init(struct tinycvirt_s2 *e, void *pool_mem,
                           unsigned long pool_size)
{
    if (!e || !pool_mem)
        return TINYCVIRT_E_INVAL;
    tinycvirt_pool_init(&e->pool, pool_mem, pool_size);
    e->root = (uint64_t *)tinycvirt_pool_alloc(&e->pool, 4096, 4096);
    if (!e->root)
        return TINYCVIRT_E_NOMEM;
    __tinycvirt_zero(e->root, 4096);
    /* WB memory type, walk length 4, accessed/dirty enabled */
    e->eptp = (uint64_t)(unsigned long)e->root | 6 | (3 << 3) | (1 << 6);
    return TINYCVIRT_OK;
}

static uint64_t *ept_walk(struct tinycvirt_s2 *e, unsigned long gpa,
                          int create)
{
    uint64_t *table = e->root;
    int level;
    for (level = 3; level >= 1; level--) {
        unsigned idx = (unsigned)(gpa >> (12 + 9 * level)) & 0x1FF;
        uint64_t ent = table[idx];
        if (!(ent & 1)) {
            uint64_t *next;
            if (!create)
                return 0;
            next = (uint64_t *)tinycvirt_pool_alloc(&e->pool, 4096, 4096);
            if (!next)
                return 0;
            __tinycvirt_zero(next, 4096);
            table[idx] = (uint64_t)(unsigned long)next | 0x7;
            table = next;
        } else {
            table = (uint64_t *)(unsigned long)(ent & ~0xFFFull);
        }
    }
    return table;   /* the page table (level 0) */
}

int tinycvirt_s2_map(struct tinycvirt_s2 *e, unsigned long gpa,
                          unsigned long hpa, unsigned flags)
{
    uint64_t *pt;
    if (!e || !e->root || (gpa & 0xFFF) || (hpa & 0xFFF))
        return TINYCVIRT_E_INVAL;
    pt = ept_walk(e, gpa, 1);
    if (!pt)
        return TINYCVIRT_E_NOMEM;
    /* leaf: address | RWX/MT from flags | accessed + dirty */
    pt[(gpa >> 12) & 0x1FF] = (hpa & ~0xFFFull)
        | (flags & EPT_LEAF_FLAGS) | (1 << 8) | (1 << 9);
    return TINYCVIRT_OK;
}

int tinycvirt_s2_unmap(struct tinycvirt_s2 *e, unsigned long gpa)
{
    uint64_t *pt;
    if (!e || !e->root || (gpa & 0xFFF))
        return TINYCVIRT_E_INVAL;
    pt = ept_walk(e, gpa, 0);
    if (!pt || !(pt[(gpa >> 12) & 0x1FF] & 1))
        return TINYCVIRT_E_INVAL;
    pt[(gpa >> 12) & 0x1FF] = 0;
    return TINYCVIRT_OK;
}

int tinycvirt_s2_lookup(struct tinycvirt_s2 *e, unsigned long gpa,
                             unsigned long *hpa, unsigned *flags)
{
    uint64_t *pt, ent;
    if (!e || !e->root)
        return TINYCVIRT_E_INVAL;
    pt = ept_walk(e, gpa, 0);
    if (!pt)
        return TINYCVIRT_E_INVAL;
    ent = pt[(gpa >> 12) & 0x1FF];
    if (!(ent & 1))
        return TINYCVIRT_E_INVAL;
    if (hpa)
        *hpa = (ent & ~0xFFFull) | (gpa & 0xFFF);
    if (flags)
        *flags = (unsigned)(ent & EPT_LEAF_FLAGS);
    return TINYCVIRT_OK;
}

int tinycvirt_s2_invalidate(struct tinycvirt_s2 *e)
{
    uint64_t cap;

    if (!e || !e->root)
        return TINYCVIRT_E_INVAL;
    /* INVEPT is issued only when IA32_VMX_EPT_VPID_CAP says
     * the single-context form exists (bit 20; bit 6 is INVEPT
     * itself): a CPU without it has no EPT invalidation
     * instruction at all, and the named negative is the
     * answer, never an #UD in VMX operation.  The MSR is read
     * here, in the VMX-operation state the caller runs in,
     * the same state the instruction itself requires. */
    cap = tinycplat_rdmsr(MSR_VMX_EPT_VPID_CAP);
    if (!(cap & (1ull << 6)) || !(cap & (1ull << 20)))
        return TINYCVIRT_E_NODEV;
    /* single-context invalidation of this EPTP; only valid in
     * VMX operation, which is the state the caller runs in */
    return tinycvirt_x86_invept(1, e->eptp, 0) == 0
        ? TINYCVIRT_OK : TINYCVIRT_E_STATE;
}

/* ---------------------------------------------------------------- */
/* VM lifecycle                                                      */

static void x86_install_gdt(struct tinycvirt_vm *vm)
{
    uint64_t base = (uint64_t)(unsigned long)vm->tss;
    struct tinycplat_dtr dtr;

    __tinycvirt_zero(vm->tss, sizeof vm->tss);
    *(uint16_t *)(vm->tss + 102) = 104;   /* IOPB offset: none */
    vm->gdt[0] = 0;
    vm->gdt[1] = 0x00AF9A000000FFFFull;   /* 64-bit code */
    vm->gdt[2] = 0x00CF92000000FFFFull;   /* data */
    vm->gdt[3] = (103 & 0xFFFF)
        | ((base & 0xFFFFFF) << 16)
        | (0x89ull << 40)                 /* available TSS64 */
        | (((uint64_t)(103 >> 16) & 0xF) << 48)
        | (((base >> 24) & 0xFF) << 56);
    vm->gdt[4] = base >> 32;
    dtr.limit = 5 * 8 - 1;
    dtr.base = (uint64_t)(unsigned long)vm->gdt;
    tinycplat_lgdt(&dtr);
    __tinycvirt_x86_reload_segments(0x08, 0x10, 0x18);
}

int tinycvirt_vm_create(struct tinycvirt_vm *vm, void *vmxon_region,
                            void *ept_pool, unsigned long ept_pool_size)
{
    int rc, i;
    uint64_t cr;

    if (!vm || !vmxon_region)
        return TINYCVIRT_E_INVAL;
    if (vm->created)
        return TINYCVIRT_E_STATE;
    /* Backend selection by CPUID (tinycvirt-plat.h): the
     * AMD path runs the SVM backend on the same arguments -
     * the caller-owned page is its host save area, the pool
     * backs its NPT.  A refusal is the probe's own named
     * code (E_VENDOR / E_NODEV); it never falls through to
     * the other vendor's backend. */
    rc = tinycvirt_x86_backend_probe();
    if (rc < 0)
        return rc;
    if (rc == TINYCVIRT_X86_BACKEND_SVM)
        return __tinycvirt_x86_svm_vm_create(vm, vmxon_region,
                                             ept_pool, ept_pool_size);
    rc = tinycvirt_x86_vmx_probe(&vm->caps);
    if (rc != TINYCVIRT_OK)
        return rc;
    rc = tinycvirt_s2_init(&vm->ept, ept_pool, ept_pool_size);
    if (rc != TINYCVIRT_OK)
        return rc;

    __tinycvirt_zero(vmxon_region, 4096);
    *(uint32_t *)vmxon_region = vm->caps.revision_id;
    vm->vmxon_region = (unsigned long)vmxon_region;

    for (i = 0; i < 4096; i++) {
        vm->io_bitmap_a[i] = 0xFF;   /* every port exits */
        vm->io_bitmap_b[i] = 0xFF;
        vm->msr_bitmap[i] = 0;       /* no MSR is filtered */
    }

    x86_install_gdt(vm);

    vm->saved_cr0 = tinycplat_read_cr0();
    vm->saved_cr4 = tinycplat_read_cr4();
    cr = tinycvirt_x86_adjust_cr(vm->saved_cr0, vm->caps.cr0_fixed0,
                                 vm->caps.cr0_fixed1);
    tinycplat_write_cr0(cr);
    cr = tinycvirt_x86_adjust_cr(vm->saved_cr4 | (1ull << 13),
                                 vm->caps.cr4_fixed0, vm->caps.cr4_fixed1);
    tinycplat_write_cr4(cr);
    if (tinycvirt_x86_vmxon(vm->vmxon_region) != 0) {
        tinycplat_write_cr0(vm->saved_cr0);
        tinycplat_write_cr4(vm->saved_cr4);
        return TINYCVIRT_E_STATE;
    }
    vm->vmx_on = 1;
    vm->backend = TINYCVIRT_X86_BACKEND_VMX;
    vm->created = 1;
    return TINYCVIRT_OK;
}

int tinycvirt_x86_vm_backend(const struct tinycvirt_vm *vm)
{
    if (!vm || !vm->created)
        return TINYCVIRT_X86_BACKEND_NONE;
    return vm->backend;
}

void tinycvirt_vm_destroy(struct tinycvirt_vm *vm)
{
    if (!vm || !vm->created)
        return;
    if (vm->backend == TINYCVIRT_X86_BACKEND_SVM) {
        __tinycvirt_x86_svm_vm_destroy(vm);
        return;
    }
    if (vm->vmx_on) {
        tinycvirt_x86_vmxoff();
        vm->vmx_on = 0;
    }
    tinycplat_write_cr4(vm->saved_cr4);
    tinycplat_write_cr0(vm->saved_cr0);
    vm->created = 0;
}

int tinycvirt_vm_map(struct tinycvirt_vm *vm, unsigned long gpa,
                         unsigned long hpa, unsigned flags)
{
    int rc;
    if (!vm || !vm->created)
        return TINYCVIRT_E_STATE;
    if (vm->backend == TINYCVIRT_X86_BACKEND_SVM)
        return __tinycvirt_x86_svm_vm_map(vm, gpa, hpa, flags);
    rc = tinycvirt_s2_map(&vm->ept, gpa, hpa, flags);
    if (rc == TINYCVIRT_OK && vm->vmx_on)
        rc = tinycvirt_s2_invalidate(&vm->ept);
    return rc;
}

int tinycvirt_vm_unmap(struct tinycvirt_vm *vm, unsigned long gpa)
{
    int rc;
    if (!vm || !vm->created)
        return TINYCVIRT_E_STATE;
    if (vm->backend == TINYCVIRT_X86_BACKEND_SVM)
        return __tinycvirt_x86_svm_vm_unmap(vm, gpa);
    rc = tinycvirt_s2_unmap(&vm->ept, gpa);
    if (rc == TINYCVIRT_OK && vm->vmx_on)
        rc = tinycvirt_s2_invalidate(&vm->ept);
    return rc;
}

/* ---------------------------------------------------------------- */
/* vCPU: the VMCS assembled through vmwrite                          */

static int w64(unsigned long field, uint64_t value)
{
    return tinycvirt_x86_vmwrite(field, value) == 0
        ? TINYCVIRT_OK : TINYCVIRT_E_STATE;
}

/* Write the complete VMCS for vcpu (whose page is the current
 * VMCS and already cleared): controls, guest state from the
 * reset state in the vcpu object, host state naming this
 * library's tables and the vcpu's exit landing pad. */
static int x86_setup_vmcs(struct tinycvirt_vcpu *vcpu,
                          unsigned long guest_cr3)
{
    struct tinycvirt_vm *vm = vcpu->vm;
    struct tinycplat_dtr dtr;
    uint64_t primary, secondary, efer;
    int rc;

    /* EPT must be switchable on, or there is nothing to run */
    if (!((vm->caps.procbased_ctls2 >> 32) & SEC_ENABLE_EPT))
        return TINYCVIRT_E_NODEV;

    primary = tinycvirt_x86_adjust_controls(
        PROC_USE_IO_BITMAPS | PROC_USE_MSR_BITMAPS
        | PROC_ACTIVATE_SECONDARY, vm->caps.procbased_ctls);
    secondary = tinycvirt_x86_adjust_controls(SEC_ENABLE_EPT,
                                              vm->caps.procbased_ctls2);
    efer = tinycplat_rdmsr(MSR_EFER);

#define W(field, value) do { \
        rc = w64(field, value); if (rc != TINYCVIRT_OK) return rc; \
    } while (0)

    W(TINYCVIRT_X86_F_PIN_CONTROLS, tinycvirt_x86_adjust_controls(
        PIN_NONE, vm->caps.pinbased_ctls));
    W(TINYCVIRT_X86_F_CPU_CONTROLS, primary);
    W(TINYCVIRT_X86_F_CPU_CONTROLS2, secondary);
    W(TINYCVIRT_X86_F_EXIT_CONTROLS, tinycvirt_x86_adjust_controls(
        EXIT_HOST_64 | EXIT_SAVE_EFER | EXIT_LOAD_EFER, vm->caps.exit_ctls));
    W(TINYCVIRT_X86_F_ENTRY_CONTROLS, tinycvirt_x86_adjust_controls(
        ENTRY_IA32E_GUEST | ENTRY_LOAD_EFER, vm->caps.entry_ctls));
    W(TINYCVIRT_X86_F_EPT_POINTER, vm->ept.eptp);
    W(F_IO_BITMAP_A, (uint64_t)(unsigned long)vm->io_bitmap_a);
    W(F_IO_BITMAP_B, (uint64_t)(unsigned long)vm->io_bitmap_b);
    W(F_MSR_BITMAP, (uint64_t)(unsigned long)vm->msr_bitmap);
    W(F_VMCS_LINK_POINTER, ~0ull);
    W(TINYCVIRT_X86_F_EXCEPTION_BITMAP, 0);
    W(TINYCVIRT_X86_F_PF_MASK, 0);
    W(TINYCVIRT_X86_F_PF_MATCH, 0);
    W(TINYCVIRT_X86_F_CR3_TARGET_COUNT, 0);
    W(TINYCVIRT_X86_F_EXIT_MSR_STORE_CNT, 0);
    W(TINYCVIRT_X86_F_EXIT_MSR_LOAD_CNT, 0);
    W(TINYCVIRT_X86_F_ENTRY_MSR_LOAD_CNT, 0);
    W(TINYCVIRT_X86_F_ENTRY_INTR_INFO, 0);

    /* guest control registers: the host's own values adjusted
     * to the fixed bits, VMXE cleared for the guest */
    W(TINYCVIRT_X86_F_GUEST_CR0, tinycvirt_x86_adjust_cr(
        tinycplat_read_cr0(), vm->caps.cr0_fixed0, vm->caps.cr0_fixed1));
    W(TINYCVIRT_X86_F_GUEST_CR4, tinycvirt_x86_adjust_cr(
        tinycplat_read_cr4(), vm->caps.cr4_fixed0, vm->caps.cr4_fixed1)
        & ~(1ull << 13));
    W(TINYCVIRT_X86_F_GUEST_CR3, guest_cr3);
    W(TINYCVIRT_X86_F_CR0_MASK, 0);
    W(TINYCVIRT_X86_F_CR4_MASK, 0);
    W(TINYCVIRT_X86_F_CR0_SHADOW, tinycvirt_x86_adjust_cr(
        tinycplat_read_cr0(), vm->caps.cr0_fixed0, vm->caps.cr0_fixed1));
    W(TINYCVIRT_X86_F_CR4_SHADOW, tinycvirt_x86_adjust_cr(
        tinycplat_read_cr4(), vm->caps.cr4_fixed0, vm->caps.cr4_fixed1)
        & ~(1ull << 13));

    /* guest segments: flat, from this library's GDT */
    W(TINYCVIRT_X86_F_GUEST_CS_SEL, 0x08);
    W(TINYCVIRT_X86_F_GUEST_CS_BASE, 0);
    W(TINYCVIRT_X86_F_GUEST_CS_LIMIT, 0xFFFFFFFFul);
    W(TINYCVIRT_X86_F_GUEST_CS_AR, 0x209B);   /* 64-bit code */
    W(TINYCVIRT_X86_F_GUEST_SS_SEL, 0x10);
    W(TINYCVIRT_X86_F_GUEST_SS_BASE, 0);
    W(TINYCVIRT_X86_F_GUEST_SS_LIMIT, 0xFFFFFFFFul);
    W(TINYCVIRT_X86_F_GUEST_SS_AR, 0x8093);
    W(TINYCVIRT_X86_F_GUEST_DS_SEL, 0x10);
    W(TINYCVIRT_X86_F_GUEST_DS_BASE, 0);
    W(TINYCVIRT_X86_F_GUEST_DS_LIMIT, 0xFFFFFFFFul);
    W(TINYCVIRT_X86_F_GUEST_DS_AR, 0x8093);
    W(TINYCVIRT_X86_F_GUEST_ES_SEL, 0x10);
    W(TINYCVIRT_X86_F_GUEST_ES_BASE, 0);
    W(TINYCVIRT_X86_F_GUEST_ES_LIMIT, 0xFFFFFFFFul);
    W(TINYCVIRT_X86_F_GUEST_ES_AR, 0x8093);
    W(TINYCVIRT_X86_F_GUEST_FS_SEL, 0x10);
    W(TINYCVIRT_X86_F_GUEST_FS_BASE, tinycplat_rdmsr(MSR_FS_BASE));
    W(TINYCVIRT_X86_F_GUEST_FS_LIMIT, 0xFFFFFFFFul);
    W(TINYCVIRT_X86_F_GUEST_FS_AR, 0x8093);
    W(TINYCVIRT_X86_F_GUEST_GS_SEL, 0x10);
    W(TINYCVIRT_X86_F_GUEST_GS_BASE, tinycplat_rdmsr(MSR_GS_BASE));
    W(TINYCVIRT_X86_F_GUEST_GS_LIMIT, 0xFFFFFFFFul);
    W(TINYCVIRT_X86_F_GUEST_GS_AR, 0x8093);
    W(TINYCVIRT_X86_F_GUEST_TR_SEL, 0x18);
    W(TINYCVIRT_X86_F_GUEST_TR_BASE, (uint64_t)(unsigned long)vm->tss);
    W(TINYCVIRT_X86_F_GUEST_TR_LIMIT, 103);
    W(TINYCVIRT_X86_F_GUEST_TR_AR, 0x8B);     /* busy TSS: an
        * available-TSS access byte (type 9) is not a legal
        * guest TR state - entry checks require the busy type */
    W(TINYCVIRT_X86_F_GUEST_LDTR_SEL, 0);
    W(TINYCVIRT_X86_F_GUEST_LDTR_BASE, 0);
    W(TINYCVIRT_X86_F_GUEST_LDTR_LIMIT, 0);
    W(TINYCVIRT_X86_F_GUEST_LDTR_AR, 0x10000); /* unusable */
    W(TINYCVIRT_X86_F_GUEST_GDTR_BASE, (uint64_t)(unsigned long)vm->gdt);
    W(TINYCVIRT_X86_F_GUEST_GDTR_LIMIT, 5 * 8 - 1);
    tinycplat_sidt(&dtr);
    W(TINYCVIRT_X86_F_GUEST_IDTR_BASE, dtr.base);
    W(TINYCVIRT_X86_F_GUEST_IDTR_LIMIT, dtr.limit);
    W(TINYCVIRT_X86_F_GUEST_DR7, 0x400);
    W(TINYCVIRT_X86_F_GUEST_SYSENTER_CS, 0);
    W(TINYCVIRT_X86_F_GUEST_SYSENTER_ESP, 0);
    W(TINYCVIRT_X86_F_GUEST_SYSENTER_EIP, 0);
    W(F_GUEST_DEBUGCTL, 0);
    W(F_GUEST_PAT, 0x0007040600070406ull);    /* WB/WT/U-/WB */
    W(TINYCVIRT_X86_F_GUEST_EFER, efer);
    W(TINYCVIRT_X86_F_GUEST_INTR_STATE, 0);
    W(TINYCVIRT_X86_F_GUEST_ACTIVITY, 0);
    W(TINYCVIRT_X86_F_GUEST_RSP, vcpu->entry_stack);
    W(TINYCVIRT_X86_F_GUEST_RIP, vcpu->entry_point);
    W(TINYCVIRT_X86_F_GUEST_RFLAGS, 2);

    /* host state: back to this library's tables, exits land
     * on the glue in the vcpu's landing pad */
    W(TINYCVIRT_X86_F_HOST_CR0, tinycplat_read_cr0());
    W(TINYCVIRT_X86_F_HOST_CR3, tinycplat_read_cr3());
    W(TINYCVIRT_X86_F_HOST_CR4, tinycplat_read_cr4());
    W(TINYCVIRT_X86_F_HOST_CS_SEL, 0x08);
    W(TINYCVIRT_X86_F_HOST_SS_SEL, 0x10);
    W(TINYCVIRT_X86_F_HOST_DS_SEL, 0x10);
    W(TINYCVIRT_X86_F_HOST_ES_SEL, 0x10);
    W(TINYCVIRT_X86_F_HOST_FS_SEL, 0x10);
    W(TINYCVIRT_X86_F_HOST_GS_SEL, 0x10);
    W(TINYCVIRT_X86_F_HOST_FS_BASE, tinycplat_rdmsr(MSR_FS_BASE));
    W(TINYCVIRT_X86_F_HOST_GS_BASE, tinycplat_rdmsr(MSR_GS_BASE));
    W(TINYCVIRT_X86_F_HOST_TR_SEL, 0x18);
    W(TINYCVIRT_X86_F_HOST_TR_BASE, (uint64_t)(unsigned long)vm->tss);
    W(TINYCVIRT_X86_F_HOST_GDTR_BASE, (uint64_t)(unsigned long)vm->gdt);
    tinycplat_sidt(&dtr);
    W(TINYCVIRT_X86_F_HOST_IDTR_BASE, dtr.base);
    W(TINYCVIRT_X86_F_HOST_SYSENTER_CS, 0);
    W(TINYCVIRT_X86_F_HOST_SYSENTER_ESP, 0);
    W(TINYCVIRT_X86_F_HOST_SYSENTER_EIP, 0);
    W(F_HOST_PAT, 0x0007040600070406ull);
    W(TINYCVIRT_X86_F_HOST_EFER, efer);
    W(TINYCVIRT_X86_F_HOST_RSP,
      (uint64_t)(unsigned long)(vcpu->exit_stack + 32));
    W(TINYCVIRT_X86_F_HOST_RIP, __tinycvirt_x86_exit_glue_addr());
#undef W
    return TINYCVIRT_OK;
}

int tinycvirt_vcpu_create(struct tinycvirt_vm *vm,
                              struct tinycvirt_vcpu *vcpu,
                              void *vmcs_page, unsigned long guest_cr3)
{
    int rc;
    if (!vm || !vcpu || !vmcs_page)
        return TINYCVIRT_E_INVAL;
    if (!vm->created || vcpu->created)
        return TINYCVIRT_E_STATE;
    if (vm->backend == TINYCVIRT_X86_BACKEND_SVM)
        return __tinycvirt_x86_svm_vcpu_create(vm, vcpu, vmcs_page,
                                               guest_cr3);
    __tinycvirt_zero(vmcs_page, 4096);
    *(uint32_t *)vmcs_page = vm->caps.revision_id;
    __tinycvirt_zero(&vcpu->regs, sizeof vcpu->regs);
    vcpu->vm = vm;
    vcpu->vmcs = vmcs_page;
    vcpu->vmcs_pa = (unsigned long)vmcs_page;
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
    if (tinycvirt_x86_vmclear(vcpu->vmcs_pa) != 0)
        return TINYCVIRT_E_STATE;
    if (tinycvirt_x86_vmptrld(vcpu->vmcs_pa) != 0)
        return TINYCVIRT_E_STATE;
    rc = x86_setup_vmcs(vcpu, guest_cr3 ? guest_cr3
                                        : tinycplat_read_cr3());
    if (rc != TINYCVIRT_OK)
        return rc;
    vcpu->created = 1;
    return TINYCVIRT_OK;
}

void tinycvirt_vcpu_destroy(struct tinycvirt_vcpu *vcpu)
{
    if (!vcpu || !vcpu->created)
        return;
    if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM) {
        __tinycvirt_x86_svm_vcpu_destroy(vcpu);
        return;
    }
    tinycvirt_x86_vmclear(vcpu->vmcs_pa);
    vcpu->created = 0;
    vcpu->launched = 0;
}

void tinycvirt_vcpu_reset(struct tinycvirt_vcpu *vcpu,
                              unsigned long entry, unsigned long stack_top)
{
    uint64_t cr3 = 0;
    if (!vcpu || !vcpu->created)
        return;
    if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM) {
        __tinycvirt_x86_svm_vcpu_reset(vcpu, entry, stack_top);
        return;
    }
    vcpu->entry_point = entry;
    vcpu->entry_stack = stack_top;
    vcpu->terminate = 0;
    vcpu->pause = 0;
    vcpu->inject_pending = 0;
    /* A launched VMCS keeps its guest state across exits; a
     * reset starts over: clear (drops the launched state and
     * the fields), reload, and assemble the VMCS again with
     * the new entry state.  The guest CR3 is kept. */
    if (tinycvirt_x86_vmptrld(vcpu->vmcs_pa) == 0)
        cr3 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR3, 0);
    tinycvirt_x86_vmclear(vcpu->vmcs_pa);
    if (tinycvirt_x86_vmptrld(vcpu->vmcs_pa) == 0)
        x86_setup_vmcs(vcpu, cr3 ? cr3 : tinycplat_read_cr3());
    vcpu->launched = 0;
}

/* ---------------------------------------------------------------- */
/* register access and injection                                     */

uint64_t tinycvirt_vcpu_get_reg(struct tinycvirt_vcpu *vcpu, int reg)
{
    switch (reg) {
    case TINYCVIRT_REG_RAX: return vcpu->regs.rax;
    case TINYCVIRT_REG_RCX: return vcpu->regs.rcx;
    case TINYCVIRT_REG_RDX: return vcpu->regs.rdx;
    case TINYCVIRT_REG_RBX: return vcpu->regs.rbx;
    case TINYCVIRT_REG_RBP: return vcpu->regs.rbp;
    case TINYCVIRT_REG_RSI: return vcpu->regs.rsi;
    case TINYCVIRT_REG_RDI: return vcpu->regs.rdi;
    case TINYCVIRT_REG_R8:  return vcpu->regs.r8;
    case TINYCVIRT_REG_R9:  return vcpu->regs.r9;
    case TINYCVIRT_REG_R10: return vcpu->regs.r10;
    case TINYCVIRT_REG_R11: return vcpu->regs.r11;
    case TINYCVIRT_REG_R12: return vcpu->regs.r12;
    case TINYCVIRT_REG_R13: return vcpu->regs.r13;
    case TINYCVIRT_REG_R14: return vcpu->regs.r14;
    case TINYCVIRT_REG_R15: return vcpu->regs.r15;
    case TINYCVIRT_REG_RIP:
        if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM)
            return __tinycvirt_x86_svm_get_reg(vcpu, reg);
        return tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_RIP, 0);
    case TINYCVIRT_REG_RSP:
        if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM)
            return __tinycvirt_x86_svm_get_reg(vcpu, reg);
        return tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_RSP, 0);
    case TINYCVIRT_REG_RFLAGS:
        if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM)
            return __tinycvirt_x86_svm_get_reg(vcpu, reg);
        return tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_RFLAGS, 0);
    case TINYCVIRT_REG_CR3:
        if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM)
            return __tinycvirt_x86_svm_get_reg(vcpu, reg);
        return tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR3, 0);
    default: return 0;
    }
}

void tinycvirt_vcpu_set_reg(struct tinycvirt_vcpu *vcpu, int reg,
                                uint64_t value)
{
    switch (reg) {
    case TINYCVIRT_REG_RAX: vcpu->regs.rax = value; break;
    case TINYCVIRT_REG_RCX: vcpu->regs.rcx = value; break;
    case TINYCVIRT_REG_RDX: vcpu->regs.rdx = value; break;
    case TINYCVIRT_REG_RBX: vcpu->regs.rbx = value; break;
    case TINYCVIRT_REG_RBP: vcpu->regs.rbp = value; break;
    case TINYCVIRT_REG_RSI: vcpu->regs.rsi = value; break;
    case TINYCVIRT_REG_RDI: vcpu->regs.rdi = value; break;
    case TINYCVIRT_REG_R8:  vcpu->regs.r8 = value; break;
    case TINYCVIRT_REG_R9:  vcpu->regs.r9 = value; break;
    case TINYCVIRT_REG_R10: vcpu->regs.r10 = value; break;
    case TINYCVIRT_REG_R11: vcpu->regs.r11 = value; break;
    case TINYCVIRT_REG_R12: vcpu->regs.r12 = value; break;
    case TINYCVIRT_REG_R13: vcpu->regs.r13 = value; break;
    case TINYCVIRT_REG_R14: vcpu->regs.r14 = value; break;
    case TINYCVIRT_REG_R15: vcpu->regs.r15 = value; break;
    case TINYCVIRT_REG_RIP:
        if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM) {
            __tinycvirt_x86_svm_set_reg(vcpu, reg, value);
            break;
        }
        tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_RIP, value); break;
    case TINYCVIRT_REG_RSP:
        if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM) {
            __tinycvirt_x86_svm_set_reg(vcpu, reg, value);
            break;
        }
        tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_RSP, value); break;
    case TINYCVIRT_REG_RFLAGS:
        if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM) {
            __tinycvirt_x86_svm_set_reg(vcpu, reg, value);
            break;
        }
        tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_RFLAGS, value); break;
    case TINYCVIRT_REG_CR3:
        if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM) {
            __tinycvirt_x86_svm_set_reg(vcpu, reg, value);
            break;
        }
        tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR3, value); break;
    default: break;
    }
}

void tinycvirt_x86_vcpu_advance_rip(struct tinycvirt_vcpu *vcpu)
{
    uint64_t rip = tinycvirt_vcpu_get_reg(vcpu, TINYCVIRT_REG_RIP);
    tinycvirt_vcpu_set_reg(vcpu, TINYCVIRT_REG_RIP,
                               rip + vcpu->exit.instr_len);
}

void tinycvirt_vcpu_inject_irq(struct tinycvirt_vcpu *vcpu,
                                   unsigned vector)
{
    /* VM-entry interruption-information: external interrupt */
    vcpu->inject_info = (vector & 0xFF) | (1u << 31);
    vcpu->inject_has_error = 0;
    vcpu->inject_pending = 1;
}

void tinycvirt_vcpu_inject_exception(struct tinycvirt_vcpu *vcpu,
                                         unsigned vector, int has_error_code,
                                         uint32_t error_code)
{
    /* type 3 = hardware exception; bit 11 = push error code */
    vcpu->inject_info = (vector & 0xFF) | (3u << 8) | (1u << 31)
        | (has_error_code ? (1u << 11) : 0);
    vcpu->inject_error = error_code;
    vcpu->inject_has_error = has_error_code;
    vcpu->inject_pending = 1;
}

void tinycvirt_vcpu_terminate(struct tinycvirt_vcpu *vcpu)
{
    vcpu->terminate = 1;
}

void tinycvirt_vcpu_pause(struct tinycvirt_vcpu *vcpu)
{
    vcpu->pause = 1;
}

void tinycvirt_x86_vcpu_yield(struct tinycvirt_vcpu *vcpu)
{
    vcpu->yield = 1;
}

void tinycvirt_x86_vcpu_yield_arm(struct tinycvirt_vcpu *vcpu)
{
    /* Records the request only: a physical interrupt cannot exit
     * until the pin-based external-interrupt control is set, and
     * the VMCS is only guaranteed loaded inside vcpu_run, which
     * programs it there (see the run loop). */
    vcpu->yield_armed = 1;
}

void tinycvirt_x86_vcpu_set_budget(struct tinycvirt_vcpu *vcpu,
                                   unsigned budget_ms)
{
    vcpu->budget_ms = budget_ms;
}

/* The TSC rate, from the CPU's own leaves: leaf 0x15 gives
 * the crystal clock and the TSC ratio, leaf 0x16 the base
 * frequency in MHz.  0 when neither leaf reports a rate -
 * the budget then cannot be measured and stays off. */
uint64_t __tinycvirt_x86_tsc_hz(void)
{
    uint32_t a, b, c, d;

    tinycplat_cpuid(0x15, 0, &a, &b, &c, &d);
    if (a && b && c)
        return (uint64_t)c * b / a;
    tinycplat_cpuid(0x16, 0, &a, &b, &c, &d);
    if (a)
        return (uint64_t)a * 1000000ull;
    return 0;
}

/* ---------------------------------------------------------------- */
/* the interception chain: backend and standard disposition          */

static tinycvirt_exit_handler x86_backend_fn;
static void *x86_backend_ctx;

void tinycvirt_exit_backend_register(tinycvirt_exit_handler fn,
                                         void *ctx)
{
    x86_backend_fn = fn;
    x86_backend_ctx = ctx;
}

/* The built-in standard disposition, named per reason:
 *   CPUID     - answered from the host CPUID, RIP advanced
 *   IO in     - returns zeroes, RIP advanced
 *   IO out    - discarded, RIP advanced
 *   MSR read  - returns zeroes, RIP advanced
 *   MSR write - discarded, RIP advanced
 *   HYPERCALL - result register set to -1, RIP advanced
 *   INTERRUPT - nothing pending in this library: resume
 *   HLT / EXCEPTION / MMIO (EPT) / SHUTDOWN / unknown - the
 *     guest stops: there is no device model behind an EPT
 *     fault here and no interrupt model behind HLT.
 * The verdict is returned, never forced: a callback that
 * forwarded explicitly may inspect the state the disposition
 * left in the vCPU and still answer RESUME. */
static int x86_disposition(struct tinycvirt_vcpu *vcpu)
{
    uint32_t a, b, c, d;
    switch (vcpu->exit.reason) {
    case TINYCVIRT_EXIT_CPUID:
        tinycplat_cpuid((uint32_t)vcpu->regs.rax, (uint32_t)vcpu->regs.rcx,
                        &a, &b, &c, &d);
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
        if (vcpu->exit.basic == EXIT_REASON_RDMSR) {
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

int tinycvirt_exit_forward(struct tinycvirt_vcpu *vcpu)
{
    enum tinycvirt_exit_decision d;
    if (!vcpu)
        return 1;
    if (vcpu->exit.forwarded)
        return 0;                 /* the chain runs once per exit */
    vcpu->exit.forwarded = 1;
    if (x86_backend_fn) {
        d = x86_backend_fn(vcpu, x86_backend_ctx);
        if (d == TINYCVIRT_EXIT_RESUME)
            return 0;
        if (d == TINYCVIRT_EXIT_TERMINATE)
            return 1;
        /* FORWARD from the backend: the standard disposition */
    }
    if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM)
        return __tinycvirt_x86_svm_disposition(vcpu);
    return x86_disposition(vcpu);
}

/* ---------------------------------------------------------------- */
/* the run loop                                                      */

enum tinycvirt_exit_reason __tinycvirt_x86_decode_reason(uint32_t basic)
{
    switch (basic) {
    case EXIT_REASON_EXCEPTION: return TINYCVIRT_EXIT_EXCEPTION;
    case EXIT_REASON_INTERRUPT: return TINYCVIRT_EXIT_INTERRUPT;
    case EXIT_REASON_TRIPLE:    return TINYCVIRT_EXIT_SHUTDOWN;
    case EXIT_REASON_CPUID:     return TINYCVIRT_EXIT_CPUID;
    case EXIT_REASON_HLT:       return TINYCVIRT_EXIT_HLT;
    case EXIT_REASON_VMCALL:    return TINYCVIRT_EXIT_HYPERCALL;
    case EXIT_REASON_IO:        return TINYCVIRT_EXIT_IO;
    case EXIT_REASON_RDMSR:     return TINYCVIRT_EXIT_MSR;
    case EXIT_REASON_WRMSR:     return TINYCVIRT_EXIT_MSR;
    case EXIT_REASON_EPT_VIOLATION: return TINYCVIRT_EXIT_MMIO;
    case EXIT_REASON_EPT_MISCONFIG: return TINYCVIRT_EXIT_MMIO;
    default:                    return TINYCVIRT_EXIT_UNKNOWN;
    }
}

int tinycvirt_vcpu_run(struct tinycvirt_vcpu *vcpu,
                           tinycvirt_exit_handler fn, void *ctx)
{
    enum tinycvirt_exit_decision d;
    int st;

    if (!vcpu || !vcpu->created)
        return TINYCVIRT_E_STATE;
    if (vcpu->vm && vcpu->vm->backend == TINYCVIRT_X86_BACKEND_SVM)
        return __tinycvirt_x86_svm_vcpu_run(vcpu, fn, ctx);
    if (tinycvirt_x86_vmptrld(vcpu->vmcs_pa) != 0)
        return TINYCVIRT_E_STATE;
    if (vcpu->yield_armed && !vcpu->yield_pin_done) {
        /* Budget arming (tinycvirt.h): turn on external-interrupt
         * exiting so a physical interrupt reaches the loop head as
         * an exit and a set yield flag can take effect.  The VMCS
         * is loaded here; the control persists in it. */
        uint64_t pin = tinycvirt_x86_vmread(TINYCVIRT_X86_F_PIN_CONTROLS,
                                            0);
        pin = tinycvirt_x86_adjust_controls(pin | 1u,
                                            vcpu->vm->caps.pinbased_ctls);
        if (!(pin & 1u))
            return TINYCVIRT_E_STATE;   /* cannot exit on interrupts */
        tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_PIN_CONTROLS, pin);
        vcpu->yield_pin_done = 1;
    }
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
         * the TSC (tinycvirt.h) */
        if (vcpu->budget_ms && vcpu->tsc_hz && !vcpu->yield
            && tinycplat_rdtsc() - vcpu->budget_base
               >= (uint64_t)vcpu->budget_ms * (vcpu->tsc_hz / 1000))
            vcpu->yield = 1;
        if (vcpu->yield) {
            vcpu->yield = 0;
            return TINYCVIRT_RUN_YIELDED;
        }
        if (vcpu->inject_pending) {
            tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_ENTRY_INTR_INFO,
                                  vcpu->inject_info);
            if (vcpu->inject_has_error)
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_ENTRY_EXC_ERROR,
                                      vcpu->inject_error);
            vcpu->inject_pending = 0;
        }
        st = __tinycvirt_x86_enter(vcpu);
        if (st != 0) {
            /* the launch itself failed: no callback, the
             * VM-instruction error is the qualification */
            vcpu->exit.reason = TINYCVIRT_EXIT_ENTRY_FAIL;
            vcpu->exit.basic = 0;
            vcpu->exit.qualification =
                tinycvirt_x86_vmread(F_VM_INSTRUCTION_ERROR, 0);
            return TINYCVIRT_E_STATE;
        }
        vcpu->launched = 1;
        vcpu->exits++;
        __tinycvirt_zero(&vcpu->exit, sizeof vcpu->exit);
        vcpu->exit.basic = (uint32_t)tinycvirt_x86_vmread(
            TINYCVIRT_X86_F_EXIT_REASON, 0) & 0xFFFF;
        vcpu->exit.reason = __tinycvirt_x86_decode_reason(vcpu->exit.basic);
        vcpu->exit.qualification = tinycvirt_x86_vmread(
            TINYCVIRT_X86_F_EXIT_QUAL, 0);
        vcpu->exit.guest_phys = tinycvirt_x86_vmread(
            TINYCVIRT_X86_F_GUEST_PHYS_ADDR, 0);
        vcpu->exit.guest_linear = tinycvirt_x86_vmread(
            TINYCVIRT_X86_F_GUEST_LINEAR_ADDR, 0);
        vcpu->exit.intr_info = (uint32_t)tinycvirt_x86_vmread(
            TINYCVIRT_X86_F_EXIT_INTR_INFO, 0);
        vcpu->exit.instr_len = (uint32_t)tinycvirt_x86_vmread(
            TINYCVIRT_X86_F_EXIT_INSTR_LEN, 0);
        if (vcpu->exit.reason == TINYCVIRT_EXIT_IO) {
            uint64_t q = vcpu->exit.qualification;
            vcpu->exit.io_size = (unsigned)(q & 7) + 1;
            vcpu->exit.io_is_in = (int)((q >> 3) & 1);
            vcpu->exit.io_is_string = (int)((q >> 4) & 1);
            vcpu->exit.io_port = (unsigned)(q >> 16) & 0xFFFF;
        }
        d = fn ? fn(vcpu, ctx) : TINYCVIRT_EXIT_FORWARD;
        if (d == TINYCVIRT_EXIT_TERMINATE)
            return TINYCVIRT_RUN_TERMINATED;
        if (d == TINYCVIRT_EXIT_FORWARD
            && tinycvirt_exit_forward(vcpu))
            return TINYCVIRT_RUN_TERMINATED;
    }
}

/* ---------------------------------------------------------------- */
/* layer 2                                                           */

int tinycvirt_guest_run(const struct tinycvirt_run_options *opts,
                            unsigned long *exits_out)
{
    struct tinycvirt_vm *vm;
    struct tinycvirt_vcpu *vcpu;
    unsigned long off, entry, stack;
    int rc;

    if (!opts || !opts->vm || !opts->vcpu)
        return TINYCVIRT_E_INVAL;
    vm = opts->vm;
    vcpu = opts->vcpu;
    if (!vm->created) {
        rc = tinycvirt_vm_create(vm, opts->vmxon_region,
                                     opts->ept_pool, opts->ept_pool_size);
        if (rc != TINYCVIRT_OK)
            return rc;
    }
    if ((opts->guest_base & 0xFFF) || (opts->ram_size & 0xFFF))
        return TINYCVIRT_E_INVAL;
    for (off = 0; off < opts->ram_size; off += 4096) {
        rc = tinycvirt_vm_map(vm, opts->guest_base + off,
                                  opts->guest_base + off,
                                  TINYCVIRT_S2_RWX
                                  | TINYCVIRT_S2_MT_WB);
        if (rc != TINYCVIRT_OK)
            return rc;
    }
    if (opts->image && opts->image_size)
        __tinycvirt_copy((void *)(unsigned long)opts->guest_base, opts->image,
               opts->image_size);
    if (!vcpu->created) {
        rc = tinycvirt_vcpu_create(vm, vcpu, opts->vmcs_page,
                                       opts->guest_cr3);
        if (rc != TINYCVIRT_OK)
            return rc;
    }
    if (opts->budget_ms)
        tinycvirt_x86_vcpu_set_budget(vcpu, opts->budget_ms);
    entry = opts->entry ? opts->entry : opts->guest_base;
    stack = opts->stack_top ? opts->stack_top
                            : opts->guest_base + opts->ram_size;
    tinycvirt_vcpu_reset(vcpu, entry, stack);
    /* Layer 2 runs the guest to a terminal outcome: a budget
     * yield (TINYCVIRT_RUN_YIELDED) is the layer-1 scheduling
     * signal, absorbed here by re-entry - the same re-entry a
     * single-flow caller performs.  PAUSED is not absorbed:
     * resumption after a pause is the caller's decision. */
    do
        rc = tinycvirt_vcpu_run(vcpu, opts->on_exit, opts->ctx);
    while (rc == TINYCVIRT_RUN_YIELDED);
    if (exits_out)
        *exits_out = vcpu->exits;
    return rc;
}
