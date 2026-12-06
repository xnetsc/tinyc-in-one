/* Payload: the long-mode launch exercise, driven through the
 * tinycvirt x86 layer from inside the kernel module.
 *
 * The exercise is the same six stages the flat harness
 * (tests/tinycplat/virtx86kvm.c) specifies - CPUID rewrite, IRQ
 * injection delivered through the guest IDT, exception injection,
 * an EPT violation mapped by the exit callback, a forwarded CPUID
 * with a post-forward rewrite, and termination - but the guest
 * here is code of this module, running in VMX non-root operation
 * on the host CPU, and the "device" it talks to is a mailbox page
 * at fixed guest addresses:
 *
 *   guest VA 0x600000  test page, absent from the EPT at first
 *   guest VA 0x601000  mailbox page (16 u64 slots)
 *   guest VA 0x602000  guest stack page, top at 0x603000
 *
 * The guest's page tables (built by carrier.c) translate those
 * VAs to the pages' physical addresses; the EPT maps the module's
 * own pages at their kernel addresses and the mailbox/stack pages
 * at their physical addresses. The guest code executes from its
 * module address, so it may call the module's tinycplat_cpuid -
 * and nothing else outside itself, the mailbox and its stack.
 *
 * Two views of the mailbox exist and are never mixed: guest code
 * uses the fixed guest VA (GMBOX); host code (the exit callback,
 * the stage checks) uses the page's host VA from the env block.
 */
#include <stdint.h>
#include <stddef.h>
#include "tinycvirt.h"
#include "carrier.h"
#include "evmcs_tlfs.h"

extern uint64_t plat_rdmsr(uint32_t msr);
extern void plat_wrmsr(uint32_t msr, uint64_t v);

struct evmcs_dtr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));
extern void plat_sgdt(struct evmcs_dtr *d);
extern uint16_t plat_read_cs(void);
extern uint16_t plat_read_ss(void);
extern uint16_t plat_read_ds(void);
extern uint16_t plat_read_es(void);
extern uint16_t plat_read_fs(void);
extern uint16_t plat_read_gs(void);

/* Host segment snapshot, taken before vm_create replaces the
 * GDT: the entry-refusal bisect can rebuild the guest segment
 * state from the host's own live descriptors instead of the
 * layer's synthesised flat set. */
static uint16_t snap_cs, snap_ss, snap_ds, snap_es, snap_fs, snap_gs;
static uint64_t snap_gdt_base, snap_fs_base, snap_gs_base;
static uint64_t snap_cr0, snap_cr4, snap_efer;
static uint16_t snap_gdt_limit;

static void seg_from_gdt(uint64_t gdt_base, uint16_t sel,
                         uint64_t *base, uint64_t *limit, uint64_t *ar)
{
    const uint32_t *d = (const uint32_t *)(unsigned long)
        (gdt_base + (uint64_t)(sel & ~7u));
    uint32_t d0 = d[0], d1 = d[1];
    uint64_t lim = (uint64_t)(d0 & 0xffff)
        | ((uint64_t)((d1 >> 16) & 0xf) << 16);
    *base = (uint64_t)(d0 >> 16) | ((uint64_t)(d1 & 0xff) << 16)
        | (uint64_t)(d1 & 0xff000000u);
    if ((d1 >> 23) & 1)
        lim = (lim << 12) | 0xfff;
    *limit = lim;
    *ar = (uint64_t)((d1 >> 8) & 0xff)
        | ((uint64_t)((d1 >> 20) & 0xf) << 12);
}
/* Milestone logging, implemented by carrier.c over vprintk. The
 * calls happen between layer operations, never inside the guest
 * and never inside the exit callback. */
extern void evmcs_log(const char *fmt, ...);

#define MSR_IA32_FS_BASE 0xC0000100u
#define MSR_IA32_GS_BASE 0xC0000101u
#define MSR_EFER 0xC0000080u

#define GUEST_TEST_VA   0x600000ul
#define GUEST_MBOX_VA   0x601000ul
#define GUEST_STACK_TOP 0x603000ul
#define TEST_MAGIC      0x1122334455667788ull
#define IRQ_VECTOR      48
#define GUARD           50000000ul

static volatile uint64_t *const GMBOX = (volatile uint64_t *)GUEST_MBOX_VA;

/* Host-view session state, set from the env block before the run. */
static volatile uint64_t *host_mbox;
static unsigned long host_test_pa;
static struct tinycvirt_x86_vm *vm;
static struct tinycvirt_x86_vcpu *vcpu;

