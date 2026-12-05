/* riscv64 H-extension test: the payload runs at HS (the
 * M-mode stub mrets it there) and runs a guest in VS mode
 * under G-stage translation - the guest is a function of
 * this same image, entered by sret, talking back over
 * ecall.  The guest's own trap vector is harness code
 * (riscv64-guest-trap.s) standing in for guest-owned code.
 * The sequence exercises, in order:
 *
 *   1. a hypercall (ecall from VS) whose argument the exit
 *      callback rewrites;
 *   2. a virtual software interrupt injected through hvip,
 *      taken by the guest at its own vector;
 *   3. an exception injected by the callback: the next entry
 *      lands on the guest's vector with the staged cause and
 *      tval, and the guest returns to the continuation the
 *      callback named;
 *   4. the interception chain in its wrapping form: the
 *      callback forwards the exit synchronously, reads the
 *      backend's answer out of the same vCPU (the standard
 *      disposition's -1 in a0), rewrites it, and only then
 *      resumes;
 *   5. termination by callback decision.
 *
 * On riscv an exit's pc names the ecall itself, so a
 * callback that consumes a hypercall advances it - phases
 * 1-3 do it themselves; in phase 4 the advance is the
 * disposition's, which is part of what the guest verifies.
 *
 * Layer mixing: the VM, the code window and the G-stage
 * checks are layer 1; the run itself goes through the
 * layer-2 guest_run on the same objects.
 * Prints VIRTRV-OK and returns 0 when every step holds.
 */
#include "tinycvirt.h"

extern char __rv_guest_trap[];

#define CODE_BASE 0x80200000ul
#define CODE_SIZE 0x200000ul
#define RAM_BASE  0x81000000ul
#define RAM_SIZE  0x1000000ul
#define GUEST_STACK 0x82000000ul
#define MAILBOX ((volatile uint64_t *)RAM_BASE)

static struct tinycvirt_rv_vm vm;
static struct tinycvirt_rv_vcpu vcpu;
static uint8_t g_pool[512 * 1024] __attribute__((aligned(16384)));

/* ---------------- the guest (VS) ---------------- */

static void guest_ecall(struct tinycvirt_rv_ecall_args *a)
{
    tinycvirt_rv_ecall(a);
}

static void guest_fail(uint64_t code)
{
    struct tinycvirt_rv_ecall_args a;
    int i;
    MAILBOX[7] = code;
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[0] = 0xFF;
    guest_ecall(&a);
    for (;;)
        ;
}

static void guest_after_exc(void)
{
    struct tinycvirt_rv_ecall_args a;
    int i;
    if (MAILBOX[8] != 13)
        guest_fail(34);             /* the staged cause */
    if (MAILBOX[9] != (uint64_t)(unsigned long)guest_after_exc)
        guest_fail(35);             /* vsepc was the continuation */
    MAILBOX[3] = 0x600D0003ul;
    /* phase 4: the wrapping-forward proof */
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[0] = 4;
    guest_ecall(&a);
    if (a.a[0] != 0x4444ul)
        guest_fail(36);             /* the post-rewrite value */
    if (MAILBOX[4] != ~0ull)
        guest_fail(37);             /* the backend's own answer */
    /* phase 5: termination */
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[0] = 5;
    guest_ecall(&a);
    guest_fail(38);                 /* must not be reached */
}

static void guest_main(void)
{
    struct tinycvirt_rv_ecall_args a;
    unsigned long guard = 0;
    int i;

    /* phase 1: hypercall handshake */
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[0] = 1;
    a.a[1] = 0x1111;
    guest_ecall(&a);
    if (a.a[1] != 0x2222ul)
        guest_fail(31);
    MAILBOX[0] = 0x600D0001ul;

    /* phase 2: own trap vector, virtual software interrupt on */
    tinycvirt_rv_stvec_write((uint64_t)(unsigned long)__rv_guest_trap);
    tinycvirt_rv_sie_write(1ull << 1);        /* SSIE */
    tinycvirt_rv_sstatus_write(1ull << 1);    /* SIE */
    MAILBOX[1] = (uint64_t)(unsigned long)guest_after_exc;
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[0] = 2;
    guest_ecall(&a);
    while (MAILBOX[10] < 1) {
        if (++guard > 50000000ul)
            guest_fail(33);         /* the vIRQ never arrived */
    }
    if (MAILBOX[8] != (0x8000000000000000ull | 1))
        guest_fail(39);             /* vscause: interrupt +
                                     * code 1 - the virtual
                                     * software interrupt
                                     * reports with the plain
                                     * supervisor software
                                     * code in vscause */

    /* phase 3: the callback answers by injecting the
     * exception, so control leaves through the guest's own
     * vector to guest_after_exc */
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[0] = 3;
    guest_ecall(&a);
    guest_fail(40);                 /* must not be reached */
}

