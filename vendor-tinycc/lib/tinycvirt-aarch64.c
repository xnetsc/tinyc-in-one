/* tinycvirt aarch64: the EL2 hypervisor, the SMC surface
 * (caller side and monitor side), and the CCA call surface,
 * as C functions.
 *
 * Layer 1 is the complete translation of the EL2 operation
 * set: the system registers named one by one (in
 * tinycvirt-aarch64-ops.s), the stage-2 tables built as data
 * and armed through VTTBR/VTCR, guest entry behind the run
 * loop (the vector glue in tinycvirt-aarch64-vectors.s packs
 * exits into the vCPU object), and injection through the GIC
 * list registers and the guest's own EL1 exception registers.
 *
 * Layer 2 (guest_run) is built only from layer 1 and works on
 * the same vm / vcpu objects.
 *
 * Trap dispatch is the interception chain, the same shape as
 * the other architectures: the run loop decodes the trap into
 * vcpu->exit, the user's callback decides first, and a
 * FORWARD answer (or an explicit exit_forward call) routes
 * the trap - as edited - to the registered backend, or to the
 * built-in standard disposition named in a64_disposition().
 *
 * The SMC surface is two-sided by construction: the caller
 * side is smc_call / hvc_call and the PSCI / RMI / RSI helpers
 * over them; the monitor side is the dispatch core a monitor's
 * glue (round 142) calls with a packed frame, plus world
 * save / restore over the same frame type.
 */

#include "tinycvirt.h"
#include "tinycvirt-internal.h"


extern char __tinycvirt_a64_vectors[];
/* the platform layer's EL2-capable trap dispatcher
 * (tinycplat-internal.h, defined in tinycplat-aarch64.c) */
void __tinycplat_a64_dispatch(struct tinycplat_regs *frame, int kind);
/* the platform layer's DAIF accessors (tinycplat-aarch64-ops) */
uint64_t __tinycplat_daif_read(void);
void __tinycplat_daif_write(uint64_t v);

/* HCR_EL2 the run loop installs: AArch64 guest (RW), stage-2
 * on (VM), SET/WAY invalidation broadcast (SWIO), physical
 * IRQ/FIQ routed to EL2 (IMO/FMO) so they surface as exits
 * instead of reaching the guest directly, and guest SMC
 * trapped to EL2 (TSC) so the SMC surface this layer
 * advertises - PSCI above all - reaches the exit callback
 * instead of escaping to EL3. */
#define HCR_RUN ((1ull << 31) | (1ull << 19) | (1ull << 4) \
                 | (1ull << 3) | (1ull << 1) | (1ull << 0))
/* VTCR_EL2: T0SZ 24 (40-bit IPA), start at level 1, WB
 * walks, inner shareable, 4 KiB granule, 40-bit physical. */
#define VTCR_RUN (24 | (1 << 6) | (1 << 8) | (1 << 10) \
                  | (3 << 12) | (2 << 16) | (1ull << 31))
#define SPSR_EL1H_MASKED 0x3C5ull

int tinycvirt_supported(void)
{
    return tinycplat_current_el() == 8;   /* EL2 */
}

void tinycvirt_vectors_install(void)
{
    tinycvirt_a64_vbar_el2_write((uint64_t)(unsigned long)
                                 __tinycvirt_a64_vectors);
    tinycplat_isb();
}

/* ---------------------------------------------------------------- */
/* stage-2 tables: pure data operations                              */

int tinycvirt_s2_init(struct tinycvirt_s2 *s, void *pool_mem,
                          unsigned long pool_size, unsigned vmid)
{
    if (!s || !pool_mem)
        return TINYCVIRT_E_INVAL;
    tinycvirt_pool_init(&s->pool, pool_mem, pool_size);
    /* the level-1 root is two concatenated tables (the IPA
     * index at this level is 10 bits), 8 KiB aligned */
    s->root = (uint64_t *)tinycvirt_pool_alloc(&s->pool, 8192, 8192);
    if (!s->root)
        return TINYCVIRT_E_NOMEM;
    __tinycvirt_zero(s->root, 8192);
    s->vttbr = (uint64_t)(unsigned long)s->root
        | ((uint64_t)(vmid & 0xFF) << 48);
    return TINYCVIRT_OK;
}