/* Exit-storm circuit breakers: the exercise needs well under a
 * hundred exits. A mapping that silently did not take would
 * otherwise re-fault the same page forever, and an exit storm
 * would spin the session; both end as named stages instead. */
static int storm_stage;
static unsigned long mmio_last_gpa;
static unsigned long mmio_repeats;

/* Identity of the run's first exit, captured in the callback and
 * printed by the host side after the run: the difference between
 * "the guest's first fetch faulted" and "the guest ran and
 * failed a phase" is exactly this record. */
static int cap_done;
static unsigned long cap_basic, cap_qual, cap_gpa, cap_rip;
static int cap_reason;

/* ------------------------------------------------------------------ */
/* Guest side (VMX non-root; module text, guest tables, guest stack)   */
/* ------------------------------------------------------------------ */

static void guest_cpuid(uint32_t leaf, uint32_t sub,
                        uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d)
{
    tinycplat_cpuid(leaf, sub, a, b, c, d);
}

static void guest_fail(uint64_t code)
{
    uint32_t a, b, c, d;
    GMBOX[7] = code;
    guest_cpuid(0x400000FF, 0, &a, &b, &c, &d);
    for (;;) { }
}

static void guest_main(void)
{
    uint32_t a, b, c, d;
    unsigned long guard;

    /* Phase 1: a CPUID exit the callback rewrites. */
    guest_cpuid(0x40000001, 0x1111, &a, &b, &c, &d);
    if (a != 0x2222 || b != 0x3333)
        guest_fail(1);
    GMBOX[0] = a;

    /* Phase 2: the IRQ the callback injects is delivered through
     * the guest IDT (the carrier's vector-48 stub records it). */
    guest_cpuid(0x40000002, 0x2222, &a, &b, &c, &d);
    __asm__ volatile("sti");
    guard = GUARD;
    while (GMBOX[10] != IRQ_VECTOR && guard)
        guard--;
    __asm__ volatile("cli");
    if (GMBOX[10] != IRQ_VECTOR)
        guest_fail(2);
    GMBOX[1] = GMBOX[10];

    /* Phase 3: the #UD the callback injects is delivered through
     * the guest IDT (the carrier's vector-6 stub records it and
     * resumes after the injection point). */
    guest_cpuid(0x40000003, 0x3333, &a, &b, &c, &d);
    guard = GUARD;
    while (GMBOX[5] != 6 && guard)
        guard--;
    if (GMBOX[5] != 6 || GMBOX[6] != 6)
        guest_fail(3);
    GMBOX[2] = GMBOX[5];

    /* Phase 4: first touch of the test page faults out (EPT
     * violation); the callback maps the page and the write
     * re-executes. */
    *(volatile uint64_t *)GUEST_TEST_VA = TEST_MAGIC;
    if (*(volatile uint64_t *)GUEST_TEST_VA != TEST_MAGIC)
        guest_fail(4);

    /* Phase 5: the callback forwards the CPUID to the standard
     * answer, then rewrites RAX once more on the way back. */
    guest_cpuid(1, 0, &a, &b, &c, &d);
    if (a != 0x5555)
        guest_fail(5);
    GMBOX[3] = a;

    /* Phase 6: end of the exercise; the callback terminates. */
    guest_cpuid(0x40000006, 0x6666, &a, &b, &c, &d);
    guest_fail(6);
}

/* ------------------------------------------------------------------ */
/* Host side (VMX root; the layer's exit callback)                     */
/* ------------------------------------------------------------------ */

/* Protected-mode localization probe (bisect variant prot32):
 * when set, the callback treats the stub's first CPUID as the
 * success marker instead of running the phase machine. */
