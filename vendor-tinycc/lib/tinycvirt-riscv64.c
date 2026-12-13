/* tinycvirt riscv64: the H extension (an HS-mode
 * hypervisor), the SBI call surface, and CoVE riding it, as
 * C functions.
 *
 * Layer 1 is the complete translation of the H operation
 * set: the S/HS/VS CSR files named one by one (in
 * tinycvirt-riscv64-ops.s), the G-stage tables (Sv39x4)
 * built as data and armed through hgatp, guest entry behind
 * the run loop (the trap glue in tinycvirt-riscv64-trap.s
 * packs exits into the vCPU object), and injection through
 * hvip and the guest's own VS exception registers.
 *
 * Layer 2 (guest_run) is built only from layer 1 and works
 * on the same vm / vcpu objects.
 *
 * Trap dispatch is the interception chain, the same shape as
 * the other architectures: the run loop decodes the trap
 * into vcpu->exit, the user's callback decides first, and a
 * FORWARD answer (or an explicit exit_forward call) routes
 * the trap - as edited - to the registered backend, or to
 * the built-in standard disposition named in rv_disposition().
 */

#include "tinycvirt.h"
#include "tinycvirt-internal.h"

/* The CLINT timebase the platform layer's timer also runs
 * on (tinycplat-riscv64.c's RV_CLINT_HZ); the run budget is
 * measured against the CLINT mtime. */
#define RV_CLINT_HZ 10000000ul

extern char __tinycvirt_rv_trap[];

int tinycvirt_supported(void)
{
    /* The seat decides first: on a peer seat the boot
     * handoff carries a peer descriptor - the service
     * beside this program is not its guest, and no
     * hypervisor seat is offered to it, whatever mode the
     * hart was entered in (the aarch64 seat answers the
     * same question with its exception level; this seat's
     * stub enters the flat side in M-mode, so no mode probe
     * can answer it).  Without a peer descriptor, reaching
     * HS at all is the boot contract and the hstatus read
     * is the probe - without the H extension it would not
     * return. */
    const struct tinycplat_bootinfo *bi = tinycplat_bootinfo();

    if (bi && bi->peer_desc)
        return 0;
    (void)tinycvirt_rv_hstatus_read();
    return 1;
}

void tinycvirt_vectors_install(void)
{
    tinycvirt_rv_stvec_write((uint64_t)(unsigned long)__tinycvirt_rv_trap);
}

/* ---------------------------------------------------------------- */
/* G-stage tables (Sv39x4): pure data operations                     */

#define G_PTE_V 0x1ull
/* The U bit is set in every leaf.  The stage-2 permission
 * check runs at the guest access's own privilege, and a
 * leaf without U fails that check outright on the walkers
 * this library runs against (measured on QEMU 8.2, whose
 * stage-2 walk presents the access as U-mode: a U=0 leaf
 * is rejected before its RWX bits are consulted).  KVM's
 * G-stage leaves carry U for the same reason.  VU-mode
 * reachability stays gated by the VS stage above this
 * one, so U here does not widen what a guest can reach.
 * Pointer entries must NOT carry U (walkers reject it
 * there); g_walk builds those with G_PTE_V only. */
#define G_LEAF( hpa, flags) \
    (((hpa) >> 12 << 10) | G_PTE_V \
     | ((flags) & TINYCVIRT_S2_R ? 0x2 : 0) \
     | ((flags) & TINYCVIRT_S2_W ? 0x4 : 0) \
     | ((flags) & TINYCVIRT_S2_X ? 0x8 : 0) \
     | (1ull << 4)                      /* U */ \
     | (1ull << 6) | (1ull << 7))       /* accessed + dirty */

int tinycvirt_s2_init(struct tinycvirt_s2 *g, void *pool_mem,
                        unsigned long pool_size)
{
    if (!g || !pool_mem)
        return TINYCVIRT_E_INVAL;
    tinycvirt_pool_init(&g->pool, pool_mem, pool_size);
    /* the Sv39x4 root is four pages (4096 entries) */
    g->root = (uint64_t *)tinycvirt_pool_alloc(&g->pool, 16384, 16384);
    if (!g->root)
        return TINYCVIRT_E_NOMEM;
    __tinycvirt_zero(g->root, 16384);
    g->hgatp = (8ull << 60)             /* MODE = Sv39x4 */
        | ((uint64_t)(unsigned long)g->root >> 12);
    return TINYCVIRT_OK;
}