static uint64_t s2_leaf(unsigned long pa, unsigned flags)
{
    uint64_t memattr = (flags & TINYCVIRT_S2_DEVICE) ? 0x0 : 0xF;
    uint64_t d = (pa & ~0xFFFull) | 0x3        /* valid page */
        | (memattr << 2)
        | (3 << 8)                             /* inner shareable */
        | (1 << 10);                           /* access flag */
    if (flags & TINYCVIRT_S2_R)
        d |= 1ull << 6;                        /* S2AP read */
    if (flags & TINYCVIRT_S2_W)
        d |= 1ull << 7;                        /* S2AP write */
    if (!(flags & TINYCVIRT_S2_X))
        d |= 1ull << 54;                       /* XN */
    return d;
}

static uint64_t *s2_walk(struct tinycvirt_s2 *s, unsigned long ipa,
                         int create)
{
    unsigned idx1 = (unsigned)(ipa >> 30) & 0x3FF;
    unsigned idx2 = (unsigned)(ipa >> 21) & 0x1FF;
    uint64_t ent = s->root[idx1];
    uint64_t *l2;
    if (!(ent & 1)) {
        if (!create)
            return 0;
        l2 = (uint64_t *)tinycvirt_pool_alloc(&s->pool, 4096, 4096);
        if (!l2)
            return 0;
        __tinycvirt_zero(l2, 4096);
        s->root[idx1] = (uint64_t)(unsigned long)l2 | 0x3;
    } else {
        l2 = (uint64_t *)(unsigned long)(ent & ~0xFFFull);
    }
    ent = l2[idx2];
    if (!(ent & 1)) {
        uint64_t *l3;
        if (!create)
            return 0;
        l3 = (uint64_t *)tinycvirt_pool_alloc(&s->pool, 4096, 4096);
        if (!l3)
            return 0;
        __tinycvirt_zero(l3, 4096);
        l2[idx2] = (uint64_t)(unsigned long)l3 | 0x3;
    } else if ((ent & 3) == 1) {
        return 0;   /* a block entry: this builder makes none */
    } else {
        l2 = (uint64_t *)(unsigned long)(ent & ~0xFFFull);
        return l2;
    }
    return (uint64_t *)(unsigned long)(l2[idx2] & ~0xFFFull);
}

int tinycvirt_s2_map(struct tinycvirt_s2 *s, unsigned long ipa,
                         unsigned long pa, unsigned flags)
{
    uint64_t *l3;
    if (!s || !s->root || (ipa & 0xFFF) || (pa & 0xFFF))
        return TINYCVIRT_E_INVAL;
    l3 = s2_walk(s, ipa, 1);
    if (!l3)
        return TINYCVIRT_E_NOMEM;
    l3[(ipa >> 12) & 0x1FF] = s2_leaf(pa, flags);
    return TINYCVIRT_OK;
}

int tinycvirt_s2_unmap(struct tinycvirt_s2 *s, unsigned long ipa)
{
    uint64_t *l3;
    if (!s || !s->root || (ipa & 0xFFF))
        return TINYCVIRT_E_INVAL;
    l3 = s2_walk(s, ipa, 0);
    if (!l3 || !(l3[(ipa >> 12) & 0x1FF] & 1))
        return TINYCVIRT_E_INVAL;
    l3[(ipa >> 12) & 0x1FF] = 0;
    return TINYCVIRT_OK;
}

int tinycvirt_s2_lookup(struct tinycvirt_s2 *s, unsigned long ipa,
                            unsigned long *pa, unsigned *flags)
{
    uint64_t *l3, ent;
    unsigned f = 0;
    if (!s || !s->root)
        return TINYCVIRT_E_INVAL;
    l3 = s2_walk(s, ipa, 0);
    if (!l3)
        return TINYCVIRT_E_INVAL;
    ent = l3[(ipa >> 12) & 0x1FF];
    if (!(ent & 1))
        return TINYCVIRT_E_INVAL;
    if ((ent >> 6) & 1)
        f |= TINYCVIRT_S2_R;
    if ((ent >> 7) & 1)
        f |= TINYCVIRT_S2_W;
    if (!((ent >> 54) & 1))
        f |= TINYCVIRT_S2_X;
    if (((ent >> 2) & 0xF) == 0x0)
        f |= TINYCVIRT_S2_DEVICE;
    if (pa)
        *pa = (ent & ~0xFFFull) | (ipa & 0xFFF);
    if (flags)
        *flags = f;
    return TINYCVIRT_OK;
}