static int prot_mode;
static int prot_hit;

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_x86_vcpu *v,
                                            void *ctx)
{
    int fr;
    (void)ctx;
    if (!cap_done) {
        int st = 0;
        cap_done = 1;
        cap_basic = v->exit.basic;
        cap_reason = (int)v->exit.reason;
        cap_qual = v->exit.qualification;
        cap_gpa = v->exit.guest_phys;
        cap_rip = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_RIP, &st);
        if (st != 0)
            cap_rip = 0;
    }
    if (prot_mode && v->exit.reason == TINYCVIRT_EXIT_CPUID
        && v->regs.rax == 0x40000001) {
        prot_hit = 1;
        return TINYCVIRT_EXIT_TERMINATE;
    }
    if (v->exits > 100000) {
        storm_stage = 8;                /* exit storm */
        return TINYCVIRT_EXIT_TERMINATE;
    }
    if (v->exit.reason == TINYCVIRT_EXIT_MMIO) {
        if (v->exit.guest_phys == mmio_last_gpa) {
            if (++mmio_repeats > 1000) {
                storm_stage = 9;        /* the map did not take */
                return TINYCVIRT_EXIT_TERMINATE;
            }
        } else {
            mmio_last_gpa = v->exit.guest_phys;
            mmio_repeats = 0;
        }
        /* Phase 4: map the faulted page and re-execute. */
        if (v->exit.guest_phys != host_test_pa) {
            storm_stage = 10;           /* an unexpected EPT fault */
            return TINYCVIRT_EXIT_TERMINATE;
        }
        if (tinycvirt_x86_vm_map(vm, host_test_pa, host_test_pa,
                                 TINYCVIRT_X86_EPT_RWX
                                 | TINYCVIRT_X86_EPT_MT_WB) != TINYCVIRT_OK)
            return TINYCVIRT_EXIT_TERMINATE;
        return TINYCVIRT_EXIT_RESUME;
    }
    if (v->exit.reason != TINYCVIRT_EXIT_CPUID)
        return TINYCVIRT_EXIT_TERMINATE;
    switch (v->regs.rax) {
    case 0x40000001:                    /* phase 1 */
        if (v->regs.rcx != 0x1111)
            return TINYCVIRT_EXIT_TERMINATE;
        v->regs.rax = 0x2222;           /* the rewrite channel */
        v->regs.rbx = 0x3333;
        tinycvirt_x86_vcpu_advance_rip(v);
        return TINYCVIRT_EXIT_RESUME;
    case 0x40000002:                    /* phase 2 */
        if (v->regs.rcx != 0x2222)
            return TINYCVIRT_EXIT_TERMINATE;
        tinycvirt_x86_vcpu_inject_irq(v, IRQ_VECTOR);
        tinycvirt_x86_vcpu_advance_rip(v);
        return TINYCVIRT_EXIT_RESUME;
    case 0x40000003:                    /* phase 3 */
        if (v->regs.rcx != 0x3333)
            return TINYCVIRT_EXIT_TERMINATE;
        tinycvirt_x86_vcpu_inject_exception(v, 6, 0, 0);
        tinycvirt_x86_vcpu_advance_rip(v);
        return TINYCVIRT_EXIT_RESUME;
    case 1:                             /* phase 5 */
        fr = tinycvirt_x86_exit_forward(v);
        host_mbox[4] = v->regs.rcx;     /* the backend's answer */
        if (fr != 0)
            return TINYCVIRT_EXIT_TERMINATE;
        v->regs.rax = 0x5555;           /* the post-segment rewrite */
        return TINYCVIRT_EXIT_RESUME;
    case 0x40000006:                    /* phase 6 */
    case 0x400000FF:                    /* guest_fail */
        return TINYCVIRT_EXIT_TERMINATE;
    default:
        return TINYCVIRT_EXIT_TERMINATE;
    }
}