static uint64_t *g_walk(struct tinycvirt_s2 *g, unsigned long gpa,
                        int create)
{
    unsigned idx2 = (unsigned)(gpa >> 30) & 0x7FF;
    unsigned idx1 = (unsigned)(gpa >> 21) & 0x1FF;
    uint64_t ent = g->root[idx2];
    uint64_t *l1, *l0;
    if (!(ent & G_PTE_V)) {
        if (!create)
            return 0;
        l1 = (uint64_t *)tinycvirt_pool_alloc(&g->pool, 4096, 4096);
        if (!l1)
            return 0;
        __tinycvirt_zero(l1, 4096);
        g->root[idx2] = ((uint64_t)(unsigned long)l1 >> 12 << 10) | G_PTE_V;
    } else {
        l1 = (uint64_t *)(unsigned long)((ent >> 10) << 12);
    }
    ent = l1[idx1];
    if (!(ent & G_PTE_V)) {
        if (!create)
            return 0;
        l0 = (uint64_t *)tinycvirt_pool_alloc(&g->pool, 4096, 4096);
        if (!l0)
            return 0;
        __tinycvirt_zero(l0, 4096);
        l1[idx1] = ((uint64_t)(unsigned long)l0 >> 12 << 10) | G_PTE_V;
    } else if (ent & 0xE) {
        return 0;   /* a block entry: this builder makes none */
    } else {
        l0 = (uint64_t *)(unsigned long)((ent >> 10) << 12);
    }
    return l0;
}

int tinycvirt_s2_map(struct tinycvirt_s2 *g, unsigned long gpa,
                       unsigned long hpa, unsigned flags)
{
    uint64_t *l0;
    if (!g || !g->root || (gpa & 0xFFF) || (hpa & 0xFFF))
        return TINYCVIRT_E_INVAL;
    l0 = g_walk(g, gpa, 1);
    if (!l0)
        return TINYCVIRT_E_NOMEM;
    l0[(gpa >> 12) & 0x1FF] = G_LEAF(hpa, flags);
    return TINYCVIRT_OK;
}

int tinycvirt_s2_unmap(struct tinycvirt_s2 *g, unsigned long gpa)
{
    uint64_t *l0;
    if (!g || !g->root || (gpa & 0xFFF))
        return TINYCVIRT_E_INVAL;
    l0 = g_walk(g, gpa, 0);
    if (!l0 || !(l0[(gpa >> 12) & 0x1FF] & G_PTE_V))
        return TINYCVIRT_E_INVAL;
    l0[(gpa >> 12) & 0x1FF] = 0;
    return TINYCVIRT_OK;
}

int tinycvirt_s2_lookup(struct tinycvirt_s2 *g, unsigned long gpa,
                          unsigned long *hpa, unsigned *flags)
{
    uint64_t *l0, ent;
    unsigned f = 0;
    if (!g || !g->root)
        return TINYCVIRT_E_INVAL;
    l0 = g_walk(g, gpa, 0);
    if (!l0)
        return TINYCVIRT_E_INVAL;
    ent = l0[(gpa >> 12) & 0x1FF];
    if (!(ent & G_PTE_V))
        return TINYCVIRT_E_INVAL;
    if (ent & 0x2)
        f |= TINYCVIRT_S2_R;
    if (ent & 0x4)
        f |= TINYCVIRT_S2_W;
    if (ent & 0x8)
        f |= TINYCVIRT_S2_X;
    if (hpa)
        *hpa = ((ent >> 10) << 12) | (gpa & 0xFFF);
    if (flags)
        *flags = f;
    return TINYCVIRT_OK;
}

/* ---------------------------------------------------------------- */
/* VM / vCPU lifecycle                                               */

int tinycvirt_vm_create(struct tinycvirt_vm *vm, void *g_pool,
                           unsigned long g_pool_size)
{
    int rc;
    if (!vm)
        return TINYCVIRT_E_INVAL;
    if (vm->created)
        return TINYCVIRT_E_STATE;
    if (!tinycvirt_supported())
        return TINYCVIRT_E_NODEV;
    rc = tinycvirt_s2_init(&vm->g, g_pool, g_pool_size);
    if (rc != TINYCVIRT_OK)
        return rc;
    tinycvirt_vectors_install();
    vm->created = 1;
    return TINYCVIRT_OK;
}

void tinycvirt_vm_destroy(struct tinycvirt_vm *vm)
{
    if (!vm || !vm->created)
        return;
    tinycvirt_rv_hgatp_write(0);
    tinycvirt_rv_hfence_gvma();
    vm->created = 0;
}