/* ---------------------------------------------------------------- */
/* VM / vCPU lifecycle                                               */

int tinycvirt_vm_create(struct tinycvirt_vm *vm, void *s2_pool,
                            unsigned long s2_pool_size, unsigned vmid)
{
    int rc;
    if (!vm)
        return TINYCVIRT_E_INVAL;
    if (vm->created)
        return TINYCVIRT_E_STATE;
    if (!tinycvirt_supported())
        return TINYCVIRT_E_NODEV;
    rc = tinycvirt_s2_init(&vm->s2, s2_pool, s2_pool_size, vmid);
    if (rc != TINYCVIRT_OK)
        return rc;
    vm->vmid = vmid;
    /* the platform GIC map: the hypervisor interface sits
     * 0x30000 above the distributor base, the virtual CPU
     * interface 0x40000 above it.  The distributor base is
     * the platform state's, with the platform's own lazy
     * default applied the same way its accessors apply it. */
    if (!tinycplat_state.ctrl_base)
        tinycplat_state.ctrl_base = 0x08000000ul;
    vm->gich_base = tinycplat_state.ctrl_base + 0x30000ul;
    tinycvirt_vectors_install();
    vm->created = 1;
    return TINYCVIRT_OK;
}

void tinycvirt_vm_destroy(struct tinycvirt_vm *vm)
{
    if (!vm || !vm->created)
        return;
    tinycvirt_a64_hcr_el2_write(0);
    tinycvirt_a64_vttbr_el2_write(0);
    vm->created = 0;
}

int tinycvirt_vm_map(struct tinycvirt_vm *vm, unsigned long ipa,
                         unsigned long pa, unsigned flags)
{
    int rc;
    if (!vm || !vm->created)
        return TINYCVIRT_E_STATE;
    rc = tinycvirt_s2_map(&vm->s2, ipa, pa, flags);
    if (rc == TINYCVIRT_OK)
        tinycvirt_a64_tlbi_stage2_all();
    return rc;
}

int tinycvirt_vm_unmap(struct tinycvirt_vm *vm, unsigned long ipa)
{
    int rc;
    if (!vm || !vm->created)
        return TINYCVIRT_E_STATE;
    rc = tinycvirt_s2_unmap(&vm->s2, ipa);
    if (rc == TINYCVIRT_OK)
        tinycvirt_a64_tlbi_stage2_all();
    return rc;
}

int tinycvirt_vcpu_create(struct tinycvirt_vm *vm,
                              struct tinycvirt_vcpu *vcpu)
{
    if (!vm || !vcpu)
        return TINYCVIRT_E_INVAL;
    if (!vm->created || vcpu->created)
        return TINYCVIRT_E_STATE;
    __tinycvirt_zero(vcpu, sizeof *vcpu);
    vcpu->vm = vm;
    vcpu->created = 1;
    vcpu->budget_ms = TINYCVIRT_BUDGET_DEFAULT_MS;
    return TINYCVIRT_OK;
}

void tinycvirt_vcpu_destroy(struct tinycvirt_vcpu *vcpu)
{
    if (vcpu)
        vcpu->created = 0;
}

/* The EL1 configuration state of the CPU, snapshotted at
 * the first reset in the process and restored by every
 * reset.  The entry glue carries only the general
 * registers, SP_EL1, ELR and SPSR in the vCPU object; the
 * EL1 system registers live in the hardware.  A guest that
 * ran before leaves them holding its own configuration -
 * above all its translation regime: MMU on, its page
 * tables in TTBR0/TTBR1, its vector base.  A vCPU reset
 * after such a guest would otherwise be entered under the
 * dead guest's regime and fault in its first instructions,
 * long before it can program the registers itself.  The
 * first reset still sees the power-on state (every run in
 * this layer is preceded by a reset), so it is the honest
 * snapshot of the state a booting kernel is written for;
 * restoring it makes a reset mean the same thing for the
 * second guest as it did for the first. */
static int a64_el1_boot_saved;
static uint64_t a64_el1_boot[13];

