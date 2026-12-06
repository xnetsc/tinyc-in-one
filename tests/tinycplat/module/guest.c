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

extern uint64_t plat_rdmsr(uint32_t msr);
extern void plat_wrmsr(uint32_t msr, uint64_t v);

struct routea_dtr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));
extern void plat_sgdt(struct routea_dtr *d);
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
extern void routea_log(const char *fmt, ...);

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

int routea_run_payload(struct routea_result *res,
                       const struct routea_env *env)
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
        struct routea_dtr g;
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

    routea_log("tinycvirt-mod: vm_create begin\n");
    rc = tinycvirt_x86_vm_create(vm, (void *)env->arena_vmxon,
                                 (void *)env->arena_pool,
                                 env->arena_pool_size);
    /* vm_create's segment reload loaded flat data selectors into
     * FS/GS, which drops their MSR bases; the kernel's bases go
     * back before anything outside the layer can run. The window
     * is inside this call chain only, with interrupts off. */
    plat_wrmsr(MSR_IA32_FS_BASE, fs_base);
    plat_wrmsr(MSR_IA32_GS_BASE, gs_base);
    routea_log("tinycvirt-mod: vm_create rc=%d\n", rc);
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

    routea_log("tinycvirt-mod: span mapped pages=%lu\n", env->span_pages);
    rc = tinycvirt_x86_vcpu_create(vm, vcpu, (void *)env->arena_vmcs,
                                   env->guest_cr3);
    routea_log("tinycvirt-mod: vcpu_create rc=%d\n", rc);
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
            routea_log("tinycvirt-mod: guest cr4 la57 cleared\n");
        }
    }
    /* Entry-refusal bisect: on this nested stack the first
     * VM-entry is refused (basic exit reason 33) before any
     * guest instruction runs.  The variants retry the entry
     * from the layer's own state (the vcpu is reset before
     * each) with one aspect changed at a time: the posted-
     * interrupt coupling in the control set, the VMCS link
     * pointer, the guest segments and GDTR rebuilt from the
     * host's live descriptors, the guest control registers
     * taken verbatim from the host, and a paging-off
     * protected-mode guest state.  The first variant whose
     * first exit is not the entry-failure reason runs the
     * payload for real. */
    {
        static const struct {
            const char *name;
            int hostseg;
            int hostcr;
            int prot;
            int posted;     /* 1 = ack-on-exit, 2 = + descriptor */
            int noposted;   /* clear pin-based posted-interrupts */
            int linkptr;    /* point the VMCS link at a real page */
        } variants[] = {
            { "base",       0, 0, 0, 0, 0, 0 },
            { "ackexit",    0, 0, 0, 1, 0, 0 },
            { "postedfull", 0, 0, 0, 2, 0, 0 },
            { "noposted",   0, 0, 0, 0, 1, 0 },
            { "linkptr",    0, 0, 0, 0, 0, 1 },
            { "hostseg",    1, 0, 0, 0, 0, 0 },
            { "hostcr",     0, 1, 0, 0, 0, 0 },
            { "hostall",    1, 1, 0, 0, 0, 0 },
            { "prot32",     0, 0, 1, 0, 0, 0 },
        };
        {
            int dst = 0;
            routea_log("tinycvirt-mod: host cr0=0x%lx cs=0x%lx ss=0x%lx ds=0x%lx es=0x%lx fs=0x%lx gs=0x%lx tr=0x%lx fsb=0x%lx gsb=0x%lx sysesp=0x%lx syseip=0x%lx pat=0x%lx\n",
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
        }
        /* The prot32 stub lives in the test page: 32-bit,
         * position-independent, register-only.  It is written
         * before the loop; the long-mode payload overwrites the
         * test word itself when it runs, so the bytes are inert
         * for the other variants. */
        {
            static const uint8_t stub32[] = {
                0xB8, 0x01, 0x00, 0x00, 0x40,   /* mov eax, 0x40000001 */
                0x0F, 0xA2,                     /* cpuid */
                0xEB, 0xFC                      /* jmp cpuid */
            };
            uint8_t *dst = (uint8_t *)env->test_host_va;
            unsigned int bi;
            for (bi = 0; bi < sizeof(stub32); bi++)
                dst[bi] = stub32[bi];
        }
        unsigned int vi;
        int entered = 0;
        for (vi = 0; vi < sizeof(variants) / sizeof(variants[0]) && !entered; vi++) {
            int src = 0;
            unsigned long c4;
            if (vi > 0) {
                tinycvirt_x86_vcpu_reset(vcpu, (unsigned long)guest_main,
                                         GUEST_STACK_TOP);
                c4 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR4, &src);
                if (c4 & (1ul << 12)) {
                    tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR4,
                                          c4 & ~(1ul << 12));
                    tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_CR4_SHADOW,
                                          c4 & ~(1ul << 12));
                }
            }
            if (variants[vi].hostseg) {
                static const struct {
                    uint16_t snap;
                    unsigned long sel_f, base_f, lim_f, ar_f;
                    int use_msr_base;
                    uint64_t msr_base;
                } segs[6] = {
                    { 0, TINYCVIRT_X86_F_GUEST_CS_SEL, TINYCVIRT_X86_F_GUEST_CS_BASE,
                      TINYCVIRT_X86_F_GUEST_CS_LIMIT, TINYCVIRT_X86_F_GUEST_CS_AR, 0, 0 },
                    { 0, TINYCVIRT_X86_F_GUEST_SS_SEL, TINYCVIRT_X86_F_GUEST_SS_BASE,
                      TINYCVIRT_X86_F_GUEST_SS_LIMIT, TINYCVIRT_X86_F_GUEST_SS_AR, 0, 0 },
                    { 0, TINYCVIRT_X86_F_GUEST_DS_SEL, TINYCVIRT_X86_F_GUEST_DS_BASE,
                      TINYCVIRT_X86_F_GUEST_DS_LIMIT, TINYCVIRT_X86_F_GUEST_DS_AR, 0, 0 },
                    { 0, TINYCVIRT_X86_F_GUEST_ES_SEL, TINYCVIRT_X86_F_GUEST_ES_BASE,
                      TINYCVIRT_X86_F_GUEST_ES_LIMIT, TINYCVIRT_X86_F_GUEST_ES_AR, 0, 0 },
                    { 0, TINYCVIRT_X86_F_GUEST_FS_SEL, TINYCVIRT_X86_F_GUEST_FS_BASE,
                      TINYCVIRT_X86_F_GUEST_FS_LIMIT, TINYCVIRT_X86_F_GUEST_FS_AR, 1, 0 },
                    { 0, TINYCVIRT_X86_F_GUEST_GS_SEL, TINYCVIRT_X86_F_GUEST_GS_BASE,
                      TINYCVIRT_X86_F_GUEST_GS_LIMIT, TINYCVIRT_X86_F_GUEST_GS_AR, 1, 0 },
                };
                uint16_t sels[6];
                uint64_t bases[6];
                unsigned int si;
                sels[0] = snap_cs; sels[1] = snap_ss; sels[2] = snap_ds;
                sels[3] = snap_es; sels[4] = snap_fs; sels[5] = snap_gs;
                bases[0] = 0; bases[1] = 0; bases[2] = 0; bases[3] = 0;
                bases[4] = snap_fs_base; bases[5] = snap_gs_base;
                for (si = 0; si < 6; si++) {
                    uint64_t base, lim, ar;
                    seg_from_gdt(snap_gdt_base, sels[si], &base, &lim, &ar);
                    if (segs[si].use_msr_base)
                        base = bases[si];
                    tinycvirt_x86_vmwrite(segs[si].sel_f, sels[si]);
                    tinycvirt_x86_vmwrite(segs[si].base_f, base);
                    tinycvirt_x86_vmwrite(segs[si].lim_f, lim);
                    tinycvirt_x86_vmwrite(segs[si].ar_f, ar);
                }
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_GDTR_BASE,
                                      snap_gdt_base);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_GDTR_LIMIT,
                                      snap_gdt_limit);
            }
            if (variants[vi].hostcr) {
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR0, snap_cr0);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR4,
                                      snap_cr4 & ~(1ul << 12));
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_CR4_SHADOW,
                                      snap_cr4 & ~(1ul << 12));
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_EFER, snap_efer);
            }
            if (variants[vi].linkptr) {
                uint8_t *lp = (uint8_t *)env->test_host_va;
                unsigned int zi;
                for (zi = 0; zi < 256; zi++)
                    lp[zi] = 0;
                tinycvirt_x86_vmwrite(0x2800, env->test_pa);
            }
            if (variants[vi].posted || variants[vi].noposted) {
                unsigned long pc, xc;
                int st3 = 0;
                pc = tinycvirt_x86_vmread(TINYCVIRT_X86_F_PIN_CONTROLS, &st3);
                xc = tinycvirt_x86_vmread(TINYCVIRT_X86_F_EXIT_CONTROLS, &st3);
                if (variants[vi].noposted)
                    tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_PIN_CONTROLS,
                                          pc & ~(1ul << 4));
                if (variants[vi].posted) {
                    tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_EXIT_CONTROLS,
                                          xc | (1ul << 15));
                    if (variants[vi].posted > 1) {
                        uint8_t *pd = (uint8_t *)env->test_host_va;
                        unsigned int zi;
                        for (zi = 0; zi < 256; zi++)
                            pd[zi] = 0;
                        tinycvirt_x86_vmwrite(0x2012, env->test_pa);
                        tinycvirt_x86_vmwrite(0x0002, 0xF0);
                    }
                }
            }
            prot_mode = 0;
            if (variants[vi].prot) {
                unsigned long ec2, ef, c0;
                int st2 = 0;
                {
                    static const uint8_t stub32[] = {
                        0xB8, 0x01, 0x00, 0x00, 0x40,
                        0x0F, 0xA2,
                        0xEB, 0xFC
                    };
                    uint8_t *dst = (uint8_t *)env->test_host_va;
                    unsigned int bi;
                    for (bi = 0; bi < sizeof(stub32); bi++)
                        dst[bi] = stub32[bi];
                }
                prot_mode = 1;
                prot_hit = 0;
                ec2 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_ENTRY_CONTROLS, &st2);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_ENTRY_CONTROLS,
                                      ec2 & ~(1ul << 2));
                ef = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_EFER, &st2);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_EFER,
                                      ef & ~((1ul << 8) | (1ul << 10)));
                c0 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR0, &st2);
                tinycvirt_x86_vmwrite(TINYCVIRT_X86_F_GUEST_CR0,
                                      c0 & ~(1ul << 31));
                c4 = tinycvirt_x86_vmread(TINYCVIRT_X86_F_GUEST_CR4, &st2);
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
                routea_log("tinycvirt-mod: bisect variant=%s rc=%d exits=%lu first_basic=%lu\n",
                           variants[vi].name, rc,
                           res->exits - exits_before,
                           cap_done ? cap_basic : ~0ul);
            }
            if (cap_done && cap_basic != 33)
                entered = 1;
        }
        if (prot_hit) {
            routea_log("tinycvirt-mod: prot32 entered and exited on its cpuid - entry works, the refusal is specific to the IA-32e state\n");
            res->stage = 11;
            goto out;
        }
        if (!entered) {
            res->stage = 7;
            goto out;
        }
        /* The winning variant already ran the payload to its
         * end; fall through to the mailbox checks with rc and
         * exits from that run. */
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

int routea_probe_only(struct routea_result *res)
{
    struct tinycvirt_x86_vmx_caps caps;
    int rc = tinycvirt_x86_vmx_probe(&caps);
    res->probe_rc = rc;
    res->probe_supported = (rc == TINYCVIRT_OK && caps.supported) ? 1 : 0;
    return res->probe_supported ? 0 : -1;
}