int evmcs_run_payload(struct evmcs_result *res,
                       const struct evmcs_env *env)
{
    const unsigned long *span_pas = (const unsigned long *)env->span_pas;
    struct tinycvirt_x86_vmx_caps caps;
    uint64_t fs_base, gs_base;
    unsigned long i;
    int rc;

    host_mbox = (volatile uint64_t *)env->mbox_host_va;
    host_test_pa = env->test_pa;
    vm = (struct tinycvirt_x86_vm *)env->arena_vm;
    vcpu = (struct tinycvirt_x86_vcpu *)env->arena_vcpu;

    rc = tinycvirt_x86_vmx_probe(&caps);
    res->probe_rc = rc;
    res->probe_supported = (rc == TINYCVIRT_OK && caps.supported) ? 1 : 0;
    if (!res->probe_supported) {
        res->stage = 1;
        res->rc = rc;
        return -1;
    }

    fs_base = plat_rdmsr(MSR_IA32_FS_BASE);
    gs_base = plat_rdmsr(MSR_IA32_GS_BASE);
    {
        struct evmcs_dtr g;
        plat_sgdt(&g);
        snap_gdt_base = g.base;
        snap_gdt_limit = g.limit;
        snap_cs = plat_read_cs();
        snap_ss = plat_read_ss();
        snap_ds = plat_read_ds();
        snap_es = plat_read_es();
        snap_fs = plat_read_fs();
        snap_gs = plat_read_gs();
        snap_fs_base = fs_base;
        snap_gs_base = gs_base;
        snap_cr0 = tinycplat_read_cr0();
        snap_cr4 = tinycplat_read_cr4();
        snap_efer = plat_rdmsr(MSR_EFER);
    }

    evmcs_log("tinycvirt-evmcs: vm_create begin\n");
    rc = tinycvirt_x86_vm_create(vm, (void *)env->arena_vmxon,
                                 (void *)env->arena_pool,
                                 env->arena_pool_size);
    /* vm_create's segment reload loaded flat data selectors into
     * FS/GS, which drops their MSR bases; the kernel's bases go
     * back before anything outside the layer can run. The window
     * is inside this call chain only, with interrupts off. */
    plat_wrmsr(MSR_IA32_FS_BASE, fs_base);
    plat_wrmsr(MSR_IA32_GS_BASE, gs_base);
    evmcs_log("tinycvirt-evmcs: vm_create rc=%d\n", rc);
    if (rc != TINYCVIRT_OK) {
        res->stage = 2;
        res->rc = rc;
        goto out;
    }

    /* The guest's tables are the host's own subtree, so the
     * guest-physical address of a module page is the page's real
     * physical address: the EPT identity-maps the module's pages
     * in the physical domain. */
    for (i = 0; i < env->span_pages; i++) {
        rc = tinycvirt_x86_vm_map(vm, span_pas[i], span_pas[i],
                                  TINYCVIRT_X86_EPT_RWX
                                  | TINYCVIRT_X86_EPT_MT_WB);
        if (rc != TINYCVIRT_OK) {
            res->stage = 3;
            res->rc = rc;
            goto out;
        }
    }
    rc = tinycvirt_x86_vm_map(vm, env->mbox_pa, env->mbox_pa,
                              TINYCVIRT_X86_EPT_RWX
                              | TINYCVIRT_X86_EPT_MT_WB);
    if (rc == TINYCVIRT_OK)
        rc = tinycvirt_x86_vm_map(vm, env->stack_pa, env->stack_pa,
                                  TINYCVIRT_X86_EPT_RWX
                                  | TINYCVIRT_X86_EPT_MT_WB);
    if (rc != TINYCVIRT_OK) {
        res->stage = 3;
        res->rc = rc;
        goto out;
    }
    /* The test page is mapped by the phase 4 callback, not here. */

    evmcs_log("tinycvirt-evmcs: span mapped pages=%lu\n", env->span_pages);
    rc = tinycvirt_x86_vcpu_create(vm, vcpu, (void *)env->arena_vmcs,
                                   env->guest_cr3);
    evmcs_log("tinycvirt-evmcs: vcpu_create rc=%d\n", rc);
    if (rc != TINYCVIRT_OK) {
        res->stage = 4;
        res->rc = rc;
        goto out;
    }
    tinycvirt_x86_vcpu_reset(vcpu, (unsigned long)guest_main,
                             GUEST_STACK_TOP);
    /* The host runs 5-level paging and the layer copies the host
     * CR4 into the guest, LA57 included; the guest tables the
     * carrier builds are 4-level, so the guest's paging mode is
     * set to match them. The CR4 mask the layer installs is 0 -
     * every CR4 bit is guest-owned, so this write is the guest's
     * effective CR4. */
    {
        int st = 0;
        uint64_t gcr4 = tinycvirt_x86_vmread(
            TINYCVIRT_X86_F_GUEST_CR4, &st);
        if (st == 0 && (gcr4 & (1ull << 12))) {
            tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR4,
                                  gcr4 & ~(1ull << 12));
            tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_CR4_SHADOW,
                                  gcr4 & ~(1ull << 12));
            evmcs_log("tinycvirt-evmcs: guest cr4 la57 cleared\n");
        }
    }
    /* The run: entry attempts against the enlightened VMCS.
     * The route A carrier's plain-VMCS bisect variants do not
     * carry over (several poke fields the eVMCS v1 surface does
     * not have), so the variants here work the eVMCS
     * presentation itself, one aspect at a time, from the
     * layer's own state (the vcpu is reset before each):
     *
     *   base    the layer's state exactly as set up;
     *   vpid    hv_vp_id stamped into the page before the
     *           first entry (the ops unit otherwise stamps it
     *           only after an exit, as KVM does);
     *   filter  the control bits the eVMCS v1 surface does not
     *           support cleared from the four control fields
     *           (KVM refuses or filters these when it presents
     *           a VMCS through eVMCS; the layer chose them
     *           against the provider's plain caps);
     *   prot32  route B's decisive control: a paging-off 32-bit
     *           protected-mode guest state instead of the
     *           IA-32e one.
     *
     * The first variant whose first exit is not the entry
     * failure runs the payload for real; the payload itself -
     * guest_main, the exit callback above and the mailbox
     * assertions below - is unchanged from the route A carrier. */
    {
        int dst = 0;
        evmcs_log("tinycvirt-evmcs: host cr0=0x%lx cs=0x%lx ss=0x%lx ds=0x%lx es=0x%lx fs=0x%lx gs=0x%lx tr=0x%lx fsb=0x%lx gsb=0x%lx sysesp=0x%lx syseip=0x%lx pat=0x%lx\n",
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_CR0, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_CS_SEL, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_SS_SEL, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_DS_SEL, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_ES_SEL, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_FS_SEL, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_GS_SEL, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_TR_SEL, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_FS_BASE, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_GS_BASE, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_SYSENTER_ESP, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_HOST_SYSENTER_EIP, &dst),
                   tinycvirt_x86_vmread(0x2C00, &dst));
        evmcs_log("tinycvirt-evmcs: page pin=0x%lx prim=0x%lx sec=0x%lx exit=0x%lx entry=0x%lx cr0=0x%lx cr3=0x%lx cr4=0x%lx sh0=0x%lx sh4=0x%lx efer=0x%lx csar=0x%lx eptp=0x%lx\n",
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_PIN_CONTROLS, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_CPU_CONTROLS, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_CPU_CONTROLS2, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_EXIT_CONTROLS, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_ENTRY_CONTROLS, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR0, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR3, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR4, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_CR0_SHADOW, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_CR4_SHADOW, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_EFER, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CS_AR, &dst),
                   tinycvirt_x86_vmread(TINYCVIRT_X86_F_EPT_POINTER, &dst));
    }
    {
        static const struct { const char *name; int mode; } variants[] = {
            { "base",   0 },
            { "vpid",   1 },
            { "filter", 2 },
            { "prot32", 3 },
        };
        unsigned int vi;
        int entered = 0;

        for (vi = 0; vi < sizeof(variants) / sizeof(variants[0]) && !entered; vi++) {
            struct hv_enlightened_vmcs *e =
                (struct hv_enlightened_vmcs *)(unsigned long)
                env->arena_vmcs;
            int st = 0;
            uint64_t c4;

            if (vi > 0) {
                tinycvirt_x86_vcpu_reset(vcpu, (unsigned long)guest_main,
                                         GUEST_STACK_TOP);
                c4 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR4, &st);
                if (c4 & (1ul << 12)) {
                    tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR4,
                                          c4 & ~(1ul << 12));
                    tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_CR4_SHADOW,
                                          c4 & ~(1ul << 12));
                }
            }
            if (variants[vi].mode == 1) {
                e->hv_vp_id = (uint32_t)plat_rdmsr(0x40000002u);
            }
            if (variants[vi].mode == 2) {
                static const struct {
                    unsigned long field, mask;
                } filt[] = {
                    { TINYCVIRT_X86_F_PIN_CONTROLS,       0xC0ul },
                    { TINYCVIRT_X86_F_CPU_CONTROLS,   0x20000ul },
                    { TINYCVIRT_X86_F_CPU_CONTROLS2, 0x2024701ul },
                    { TINYCVIRT_X86_F_EXIT_CONTROLS,      0x400000ul },
                };
                unsigned int fi;
                for (fi = 0; fi < sizeof(filt) / sizeof(filt[0]); fi++) {
                    uint64_t v = tinycvirt_x86_vmread(filt[fi].field, &st);
                    if (v & filt[fi].mask)
                        evmcs_log("tinycvirt-evmcs: filter field=0x%lx clears 0x%lx of 0x%lx\n",
                                  filt[fi].field, v & filt[fi].mask, v);
                    tinycvirt_x86_vmwrite(filt[fi].field,
                                          v & ~filt[fi].mask);
                }
            }
            if (variants[vi].mode == 3) {
                /* Route B's decisive control, carried over: a
                 * paging-off 32-bit protected-mode guest state
                 * (the stub lives in the test page and loops on
                 * one CPUID). If this enters while the IA-32e
                 * states are refused, the entry machinery -
                 * carrier, ops, enlightenment - is exonerated
                 * and the refusal is specific to the IA-32e
                 * guest state, in this presentation as in the
                 * plain one. */
                static const uint8_t stub32[] = {
                    0xB8, 0x01, 0x00, 0x00, 0x40,   /* mov eax, 0x40000001 */
                    0x0F, 0xA2,                     /* cpuid */
                    0xEB, 0xFC                      /* jmp cpuid */
                };
                uint8_t *dst = (uint8_t *)env->test_host_va;
                unsigned int bi;
                uint64_t ec2, ef, c0;
                for (bi = 0; bi < sizeof(stub32); bi++)
                    dst[bi] = stub32[bi];
                prot_mode = 1;
                prot_hit = 0;
                ec2 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_ENTRY_CONTROLS, &st);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_ENTRY_CONTROLS,
                                      ec2 & ~(1ul << 2));
                ef = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_EFER, &st);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_EFER,
                                      ef & ~((1ul << 8) | (1ul << 10)));
                c0 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR0, &st);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR0,
                                      c0 & ~(1ul << 31));
                c4 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR4, &st);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR4,
                                      c4 & ~((1ul << 5) | (1ul << 17)));
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR3, 0);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CS_AR, 0xC09B);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_SS_AR, 0xC093);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_DS_AR, 0xC093);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_ES_AR, 0xC093);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_FS_AR, 0xC093);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_GS_AR, 0xC093);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_RIP, env->test_pa);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_RSP,
                                      env->test_pa + 0x800);
            }
            storm_stage = 0;
            mmio_last_gpa = ~0ul;
            mmio_repeats = 0;
            cap_done = 0;
            {
                unsigned long exits_before = vcpu->exits;
                rc = tinycvirt_x86_vcpu_run(vcpu, on_exit, 0);
                res->exits = vcpu->exits;
                evmcs_log("tinycvirt-evmcs: variant=%s rc=%d exits=%lu first_basic=%lu first_rip=0x%lx\n",
                          variants[vi].name, rc,
                          res->exits - exits_before,
                          cap_done ? cap_basic : ~0ul,
                          cap_done ? cap_rip : 0);
            }
            prot_mode = 0;
            if (prot_hit) {
                evmcs_log("tinycvirt-evmcs: prot32 entered and exited on its cpuid - the enlightened entry machinery works; the refusal is specific to the IA-32e guest state\n");
                res->stage = 11;
                goto out;
            }
            if (cap_done && cap_basic != 33)
                entered = 1;
        }
        {
            const struct hv_enlightened_vmcs *e =
                (const struct hv_enlightened_vmcs *)(unsigned long)
                env->arena_vmcs;
            res->dump_reason = e->vm_exit_reason;
            res->dump_instr_err = e->vm_instruction_error;
            res->dump_rip = e->guest_rip;
            res->dump_clean = e->hv_clean_fields;
            res->dump_vp_id = e->hv_vp_id;
        }
        if (!entered) {
            res->stage = 7;
            goto out;
        }
        goto payload_done;
    }