static void a64_el1_boot_state(int restore)
{
    if (!restore) {
        a64_el1_boot[0]  = tinycvirt_a64_sctlr_el1_read();
        a64_el1_boot[1]  = tinycvirt_a64_tcr_el1_read();
        a64_el1_boot[2]  = tinycvirt_a64_ttbr0_el1_read();
        a64_el1_boot[3]  = tinycvirt_a64_ttbr1_el1_read();
        a64_el1_boot[4]  = tinycvirt_a64_mair_el1_read();
        a64_el1_boot[5]  = tinycvirt_a64_vbar_el1_read();
        a64_el1_boot[6]  = tinycvirt_a64_cpacr_el1_read();
        a64_el1_boot[7]  = tinycvirt_a64_contextidr_el1_read();
        a64_el1_boot[8]  = tinycvirt_a64_tpidr_el1_read();
        a64_el1_boot[9]  = tinycvirt_a64_sp_el0_read();
        a64_el1_boot[10] = tinycvirt_a64_mdscr_el1_read();
        a64_el1_boot[11] = tinycvirt_a64_cntv_ctl_el0_read();
        a64_el1_boot[12] = tinycvirt_a64_cntp_ctl_el0_read();
        a64_el1_boot_saved = 1;
        return;
    }
    tinycvirt_a64_sctlr_el1_write(a64_el1_boot[0]);
    tinycvirt_a64_tcr_el1_write(a64_el1_boot[1]);
    tinycvirt_a64_ttbr0_el1_write(a64_el1_boot[2]);
    tinycvirt_a64_ttbr1_el1_write(a64_el1_boot[3]);
    tinycvirt_a64_mair_el1_write(a64_el1_boot[4]);
    tinycvirt_a64_vbar_el1_write(a64_el1_boot[5]);
    tinycvirt_a64_cpacr_el1_write(a64_el1_boot[6]);
    tinycvirt_a64_contextidr_el1_write(a64_el1_boot[7]);
    tinycvirt_a64_tpidr_el1_write(a64_el1_boot[8]);
    tinycvirt_a64_sp_el0_write(a64_el1_boot[9]);
    tinycvirt_a64_mdscr_el1_write(a64_el1_boot[10]);
    tinycvirt_a64_cntv_ctl_el0_write(a64_el1_boot[11]);
    tinycvirt_a64_cntp_ctl_el0_write(a64_el1_boot[12]);
    tinycplat_isb();
}

void tinycvirt_vcpu_reset(struct tinycvirt_vcpu *vcpu,
                              unsigned long entry, unsigned long stack_top)
{
    int i;
    if (!vcpu || !vcpu->created)
        return;
    for (i = 0; i < 31; i++)
        vcpu->regs.x[i] = 0;
    vcpu->regs.sp = stack_top;
    vcpu->regs.pc = entry;
    vcpu->regs.spsr = SPSR_EL1H_MASKED;   /* EL1h, DAIF masked */
    vcpu->entry_point = entry;
    vcpu->entry_stack = stack_top;
    vcpu->terminate = 0;
    vcpu->pause = 0;
    vcpu->inject_exc_pending = 0;
    if (!a64_el1_boot_saved)
        a64_el1_boot_state(0);
    a64_el1_boot_state(1);
    /* The virtual CPU interface is the vCPU's other half,
     * and it lives in the hardware the same way: a previous
     * guest leaves its list registers holding copies in
     * flight, its active priorities in the AP registers and
     * the interface enabled.  A new guest's first timer
     * interrupt then meets a poisoned interface - an active
     * priority it never raised blocks delivery, a list
     * register still marked active is never presented
     * again - and the guest stalls before it can program
     * the interface itself.  A reset vCPU's interface is an
     * empty, disabled one, as at power-on. */
    if (vcpu->vm && vcpu->vm->gich_base) {
        unsigned long gich = vcpu->vm->gich_base;
        unsigned n, nlrs = (tinycplat_mmio_read32(
            gich + TINYCVIRT_A64_GICH_VTR) & 0x3F) + 1;
        tinycplat_mmio_write32(gich + TINYCVIRT_A64_GICH_HCR, 0);
        for (n = 0; n < nlrs && n < 32; n++)
            tinycplat_mmio_write32(
                gich + TINYCVIRT_A64_GICH_LR0 + 4 * n, 0);
        for (n = 0; n < 4; n++) {
            tinycplat_mmio_write32(
                gich + TINYCVIRT_A64_GICH_AP0R0 + 4 * n, 0);
            tinycplat_mmio_write32(
                gich + TINYCVIRT_A64_GICH_AP1R0 + 4 * n, 0);
        }
        tinycplat_mmio_write32(gich + TINYCVIRT_A64_GICH_VMCR, 0);
    }
}

