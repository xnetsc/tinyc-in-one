/* aarch64 EL2 hypervisor test: the payload runs at EL2
 * (the EL2-retaining stub) and runs a guest at EL1 under
 * stage-2 - the guest is a function of this same image,
 * entered by ERET, talking back over HVC.  The sequence
 * exercises, in order:
 *
 *   1. a hypercall whose argument the exit callback rewrites
 *      (the guest must observe the rewritten value);
 *   2. a virtual interrupt injected through a GIC list
 *      register before the first entry, delivered inside the
 *      guest once it brings its virtual CPU interface up;
 *   3. an exception injected by the callback: the next entry
 *      lands on the guest's own EL1 vector with the staged
 *      syndrome and fault address, and the guest's handler
 *      returns to the continuation the callback named;
 *   4. the interception chain in its wrapping form: the
 *      callback forwards the exit synchronously, reads the
 *      backend's answer out of the same vCPU (the standard
 *      disposition's -1), rewrites it, and only then resumes;
 *   5. termination by callback decision.
 *
 * Layer mixing: the VM, the code window, the GIC pages and
 * the stage-2 checks are layer 1; the run itself goes
 * through the layer-2 guest_run on the same objects.
 * Prints VIRTA64-OK and returns 0 when every step holds.
 */
#include "tinycvirt.h"

#define CODE_BASE 0x40100000ul
/* the stage-2 window for the payload image: the file image
 * plus its BSS (the stage-2 pool alone is 1 MiB of BSS), so
 * the guest can reach its own data; the RAM window at
 * 0x41000000 stays out of the way */
#define CODE_SIZE 0x200000ul
#define RAM_BASE  0x41000000ul
#define RAM_SIZE  0x1000000ul
#define GUEST_STACK 0x42000000ul
#define MAILBOX ((volatile uint64_t *)RAM_BASE)

static struct tinycvirt_a64_vm vm;
static struct tinycvirt_a64_vcpu vcpu;
static uint8_t s2_pool[1024 * 1024] __attribute__((aligned(8192)));

/* ---------------- the guest (EL1) ---------------- */

static volatile int guest_irq_seen;

static void guest_fail(uint64_t code)
{
    struct tinycvirt_a64_smc_args a;
    int i;
    MAILBOX[7] = code;
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 0xFF;
    a.x[1] = code;
    tinycvirt_a64_hvc_call(&a);
    for (;;)
        ;
}

static int guest_irq_handler(int irq, struct tinycplat_regs *frame,
                             void *ctx)
{
    (void)frame; (void)ctx;
    guest_irq_seen = irq;
    return 0;
}

static int guest_exc_handler(enum tinycplat_exc_reason reason,
                             struct tinycplat_regs *frame, void *ctx)
{
    (void)ctx;
    MAILBOX[5] = (uint64_t)reason;
    MAILBOX[6] = frame->far;
    return 0;
}

static void guest_after_exc(void)
{
    struct tinycvirt_a64_smc_args a;
    int i;
    if (MAILBOX[5] != (uint64_t)TINYCPLAT_EXC_DATA_ABORT)
        guest_fail(34);
    if (MAILBOX[6] != 0xDEAD0000ul)
        guest_fail(35);
    MAILBOX[3] = 0x600D0003ul;
    /* phase 4: the wrapping-forward proof */
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 4;
    tinycvirt_a64_hvc_call(&a);
    if (a.x[0] != 0x3333ul)
        guest_fail(36);             /* the post-rewrite value */
    if (MAILBOX[4] != ~0ull)
        guest_fail(37);             /* the backend's own answer */
    /* phase 5: termination */
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 5;
    tinycvirt_a64_hvc_call(&a);
    guest_fail(38);                 /* must not be reached */
}

static void guest_main(void)
{
    struct tinycvirt_a64_smc_args a;
    unsigned long guard = 0;
    int i;

    /* phase 1: hypercall handshake */
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 1;
    a.x[1] = 0x1111;
    tinycvirt_a64_hvc_call(&a);
    if (a.x[1] != 0x2222ul)
        guest_fail(31);
    MAILBOX[0] = 0x600D0001ul;

    /* phase 2: EL1 interrupt machinery on the virtual GIC */
    tinycplat_state.ctrl_base2 = 0x08040000ul;   /* GICV */
    tinycplat_vectors_install();
    tinycplat_controller_init();
    tinycplat_exc_register(guest_exc_handler, 0);
    if (tinycplat_irq_register(27, guest_irq_handler, 0))
        guest_fail(32);
    tinycplat_gic_set_priority(27, 0xA0);
    tinycplat_gic_enable_intid(27, 1);
    MAILBOX[1] = (uint64_t)(unsigned long)guest_after_exc;
    tinycplat_irq_enable();
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 2;
    tinycvirt_a64_hvc_call(&a);
    while (!guest_irq_seen) {
        if (++guard > 50000000ul)
            guest_fail(33);         /* the vIRQ never arrived */
    }
    if (guest_irq_seen != 27)
        guest_fail(39);

    /* phase 3: report ready; the callback answers by
     * injecting the exception, so control leaves through the
     * guest's own vector to guest_after_exc */
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 3;
    tinycvirt_a64_hvc_call(&a);
    guest_fail(40);                 /* must not be reached */
}