payload_done:
    if (storm_stage && !res->stage) {
        res->stage = storm_stage;
        res->rc = rc;
    }
    for (i = 0; i < 16; i++)
        res->mbox[i] = host_mbox[i];
    res->test_word = *(volatile uint64_t *)env->test_host_va;
    if (rc != TINYCVIRT_RUN_TERMINATED) {
        res->stage = 5;
        res->rc = rc;
        goto out;
    }
    if (res->mbox[7] != 0) {
        res->stage = 6;                 /* guest_fail code */
        res->rc = (int)res->mbox[7];
        goto out;
    }
    if (!res->stage
        && (res->mbox[0] != 0x2222 || res->mbox[1] != IRQ_VECTOR
            || res->mbox[2] != 6 || res->mbox[3] != 0x5555
            || res->mbox[4] == 0 || res->test_word != TEST_MAGIC)) {
        res->stage = 7;                 /* a stage marker is wrong */
        res->rc = 0;
        goto out;
    }
    if (!res->stage)
        res->stage = 0;

out:
    tinycvirt_x86_vcpu_destroy(vcpu);
    tinycvirt_x86_vm_destroy(vm);
    return res->stage ? -1 : 0;
}

int evmcs_probe_only(struct evmcs_result *res)
{
    struct tinycvirt_x86_vmx_caps caps;
    int rc = tinycvirt_x86_vmx_probe(&caps);
    res->probe_rc = rc;
    res->probe_supported = (rc == TINYCVIRT_OK && caps.supported) ? 1 : 0;
    return res->probe_supported ? 0 : -1;
}