uint64_t tinycvirt_vcpu_get_reg(struct tinycvirt_vcpu *vcpu, int reg)
{
    if (reg >= 0 && reg < 31)
        return vcpu->regs.x[reg];
    if (reg == TINYCVIRT_REG_SP)
        return vcpu->regs.sp;
    if (reg == TINYCVIRT_REG_PC)
        return vcpu->regs.pc;
    if (reg == TINYCVIRT_REG_SPSR)
        return vcpu->regs.spsr;
    return 0;
}

void tinycvirt_vcpu_set_reg(struct tinycvirt_vcpu *vcpu, int reg,
                                uint64_t value)
{
    if (reg >= 0 && reg < 31)
        vcpu->regs.x[reg] = value;
    else if (reg == TINYCVIRT_REG_SP)
        vcpu->regs.sp = value;
    else if (reg == TINYCVIRT_REG_PC)
        vcpu->regs.pc = value;
    else if (reg == TINYCVIRT_REG_SPSR)
        vcpu->regs.spsr = value;
}

void tinycvirt_vcpu_terminate(struct tinycvirt_vcpu *vcpu)
{
    vcpu->terminate = 1;
}

void tinycvirt_vcpu_pause(struct tinycvirt_vcpu *vcpu)
{
    vcpu->pause = 1;
}

void tinycvirt_a64_vcpu_yield(struct tinycvirt_vcpu *vcpu)
{
    vcpu->yield = 1;
}

void tinycvirt_a64_vcpu_yield_arm(struct tinycvirt_vcpu *vcpu)
{
    /* Nothing to arm: HCR_EL2 routes physical IRQs to EL2, so a
     * physical interrupt is already an exit (tinycvirt.h). */
    (void)vcpu;
}

void tinycvirt_a64_vcpu_set_budget(struct tinycvirt_vcpu *vcpu,
                                   unsigned budget_ms)
{
    vcpu->budget_ms = budget_ms;
}

/* ---------------------------------------------------------------- */
/* injection                                                         */

int tinycvirt_vcpu_inject_irq(struct tinycvirt_vcpu *vcpu,
                                  unsigned intid, unsigned priority)
{
    unsigned long gich;
    uint32_t elrsr, nlrs, n;
    if (!vcpu->vm || !vcpu->vm->gich_base)
        return TINYCVIRT_E_STATE;
    gich = vcpu->vm->gich_base;
    /* the virtual CPU interface presents list-register
     * interrupts once its priority mask lets them through:
     * VMCR priority mask fully open, group 1 enabled, the
     * group-1 acknowledge control on (without VMAckCtl the
     * guest's IAR read hides group-1 entries behind the
     * 1022 "wrong group" spurious value, so a presented
     * interrupt could never be acknowledged and its list
     * entry would re-assert forever), and the hypervisor
     * interface itself on */
    tinycplat_mmio_write32(gich + TINYCVIRT_A64_GICH_VMCR,
                           0xFFu << 24 | (1u << 2) | (1u << 1));
    tinycplat_mmio_write32(gich + TINYCVIRT_A64_GICH_HCR,
                           tinycplat_mmio_read32(
                               gich + TINYCVIRT_A64_GICH_HCR) | 1u);
    nlrs = (tinycplat_mmio_read32(gich + TINYCVIRT_A64_GICH_VTR)
            & 0x3F) + 1;
    elrsr = tinycplat_mmio_read32(gich + TINYCVIRT_A64_GICH_ELRSR0);
    for (n = 0; n < nlrs && n < 32; n++) {
        if ((elrsr >> n) & 1) {
            /* GICH_LR fields: VirtualID [9:0], Priority
             * [27:23], State [29:28] (1 = pending), Grp1
             * [30].  An earlier encoding put group at 29
             * and pending at 30, which lands as State =
             * active with Grp1 set by the other bit: the
             * interrupt sat in the LR as already-active and
             * was never presented to the guest. */
            uint32_t lr = (intid & 0x3FF)
                | (((priority >> 3) & 0x1F) << 23)
                | (1u << 28)           /* state: pending */
                | (1u << 30);          /* group 1 */
            tinycplat_mmio_write32(gich + TINYCVIRT_A64_GICH_LR0
                                   + 4 * n, lr);
            return TINYCVIRT_OK;
        }
    }
    return TINYCVIRT_E_STATE;           /* no list register free */
}