int tinycvirt_vm_map(struct tinycvirt_vm *vm, unsigned long gpa,
                        unsigned long hpa, unsigned flags)
{
    int rc;
    if (!vm || !vm->created)
        return TINYCVIRT_E_STATE;
    rc = tinycvirt_s2_map(&vm->g, gpa, hpa, flags);
    if (rc == TINYCVIRT_OK)
        tinycvirt_rv_hfence_gvma();
    return rc;
}

int tinycvirt_vm_unmap(struct tinycvirt_vm *vm, unsigned long gpa)
{
    int rc;
    if (!vm || !vm->created)
        return TINYCVIRT_E_STATE;
    rc = tinycvirt_s2_unmap(&vm->g, gpa);
    if (rc == TINYCVIRT_OK)
        tinycvirt_rv_hfence_gvma();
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

void tinycvirt_vcpu_reset(struct tinycvirt_vcpu *vcpu,
                             unsigned long entry, unsigned long stack_top)
{
    uint64_t *r;
    int i;
    if (!vcpu || !vcpu->created)
        return;
    r = &vcpu->regs.ra;
    for (i = 0; i < 31; i++)
        r[i] = 0;
    vcpu->regs.sp = stack_top;
    vcpu->regs.pc = entry;
    vcpu->entry_point = entry;
    vcpu->entry_stack = stack_top;
    vcpu->terminate = 0;
    vcpu->pause = 0;
    vcpu->inject_exc_pending = 0;
    /* the guest's supervisor file at first entry: 64-bit
     * SXL/UXL, interrupts off until the guest arms them */
    tinycvirt_rv_vsstatus_write((2ull << 34) | (2ull << 32));
    tinycvirt_rv_vsatp_write(0);        /* bare: GPA direct */
}

uint64_t tinycvirt_vcpu_get_reg(struct tinycvirt_vcpu *vcpu, int reg)
{
    uint64_t *r = &vcpu->regs.ra;
    if (reg >= 1 && reg <= 31)
        return r[reg - 1];
    if (reg == TINYCVIRT_REG_PC)
        return vcpu->regs.pc;
    return 0;
}

void tinycvirt_vcpu_set_reg(struct tinycvirt_vcpu *vcpu, int reg,
                               uint64_t value)
{
    uint64_t *r = &vcpu->regs.ra;
    if (reg >= 1 && reg <= 31)
        r[reg - 1] = value;
    else if (reg == TINYCVIRT_REG_PC)
        vcpu->regs.pc = value;
}

void tinycvirt_vcpu_terminate(struct tinycvirt_vcpu *vcpu)
{
    vcpu->terminate = 1;
}

void tinycvirt_rv_vcpu_yield(struct tinycvirt_vcpu *vcpu)
{
    vcpu->yield = 1;
}

void tinycvirt_rv_vcpu_yield_arm(struct tinycvirt_vcpu *vcpu)
{
    /* Nothing to arm: physical supervisor interrupts are not
     * delegated (hideleg carries only the virtual sources), so a
     * physical interrupt is already taken at HS as an exit
     * (tinycvirt.h). */
    (void)vcpu;
}

void tinycvirt_rv_vcpu_set_budget(struct tinycvirt_vcpu *vcpu,
                                  unsigned budget_ms)
{
    vcpu->budget_ms = budget_ms;
}

void tinycvirt_vcpu_pause(struct tinycvirt_vcpu *vcpu)
{
    vcpu->pause = 1;
}

/* ---------------------------------------------------------------- */
/* injection                                                         */

void tinycvirt_vcpu_inject_irq(struct tinycvirt_vcpu *vcpu, int which)
{
    uint64_t bit;
    (void)vcpu;
    switch (which) {
    case TINYCVIRT_VI_SOFTWARE: bit = 1ull << 2;  break;  /* VSSIP */
    case TINYCVIRT_VI_TIMER:    bit = 1ull << 6;  break;  /* VSTIP */
    case TINYCVIRT_VI_EXTERNAL: bit = 1ull << 10; break;  /* VSEIP */
    default: return;
    }
    tinycvirt_rv_hvip_write(tinycvirt_rv_hvip_read() | bit);
}

void tinycvirt_vcpu_inject_exception(struct tinycvirt_vcpu *vcpu,
                                        uint64_t cause, uint64_t tval,
                                        unsigned long continuation)
{
    vcpu->inject_cause = cause;
    vcpu->inject_tval = tval;
    vcpu->inject_continuation = continuation;
    vcpu->inject_exc_pending = 1;
}

/* Stage a pending exception into the guest's VS registers:
 * the next entry lands on the guest's own trap vector with
 * vsepc naming the continuation its handler returns to. */
static void rv_stage_exception(struct tinycvirt_vcpu *vcpu)
{
    uint64_t vstvec = tinycvirt_rv_vstvec_read();
    tinycvirt_rv_vsepc_write(vcpu->inject_continuation);
    tinycvirt_rv_vscause_write(vcpu->inject_cause);
    tinycvirt_rv_vstval_write(vcpu->inject_tval);
    vcpu->regs.pc = vstvec & ~3ull;     /* direct-mode base */
    vcpu->inject_exc_pending = 0;
}

/* ---------------------------------------------------------------- */
/* the interception chain: backend and standard disposition          */

static tinycvirt_exit_handler rv_backend_fn;
static void *rv_backend_ctx;

void tinycvirt_exit_backend_register(tinycvirt_exit_handler fn,
                                        void *ctx)
{
    rv_backend_fn = fn;
    rv_backend_ctx = ctx;
}

/* The built-in standard disposition, named per reason:
 *   HYPERCALL - result register (a0) set to -1, pc past the
 *     ecall
 *   INTERRUPT - nothing pending in this library: resume
 *   MMIO / EXCEPTION / HLT / unknown - the guest stops:
 *     there is no device model behind a guest-page fault
 *     here.
 * The verdict is returned, never forced: a callback that
 * forwarded explicitly may inspect the state the disposition
 * left in the vCPU and still answer RESUME. */
static int rv_disposition(struct tinycvirt_vcpu *vcpu)
{
    switch (vcpu->exit.reason) {
    case TINYCVIRT_EXIT_HYPERCALL:
        vcpu->regs.a0 = ~0ull;
        vcpu->regs.pc += 4;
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
    if (rv_backend_fn) {
        d = rv_backend_fn(vcpu, rv_backend_ctx);
        if (d == TINYCVIRT_EXIT_RESUME)
            return 0;
        if (d == TINYCVIRT_EXIT_TERMINATE)
            return 1;
    }
    return rv_disposition(vcpu);
}

/* ---------------------------------------------------------------- */
/* the run loop                                                      */

static void rv_decode_exit(struct tinycvirt_vcpu *vcpu)
{
    uint64_t cause = vcpu->exit.cause;
    unsigned code = (unsigned)(cause & 0xFF);
    vcpu->exit.from_guest = (int)((vcpu->exit.status >> 7) & 1);
    vcpu->exit.code = (unsigned)vcpu->regs.a0;
    vcpu->exit.forwarded = 0;
    if (cause >> 63) {
        vcpu->exit.reason = TINYCVIRT_EXIT_INTERRUPT;
        return;
    }
    switch (code) {
    case 8:                             /* ecall from U */
    case 9:                             /* ecall from S */
    case 10:                            /* ecall from VS */
        vcpu->exit.reason = TINYCVIRT_EXIT_HYPERCALL;
        break;
    case 20:                            /* instruction guest-page fault */
    case 21:                            /* load guest-page fault */
    case 23:                            /* store guest-page fault */
        vcpu->exit.reason = TINYCVIRT_EXIT_MMIO;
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
    if (!vcpu || !vcpu->created || !vcpu->vm || !vcpu->vm->created)
        return TINYCVIRT_E_STATE;
    /* arm the hypervisor state for this VM: G-stage on,
     * HS stage-1 bare, no exception delegation into the
     * guest (hedeleg 0): every guest trap reaches this
     * loop, which is the interception chain's shape - a
     * caller that wants the guest to own a trap class
     * reflects it through the injection surface.
     * hcounteren opens the counter file (time above all)
     * to the guest: without it the guest's rdtime is an
     * illegal instruction in VS/VU. */
    tinycvirt_rv_hgatp_write(vcpu->vm->g.hgatp);
    tinycvirt_rv_hfence_gvma();
    tinycvirt_rv_satp_write(0);
    tinycvirt_rv_hedeleg_write(0);
    tinycvirt_rv_hcounteren_write(~0ull);
    /* hideleg carries exactly the three virtual interrupt
     * sources (VSSIP/VSTIP/VSEIP, bits 2/6/10): a virtual
     * interrupt raised in hvip is visible in the guest's
     * vsip - and so deliverable to the guest's own vector -
     * only while its hideleg bit is set (measured on QEMU
     * 8.2: hvip.VSSIP=1 with hideleg=0 leaves vsip at 0 and
     * the guest spins).  The physical supervisor sources
     * (bits 1/5/9) stay clear, so physical interrupts are
     * still taken at HS. */
    tinycvirt_rv_hideleg_write((1ull << 2) | (1ull << 6)
                               | (1ull << 10));
    /* The supervisor timer is the run budget's enforcement
     * exit (tinycvirt.h): a forwarded STIP (raised at M, held
     * in mip) only leaves the guest for this loop when HS
     * enables it in hie.  HS itself runs with sstatus.SIE
     * clear, so the pending bit waits for the next entry
     * instead of trapping the host. */
    tinycvirt_rv_hie_write(tinycvirt_rv_hie_read() | (1ull << 5));
    tinycvirt_vectors_install();
    vcpu->budget_base = tinycplat_clint_mtime();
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
         * the CLINT mtime (tinycvirt.h) */
        if (vcpu->budget_ms && !vcpu->yield
            && tinycplat_clint_mtime() - vcpu->budget_base
               >= (uint64_t)vcpu->budget_ms * (RV_CLINT_HZ / 1000))
            vcpu->yield = 1;
        if (vcpu->yield) {
            vcpu->yield = 0;
            return TINYCVIRT_RUN_YIELDED;
        }
        if (vcpu->inject_exc_pending)
            rv_stage_exception(vcpu);
        /* enter VS at regs.pc, SPVP = virtual S privilege.
         * sret takes the target privilege from sstatus.SPP;
         * with hstatus.SPV set, SPP = S lands in VS, SPP = U
         * would land in VU - so SPP must be raised here, the
         * guest does not run at VU. */
        tinycvirt_rv_sstatus_write(tinycvirt_rv_sstatus_read()
                                   | (1ull << 8));   /* SPP = S */
        tinycvirt_rv_hstatus_write((2ull << 32)      /* VSXL 64 */
                                   | (1ull << 8)     /* SPVP */
                                   | (1ull << 7));   /* SPV */
        tinycvirt_rv_sepc_write(vcpu->regs.pc);
        __tinycvirt_rv_enter(vcpu);
        vcpu->exits++;
        rv_decode_exit(vcpu);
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
        rc = tinycvirt_vm_create(vm, opts->g_pool, opts->g_pool_size);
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
        tinycvirt_rv_vcpu_set_budget(vcpu, opts->budget_ms);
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
/* the hypervisor's own traps (trap glue hook)                       */

void __tinycvirt_rv_host_fault(uint64_t cause, uint64_t tval)
{
    tinycplat_puts("TINYCVIRT-RV HOST FAULT cause=");
    tinycplat_print_hex(cause);
    tinycplat_puts(" tval=");
    tinycplat_print_hex(tval);
    tinycplat_puts("\n");
    for (;;)
        tinycplat_cpu_halt();
}

/* ---------------------------------------------------------------- */
/* SBI: the firmware call surface.  CoVE rides this transport        */
/* as SBI extensions; the generic call is its interface surface.     */

struct tinycvirt_rv_sbi_ret tinycvirt_rv_sbi_call(
    unsigned long eid, unsigned long fid,
    unsigned long a0, unsigned long a1, unsigned long a2,
    unsigned long a3, unsigned long a4, unsigned long a5)
{
    struct tinycvirt_rv_ecall_args a;
    struct tinycvirt_rv_sbi_ret r;
    a.a[0] = a0; a.a[1] = a1; a.a[2] = a2; a.a[3] = a3;
    a.a[4] = a4; a.a[5] = a5; a.a[6] = fid; a.a[7] = eid;
    tinycvirt_rv_ecall(&a);
    r.error = (long)a.a[0];
    r.value = (long)a.a[1];
    return r;
}

long tinycvirt_rv_sbi_spec_version(void)
{
    struct tinycvirt_rv_ecall_args a;
    int i;
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[7] = TINYCVIRT_RV_SBI_BASE;         /* fid 0 in a6 */
    tinycvirt_rv_ecall(&a);
    return a.a[0] == 0 ? (long)a.a[1] : (long)a.a[0];
}

long tinycvirt_rv_sbi_probe_extension(unsigned long eid)
{
    struct tinycvirt_rv_ecall_args a;
    int i;
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[0] = eid;
    a.a[6] = 3;
    a.a[7] = TINYCVIRT_RV_SBI_BASE;
    tinycvirt_rv_ecall(&a);
    return a.a[0] == 0 ? (long)a.a[1] : (long)a.a[0];
}