/* ---------------- the hypervisor (HS) ---------------- */

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_rv_vcpu *v,
                                            void *ctx)
{
    int fr;
    (void)ctx;
    if (v->exit.reason != TINYCVIRT_EXIT_HYPERCALL)
        return TINYCVIRT_EXIT_TERMINATE;
    switch (v->regs.a0) {
    case 1:
        if (v->regs.a1 != 0x1111ul)
            return TINYCVIRT_EXIT_TERMINATE;
        v->regs.a1 = 0x2222;        /* the rewrite channel */
        v->regs.pc += 4;
        return TINYCVIRT_EXIT_RESUME;
    case 2:
        tinycvirt_rv_vcpu_inject_irq(v, TINYCVIRT_RV_VI_SOFTWARE);
        v->regs.pc += 4;
        return TINYCVIRT_EXIT_RESUME;
    case 3:
        tinycvirt_rv_vcpu_inject_exception(v, 13, 0xDEAD0000ul,
                                           MAILBOX[1]);
        v->regs.pc += 4;
        return TINYCVIRT_EXIT_RESUME;
    case 4:
        fr = tinycvirt_rv_exit_forward(v);
        MAILBOX[4] = v->regs.a0;    /* what the backend left */
        if (fr != 0)
            return TINYCVIRT_EXIT_TERMINATE;
        v->regs.a0 = 0x4444;        /* the post-segment rewrite */
        return TINYCVIRT_EXIT_RESUME;
    default:
        return TINYCVIRT_EXIT_TERMINATE;
    }
}

int main(void)
{
    struct tinycvirt_rv_run_options opts;
    unsigned long off, hpa, exits = 0;
    unsigned flags;
    int rc, i;

    tinycplat_console_bringup(0);
    for (i = 0; i < 16; i++)
        MAILBOX[i] = 0;

    rc = tinycvirt_rv_vm_create(&vm, g_pool, sizeof g_pool);
    if (rc != TINYCVIRT_OK)
        return 11;

    /* layer 1: the code window (the RAM window is left to
     * the layer-2 run below) */
    for (off = 0; off < CODE_SIZE; off += 4096) {
        rc = tinycvirt_rv_vm_map(&vm, CODE_BASE + off, CODE_BASE + off,
                                 TINYCVIRT_RV_G_RWX);
        if (rc != TINYCVIRT_OK)
            return 12;
    }

    /* G-stage as data: lookup, unmap, failed lookup */
    rc = tinycvirt_rv_g_lookup(&vm.g, CODE_BASE, &hpa, &flags);
    if (rc != TINYCVIRT_OK || hpa != CODE_BASE
        || flags != TINYCVIRT_RV_G_RWX)
        return 13;
    rc = tinycvirt_rv_g_lookup(&vm.g, RAM_BASE, &hpa, &flags);
    if (rc == TINYCVIRT_OK)
        return 14;                  /* not mapped yet */
    rc = tinycvirt_rv_vm_map(&vm, RAM_BASE, RAM_BASE, TINYCVIRT_RV_G_RW);
    if (rc != TINYCVIRT_OK)
        return 15;
    rc = tinycvirt_rv_vm_unmap(&vm, RAM_BASE);
    if (rc != TINYCVIRT_OK)
        return 16;
    rc = tinycvirt_rv_g_lookup(&vm.g, RAM_BASE, &hpa, &flags);
    if (rc == TINYCVIRT_OK)
        return 17;

    rc = tinycvirt_rv_vcpu_create(&vm, &vcpu);
    if (rc != TINYCVIRT_OK)
        return 18;

    /* layer 2 finishes the flow on the same objects */
    opts.vm = &vm;
    opts.vcpu = &vcpu;
    opts.g_pool = 0;
    opts.g_pool_size = 0;
    opts.guest_base = RAM_BASE;
    opts.ram_size = RAM_SIZE;
    opts.image = 0;
    opts.image_size = 0;
    opts.entry = (uint64_t)(unsigned long)guest_main;
    opts.stack_top = GUEST_STACK;
    opts.on_exit = on_exit;
    opts.ctx = 0;
    rc = tinycvirt_rv_guest_run(&opts, &exits);
    if (rc != TINYCVIRT_RUN_TERMINATED)
        return 19;
    if (MAILBOX[7])
        return (int)MAILBOX[7];     /* the guest's own verdict */
    if (MAILBOX[0] != 0x600D0001ul || MAILBOX[3] != 0x600D0003ul)
        return 20;
    if (exits < 5)
        return 21;

    tinycvirt_rv_vm_destroy(&vm);
    tinycplat_puts("VIRTRV-OK exits=");
    tinycplat_print_dec((long)exits);
    tinycplat_puts("\n");
    return 0;
}