void tinycvirt_a64_vcpu_inject_irq_pending(struct tinycvirt_vcpu *vcpu,
                                           int on)
{
    uint64_t hcr = tinycvirt_a64_hcr_el2_read();
    (void)vcpu;
    if (on)
        hcr |= 1ull << 7;               /* VI */
    else
        hcr &= ~(1ull << 7);
    tinycvirt_a64_hcr_el2_write(hcr);
}

void tinycvirt_vcpu_inject_exception(struct tinycvirt_vcpu *vcpu,
                                         unsigned ec, uint64_t iss,
                                         uint64_t far,
                                         unsigned long continuation)
{
    vcpu->inject_esr = ((uint64_t)(ec & 0x3F) << 26) | (iss & 0x1FFFFFF);
    vcpu->inject_far = far;
    vcpu->inject_continuation = continuation;
    vcpu->inject_exc_pending = 1;
}

/* Stage a pending exception into the guest's EL1 registers:
 * the next entry lands on the guest's own current-EL
 * synchronous vector (VBAR_EL1 + 0x200) with ELR_EL1 naming
 * the continuation the guest's handler returns to. */
static void a64_stage_exception(struct tinycvirt_vcpu *vcpu)
{
    uint64_t vbar = tinycplat_vbar_el1_read();
    tinycvirt_a64_elr_el1_write(vcpu->inject_continuation);
    tinycvirt_a64_spsr_el1_write(SPSR_EL1H_MASKED);
    tinycvirt_a64_esr_el1_write(vcpu->inject_esr);
    tinycvirt_a64_far_el1_write(vcpu->inject_far);
    vcpu->regs.pc = vbar + 0x200;
    vcpu->regs.spsr = SPSR_EL1H_MASKED;
    vcpu->inject_exc_pending = 0;
}

/* ---------------------------------------------------------------- */
/* the interception chain: backend and standard disposition          */

static tinycvirt_exit_handler a64_backend_fn;
static void *a64_backend_ctx;

void tinycvirt_exit_backend_register(tinycvirt_exit_handler fn,
                                         void *ctx)
{
    a64_backend_fn = fn;
    a64_backend_ctx = ctx;
}

/* The built-in standard disposition, named per reason:
 *   HYPERCALL - result register set to -1, resume (ELR_EL2
 *     already names the instruction after the HVC)
 *   INTERRUPT - the physical interrupt is the host's: resume
 *   MMIO / EXCEPTION / HLT / unknown - the guest stops:
 *     there is no device model behind a stage-2 fault here.
 * The verdict is returned, never forced: a callback that
 * forwarded explicitly may inspect the state the disposition
 * left in the vCPU and still answer RESUME. */