/* ---------------- the hypervisor (EL2) ---------------- */

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_a64_vcpu *v,
                                            void *ctx)
{
    int fr;
    (void)ctx;
    if (v->exit.reason != TINYCVIRT_EXIT_HYPERCALL)
        return TINYCVIRT_EXIT_TERMINATE;
    switch (v->regs.x[0]) {
    case 1:
        if (v->regs.x[1] != 0x1111ul)
            return TINYCVIRT_EXIT_TERMINATE;
        v->regs.x[1] = 0x2222;      /* the rewrite channel */
        return TINYCVIRT_EXIT_RESUME;
    case 2:
        /* the guest now waits for the virtual timer
         * interrupt: present INTID 27 through the GICH list
         * registers before resuming it */
        if (tinycvirt_a64_vcpu_inject_irq(v, 27, 0xA0))
            return TINYCVIRT_EXIT_TERMINATE;
        return TINYCVIRT_EXIT_RESUME;
    case 3:
        tinycvirt_a64_vcpu_inject_exception(v, 0x25, 0, 0xDEAD0000ul,
                                            MAILBOX[1]);
        return TINYCVIRT_EXIT_RESUME;
    case 4:
        fr = tinycvirt_a64_exit_forward(v);
        MAILBOX[4] = v->regs.x[0];  /* what the backend left */
        if (fr != 0)
            return TINYCVIRT_EXIT_TERMINATE;
        v->regs.x[0] = 0x3333;      /* the post-segment rewrite */
        return TINYCVIRT_EXIT_RESUME;
    default:
        return TINYCVIRT_EXIT_TERMINATE;
    }
}

int main(void)
{
    struct tinycvirt_a64_run_options opts;
    unsigned long off, pa, exits = 0;
    unsigned flags;
    int rc, i;

    tinycplat_console_bringup(0);
    for (i = 0; i < 16; i++)
        MAILBOX[i] = 0;

    if (!tinycvirt_a64_supported())
        return 11;
    rc = tinycvirt_a64_vm_create(&vm, s2_pool, sizeof s2_pool, 1);
    if (rc != TINYCVIRT_OK)
        return 12;

    /* layer 1: the code window and the GIC pages (the RAM
     * window is left to the layer-2 run below) */
    for (off = 0; off < CODE_SIZE; off += 4096) {
        rc = tinycvirt_a64_vm_map(&vm, CODE_BASE + off, CODE_BASE + off,
                                  TINYCVIRT_A64_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return 13;
    }
    rc = tinycvirt_a64_vm_map(&vm, 0x08000000, 0x08000000,
                              TINYCVIRT_A64_S2_RW
                              | TINYCVIRT_A64_S2_DEVICE);
    if (rc != TINYCVIRT_OK)
        return 14;
    rc = tinycvirt_a64_vm_map(&vm, 0x08040000, 0x08040000,
                              TINYCVIRT_A64_S2_RW
                              | TINYCVIRT_A64_S2_DEVICE);
    if (rc != TINYCVIRT_OK)
        return 15;

    /* stage-2 as data: lookup, unmap, failed lookup, remap */
    rc = tinycvirt_a64_s2_lookup(&vm.s2, CODE_BASE, &pa, &flags);
    if (rc != TINYCVIRT_OK || pa != CODE_BASE
        || flags != TINYCVIRT_A64_S2_RWX)
        return 16;
    rc = tinycvirt_a64_vm_unmap(&vm, RAM_BASE + 0x3000);
    if (rc == TINYCVIRT_OK)
        return 17;                  /* not mapped yet: must fail */
    rc = tinycvirt_a64_vm_map(&vm, RAM_BASE + 0x3000, RAM_BASE + 0x3000,
                              TINYCVIRT_A64_S2_RWX);
    if (rc != TINYCVIRT_OK)
        return 18;
    rc = tinycvirt_a64_vm_unmap(&vm, RAM_BASE + 0x3000);
    if (rc != TINYCVIRT_OK)
        return 19;
    rc = tinycvirt_a64_s2_lookup(&vm.s2, RAM_BASE + 0x3000, &pa, &flags);
    if (rc == TINYCVIRT_OK)
        return 20;

    rc = tinycvirt_a64_vcpu_create(&vm, &vcpu);
    if (rc != TINYCVIRT_OK)
        return 21;

    /* the virtual interrupt, staged before the first entry */
    rc = tinycvirt_a64_vcpu_inject_irq(&vcpu, 27, 0xA0);
    if (rc != TINYCVIRT_OK)
        return 22;

    /* layer 2 finishes the flow on the same objects: it maps
     * the RAM window, resets the vCPU and runs it */
    opts.vm = &vm;
    opts.vcpu = &vcpu;
    opts.s2_pool = 0;
    opts.s2_pool_size = 0;
    opts.vmid = 1;
    opts.guest_base = RAM_BASE;
    opts.ram_size = RAM_SIZE;
    opts.image = 0;
    opts.image_size = 0;
    opts.entry = (uint64_t)(unsigned long)guest_main;
    opts.stack_top = GUEST_STACK;
    opts.on_exit = on_exit;
    opts.ctx = 0;
    rc = tinycvirt_a64_guest_run(&opts, &exits);
    if (rc != TINYCVIRT_RUN_TERMINATED)
        return 23;
    if (MAILBOX[7])
        return (int)MAILBOX[7];     /* the guest's own verdict */
    if (MAILBOX[0] != 0x600D0001ul || MAILBOX[3] != 0x600D0003ul)
        return 24;
    if (exits < 5)
        return 25;

    tinycvirt_a64_vm_destroy(&vm);
    tinycplat_puts("VIRTA64-OK exits=");
    tinycplat_print_dec((long)exits);
    tinycplat_puts("\n");
    return 0;
}