static int a64_disposition(struct tinycvirt_vcpu *vcpu)
{
    switch (vcpu->exit.reason) {
    case TINYCVIRT_EXIT_HYPERCALL:
        vcpu->regs.x[0] = ~0ull;
        return 0;
    case TINYCVIRT_EXIT_INTERRUPT: {
        /* A physical interrupt that surfaced as an exit is
         * consumed by the platform layer's interrupt world -
         * acknowledge, dispatch to its registered handler,
         * end of interrupt - before the guest resumes.  Left
         * unacknowledged, the level-held line re-exits on the
         * next entry and the guest makes no progress.  The
         * captured guest state is rebuilt in the platform's
         * frame shape for the dispatch, and the exit's kind
         * carries the platform's IRQ/FIQ numbering. */
        struct tinycplat_regs frame;
        int i;
        for (i = 0; i < 31; i++)
            frame.x[i] = vcpu->regs.x[i];
        frame.sp = vcpu->regs.sp;
        frame.elr = vcpu->regs.pc;
        frame.spsr = vcpu->regs.spsr;
        frame.esr = vcpu->exit.esr;
        frame.far = vcpu->exit.far;
        __tinycplat_a64_dispatch(&frame, (int)vcpu->exit.kind_raw);
        return 0;
    }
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
    if (a64_backend_fn) {
        d = a64_backend_fn(vcpu, a64_backend_ctx);
        if (d == TINYCVIRT_EXIT_RESUME)
            return 0;
        if (d == TINYCVIRT_EXIT_TERMINATE)
            return 1;
    }
    return a64_disposition(vcpu);
}

/* ---------------------------------------------------------------- */
/* the run loop                                                      */

static void a64_decode_exit(struct tinycvirt_vcpu *vcpu)
{
    uint64_t esr = vcpu->exit.esr;
    unsigned ec = (unsigned)(esr >> 26) & 0x3F;
    vcpu->exit.ec = ec;
    vcpu->exit.imm = (unsigned)(esr & 0xFFFF);
    vcpu->exit.forwarded = 0;
    if (vcpu->exit.kind_raw == 1 || vcpu->exit.kind_raw == 2) {
        vcpu->exit.reason = TINYCVIRT_EXIT_INTERRUPT;
        return;
    }
    if (vcpu->exit.kind_raw == 3) {
        vcpu->exit.reason = TINYCVIRT_EXIT_EXCEPTION;   /* SError */
        return;
    }
    switch (ec) {
    case 0x16:                            /* HVC from AArch64 */
    case 0x17:                            /* SMC from AArch64 */
    case 0x15:                            /* SVC from AArch64 */
        vcpu->exit.reason = TINYCVIRT_EXIT_HYPERCALL;
        break;
    case 0x20:                            /* instruction abort, lower */
    case 0x24:                            /* data abort, lower: stage-2 */
        vcpu->exit.reason = TINYCVIRT_EXIT_MMIO;
        break;
    case 0x01:                            /* WFI / WFE trapped */
        vcpu->exit.reason = TINYCVIRT_EXIT_HLT;
        break;
    default:
        vcpu->exit.reason = TINYCVIRT_EXIT_EXCEPTION;
        break;
    }
}

int tinycvirt_vcpu_run(struct tinycvirt_vcpu *vcpu,
                           tinycvirt_exit_handler fn, void *ctx)
{
    enum tinycvirt_exit_decision d;
    uint64_t host_daif;
    if (!vcpu || !vcpu->created || !vcpu->vm || !vcpu->vm->created)
        return TINYCVIRT_E_STATE;
    host_daif = __tinycplat_daif_read();
    tinycvirt_a64_vtcr_el2_write(VTCR_RUN);
    tinycvirt_a64_vttbr_el2_write(vcpu->vm->s2.vttbr);
    tinycvirt_a64_hcr_el2_write(HCR_RUN);
    tinycplat_isb();
    vcpu->budget_base = tinycplat_cntpct();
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
         * the CPU's own counter (tinycvirt.h) */
        if (vcpu->budget_ms && !vcpu->yield
            && tinycplat_cntpct() - vcpu->budget_base
               >= (uint64_t)vcpu->budget_ms
                  * (tinycplat_cntfrq() / 1000))
            vcpu->yield = 1;
        if (vcpu->yield) {
            vcpu->yield = 0;
            return TINYCVIRT_RUN_YIELDED;
        }
        if (vcpu->inject_exc_pending)
            a64_stage_exception(vcpu);
        __tinycvirt_a64_enter(vcpu);
        /* Exception entry to EL2 masked DAIF, and the exit
         * glue returns to this loop without an ERET, so the
         * caller's own mask state is restored explicitly:
         * the loop, its exit callback and the code after
         * run() all execute with the caller's interrupt
         * state, exactly as if the guest had never run. */
        __tinycplat_daif_write(host_daif);
        vcpu->exits++;
        a64_decode_exit(vcpu);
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
        rc = tinycvirt_vm_create(vm, opts->s2_pool, opts->s2_pool_size,
                                     opts->vmid ? opts->vmid : 1);
        if (rc != TINYCVIRT_OK)
            return rc;
    }
    if ((opts->guest_base & 0xFFF) || (opts->ram_size & 0xFFF))
        return TINYCVIRT_E_INVAL;
    for (off = 0; off < opts->ram_size; off += 4096) {
        rc = tinycvirt_vm_map(vm, opts->guest_base + off,
                                  opts->guest_base + off,
                                  TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return rc;
    }
    if (opts->image && opts->image_size)
        __tinycvirt_copy((void *)(unsigned long)opts->guest_base, opts->image,
               opts->image_size);
    if (!vcpu->created) {
        rc = tinycvirt_vcpu_create(vm, vcpu);
        if (rc != TINYCVIRT_OK)
            return rc;
    }
    if (opts->budget_ms)
        tinycvirt_a64_vcpu_set_budget(vcpu, opts->budget_ms);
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

/* ---------------------------------------------------------------- */
/* the hypervisor's own traps (vector glue hooks)                    */

void __tinycvirt_a64_host_irq(struct tinycplat_regs *frame, int kind)
{
    /* A physical IRQ or FIQ taken at EL2 outside a guest exit
     * belongs to the platform layer's interrupt world (its
     * armed timer, its registered lines): the frame the
     * vector built is the platform's own frame shape, so the
     * platform dispatcher consumes it - acknowledge, dispatch
     * to the registered handler, end of interrupt.  Leaving
     * such an interrupt unacknowledged would re-trap on the
     * same instruction forever, since the line is level-held
     * until the platform's handler retires it. */
    __tinycplat_a64_dispatch(frame, kind);
}

void __tinycvirt_a64_host_fault(struct tinycplat_regs *frame, int kind)
{
    tinycplat_puts("TINYCVIRT-A64 HOST FAULT kind=");
    tinycplat_print_hex((uint64_t)kind);
    tinycplat_puts(" esr=");
    tinycplat_print_hex(frame->esr);
    tinycplat_puts(" elr=");
    tinycplat_print_hex(frame->elr);
    tinycplat_puts(" far=");
    tinycplat_print_hex(frame->far);
    tinycplat_puts("\n");
    for (;;)
        tinycplat_cpu_halt();
}

/* ---------------------------------------------------------------- */
/* SMC: dispatch core, world save / restore, FID decoding            */

static tinycvirt_a64_smc_handler smc_handler_fn;
static void *smc_handler_ctx;

void tinycvirt_a64_smc_handler_register(tinycvirt_a64_smc_handler fn,
                                        void *ctx)
{
    smc_handler_fn = fn;
    smc_handler_ctx = ctx;
}

enum tinycvirt_a64_smc_action tinycvirt_a64_smc_dispatch(
    struct tinycvirt_a64_smc_frame *frame)
{
    if (!smc_handler_fn) {
        frame->x[0] = TINYCVIRT_A64_SMC_UNK;
        return TINYCVIRT_A64_SMC_RESUME;
    }
    return smc_handler_fn(frame, smc_handler_ctx);
}

void tinycvirt_a64_world_save(struct tinycvirt_a64_world_ctx *w,
                              const struct tinycvirt_a64_smc_frame *f)
{
    __tinycvirt_copy(&w->frame, f, sizeof w->frame);
    w->valid = 1;
}

void tinycvirt_a64_world_restore(const struct tinycvirt_a64_world_ctx *w,
                                 struct tinycvirt_a64_smc_frame *f)
{
    __tinycvirt_copy(f, &w->frame, sizeof *f);
}

uint32_t tinycvirt_a64_smc_fid(const struct tinycvirt_a64_smc_frame *f)
{
    return (uint32_t)f->x[0];
}

int tinycvirt_a64_smc_fid_is_64(uint32_t fid)
{
    return (int)((fid >> 30) & 1);
}

unsigned tinycvirt_a64_smc_fid_owner(uint32_t fid)
{
    return (fid >> 24) & 0x3F;            /* the OEN field */
}

unsigned tinycvirt_a64_smc_fid_number(uint32_t fid)
{
    return fid & 0xFFFF;
}

/* ---------------------------------------------------------------- */
/* PSCI / CCA named calls over the SMC / HVC transports              */

uint64_t tinycvirt_a64_psci_version(void)
{
    struct tinycvirt_a64_smc_args a;
    __tinycvirt_zero(&a, sizeof a);
    a.x[0] = TINYCVIRT_A64_PSCI_VERSION;
    tinycvirt_a64_smc_call(&a);
    return a.x[0];
}

uint64_t tinycvirt_a64_rmi_version(void)
{
    struct tinycvirt_a64_smc_args a;
    __tinycvirt_zero(&a, sizeof a);
    a.x[0] = TINYCVIRT_A64_RMI_VERSION;
    tinycvirt_a64_smc_call(&a);
    return a.x[0];
}

uint64_t tinycvirt_a64_rsi_version(void)
{
    struct tinycvirt_a64_smc_args a;
    __tinycvirt_zero(&a, sizeof a);
    a.x[0] = TINYCVIRT_A64_RSI_VERSION;
    tinycvirt_a64_hvc_call(&a);
    return a.x[0];
}
