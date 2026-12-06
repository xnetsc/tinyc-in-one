/* x86_64 VT-x on real VMX: the KVM counterpart of virtx86.c.
 *
 * virtx86.c runs on the suite's TCG CPU, which has no VMX,
 * and proves the refusal path plus everything checkable as
 * data.  This payload runs where VMX is present - the CI
 * KVM leg (tests/tinycplat/run_kvm_virtx86.sh) boots it
 * under qemu with "-accel kvm -cpu host" - and proves the
 * operating path end to end: the probe finds VMX, vm_create
 * executes VMXON, and a guest (a function of this same
 * image, entered through VMLAUNCH with the payload's own
 * page tables as the guest CR3) runs through six phases:
 *
 *   1. a CPUID exit whose results the exit callback rewrites
 *      (the guest must observe the rewritten values);
 *   2. a virtual interrupt the callback injects, delivered
 *      through the guest IDT to the registered handler;
 *   3. an exception (#UD) the callback injects, reported by
 *      the guest's own exception dispatch, which resumes the
 *      interrupted spin;
 *   4. a first touch of an unmapped page: an EPT violation
 *      exit, the callback maps the page and resumes, so the
 *      guest's store re-executes and lands;
 *   5. the interception chain in its wrapping form: the
 *      callback forwards a CPUID exit to the standard
 *      disposition (which answers from the host CPU), then
 *      rewrites RAX - the guest must observe both;
 *   6. termination by callback decision.
 *
 * Layer mixing: the VM, the EPT span and the vCPU are
 * layer 1; the run itself goes through the layer-2
 * guest_run on the same objects.  The payload first prints
 * the hypervisor vendor it observes on its own CPU
 * ("hv=..."): the harness greps it to prove which
 * accelerator ran (KVM reports KVMKVMKVM, TCG reports
 * TCGTCGTCGTCG).  Prints VIRTX86KVM-OK and returns 0 when
 * every phase holds.
 */
#include "tinycvirt.h"

#define MAP_TOP   0x800000ul    /* the boot stub's identity span */
#define RAM_BASE  0x400000ul    /* layer-2 RAM window         */
#define RAM_SIZE  0x100000ul
#define TEST_PAGE 0x600000ul    /* unmapped until phase 4     */
#define MAILBOX ((volatile uint64_t *)RAM_BASE)
#define IRQ_VECTOR 48           /* reported by number (48+)   */

/* Mailbox slots 9..13 are the exit callback's trace, written
 * from the hypervisor side on every exit it sees: 9 = last
 * exit reason, 10 = last basic exit reason, 11 = exits the
 * callback has seen, 12 = last exit's guest physical
 * address, 13 = last exit's qualification.  The guest never
 * writes them; they exist so a run that ends early names
 * the exit it ended on (the assertions in main are
 * unchanged by their presence). */

static struct tinycvirt_x86_vm vm;
static struct tinycvirt_x86_vcpu vcpu;
static uint8_t vmxon_page[4096] __attribute__((aligned(4096)));
static uint8_t vmcs_page[4096] __attribute__((aligned(4096)));
static uint8_t ept_pool[256 * 1024] __attribute__((aligned(4096)));

static volatile int guest_irq_seen;

/* ---------------- the guest ---------------- */

static void guest_fail(uint64_t code)
{
    uint32_t a, b, c, d;
    MAILBOX[7] = code;
    /* leaf 0x400000FF: the callback terminates the run */
    tinycplat_cpuid(0x400000FF, 0, &a, &b, &c, &d);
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
    MAILBOX[6] = frame->vector;
    return 0;
}

static void guest_main(void)
{
    uint32_t a, b, c, d;
    unsigned long guard;

    /* phase 1: CPUID exit, callback rewrites the results */
    tinycplat_cpuid(0x40000001, 0x1111, &a, &b, &c, &d);
    if (a != 0x2222u || b != 0x3333u)
        guest_fail(31);
    MAILBOX[0] = 0x600D0001ul;

    /* phase 2: the callback answers this CPUID by injecting
     * a virtual interrupt; it is delivered through the guest
     * IDT at the next entry, before the spin makes progress */
    tinycplat_irq_enable();
    tinycplat_cpuid(0x40000002, 0x2222, &a, &b, &c, &d);
    guard = 0;
    while (!guest_irq_seen) {
        if (++guard > 200000000ul)
            guest_fail(32);     /* the vIRQ never arrived */
    }
    if (guest_irq_seen != IRQ_VECTOR)
        guest_fail(33);
    MAILBOX[1] = 0x600D0002ul;

    /* phase 3: the callback injects #UD; the guest's own
     * exception dispatch reports it and resumes this spin */
    tinycplat_cpuid(0x40000003, 0x3333, &a, &b, &c, &d);
    guard = 0;
    while (!MAILBOX[5]) {
        if (++guard > 200000000ul)
            guest_fail(34);     /* the exception never landed */
    }
    if (MAILBOX[5] != (uint64_t)TINYCPLAT_EXC_INVALID_OPCODE)
        guest_fail(35);
    if (MAILBOX[6] != 6)
        guest_fail(36);
    MAILBOX[2] = 0x600D0003ul;

    /* phase 4: TEST_PAGE is not in the EPT yet: the store
     * raises an EPT violation, the callback maps the page
     * and resumes, and the re-executed store lands */
    *(volatile uint64_t *)TEST_PAGE = 0xABCD000000000001ul;
    if (*(volatile uint64_t *)TEST_PAGE != 0xABCD000000000001ul)
        guest_fail(37);
    MAILBOX[3] = 0x600D0004ul;

    /* phase 5: wrapping forward - the standard disposition
     * answers CPUID leaf 1 from the host CPU (ECX carries
     * the genuine VMX bit), the callback then rewrites RAX;
     * the guest must observe both */
    tinycplat_cpuid(1, 0, &a, &b, &c, &d);
    if (a != 0x5555u)
        guest_fail(38);         /* the post-rewrite value */
    if (!(c & (1u << 5)))
        guest_fail(39);         /* the disposition's answer */
    MAILBOX[8] = 0x600D0005ul;

    /* phase 6: termination by callback decision */
    tinycplat_cpuid(0x40000006, 0x6666, &a, &b, &c, &d);
    guest_fail(40);             /* must not be reached */
}

/* ---------------- the hypervisor ---------------- */

static enum tinycvirt_exit_decision on_exit(
    struct tinycvirt_x86_vcpu *v, void *ctx)
{
    int fr;
    (void)ctx;
    MAILBOX[9] = (uint64_t)v->exit.reason;
    MAILBOX[10] = (uint64_t)v->exit.basic;
    MAILBOX[11]++;
    MAILBOX[12] = v->exit.guest_phys;
    MAILBOX[13] = v->exit.qualification;
    if (v->exit.reason == TINYCVIRT_EXIT_MMIO) {
        /* phase 4: map the faulted page and re-execute */
        if (v->exit.guest_phys != TEST_PAGE)
            return TINYCVIRT_EXIT_TERMINATE;
        if (tinycvirt_x86_vm_map(&vm, TEST_PAGE, TEST_PAGE,
                                 TINYCVIRT_X86_EPT_RWX
                                 | TINYCVIRT_X86_EPT_MT_WB)
            != TINYCVIRT_OK)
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
        MAILBOX[4] = v->regs.rcx;       /* the backend's answer */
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

static void print_hv_vendor(void)
{
    uint32_t a, b, c, d;
    uint32_t regs[3];
    int i, j;
    tinycplat_cpuid(0x40000000, 0, &a, &b, &c, &d);
    regs[0] = b; regs[1] = c; regs[2] = d;
    tinycplat_puts("hv=");
    for (i = 0; i < 3; i++)
        for (j = 0; j < 4; j++) {
            char ch = (char)(regs[i] >> (8 * j));
            char buf[2];
            buf[0] = ch ? ch : '.';
            buf[1] = 0;
            tinycplat_puts(buf);
        }
    tinycplat_puts("\n");
}

/* the post-run evidence record: every mailbox slot, the
 * run's own numbers, and whether the phase-2 handler ran.
 * Printed on the success path as the record and on every
 * failure path so the failing phase is identifiable from
 * the log alone. */
static void dump_mailbox(const char *tag, int run_rc,
                         unsigned long exits)
{
    int i;
    tinycplat_puts("mailbox-dump ");
    tinycplat_puts(tag);
    tinycplat_puts(" run_rc=");
    tinycplat_print_dec(run_rc);
    tinycplat_puts(" exits=");
    tinycplat_print_dec((long)exits);
    tinycplat_puts(" guest_irq_seen=");
    tinycplat_print_dec(guest_irq_seen);
    tinycplat_puts("\n");
    for (i = 0; i < 16; i++) {
        tinycplat_puts("  mbox[");
        tinycplat_print_dec(i);
        tinycplat_puts("]=");
        tinycplat_print_hex(MAILBOX[i]);
        tinycplat_puts("\n");
    }
}

int main(void)
{
    struct tinycvirt_x86_run_options opts;
    struct tinycvirt_x86_vmx_caps caps;
    struct tinycplat_irq_options iopts;
    unsigned long off, exits = 0;
    int rc, i;

    tinycplat_console_bringup(0);
    print_hv_vendor();

    /* the probe must find VMX here: this payload is the
     * operating path, the refusal path is virtx86.c's */
    rc = tinycvirt_x86_vmx_probe(&caps);
    if (rc != TINYCVIRT_OK)
        return 11;
    if (!caps.supported)
        return 12;
    tinycplat_puts("vmx revision=");
    tinycplat_print_dec((long)caps.revision_id);
    tinycplat_puts("\n");
    tinycplat_puts("ept_vpid_cap=");
    tinycplat_print_hex(caps.ept_vpid_cap);
    tinycplat_puts("\n");

    /* the vector table and controller, interrupts left off:
     * the guest shares this IDT and enables its own; the
     * handlers run in whichever context is interrupted */
    iopts.timer_hz = 0;
    iopts.controller = 0;
    iopts.enable_on_finish = 0;
    iopts.tick_fn = 0;
    iopts.tick_ctx = 0;
    if (tinycplat_irq_bringup(&iopts))
        return 13;
    if (tinycplat_irq_register(IRQ_VECTOR, guest_irq_handler, 0))
        return 14;
    tinycplat_exc_register(guest_exc_handler, 0);

    for (i = 0; i < 16; i++)
        MAILBOX[i] = 0;

    /* layer 1: VMXON and the VMCS on caller-owned pages */
    rc = tinycvirt_x86_vm_create(&vm, vmxon_page, ept_pool,
                                 sizeof ept_pool);
    if (rc != TINYCVIRT_OK)
        return 15;

    /* layer 1: the EPT identity-maps the boot stub's whole
     * virtual span - the guest walks the stub's page tables
     * (at 0x70000) through the EPT as well, and executes
     * this image, its data and the payload stack from it.
     * The one page left out is TEST_PAGE, whose first touch
     * in phase 4 must raise the EPT violation.  The RAM
     * window inside the span is mapped again by the
     * layer-2 run below, with the same values. */
    for (off = 0; off < MAP_TOP; off += 4096) {
        if (off == TEST_PAGE)
            continue;
        rc = tinycvirt_x86_vm_map(&vm, off, off,
                                  TINYCVIRT_X86_EPT_RWX
                                  | TINYCVIRT_X86_EPT_MT_WB);
        if (rc != TINYCVIRT_OK) {
            tinycplat_puts("map-fail off=");
            tinycplat_print_hex(off);
            tinycplat_puts(" rc=");
            tinycplat_print_dec(rc);
            tinycplat_puts("\n");
            return 16;
        }
    }
    rc = tinycvirt_x86_vcpu_create(&vm, &vcpu, vmcs_page, 0);
    if (rc != TINYCVIRT_OK)
        return 17;

    /* layer 2 finishes the flow on the same objects: it
     * maps the RAM window, resets the vCPU and runs it */
    opts.vm = &vm;
    opts.vcpu = &vcpu;
    opts.vmxon_region = 0;
    opts.vmcs_page = 0;
    opts.ept_pool = 0;
    opts.ept_pool_size = 0;
    opts.guest_base = RAM_BASE;
    opts.ram_size = RAM_SIZE;
    opts.image = 0;
    opts.image_size = 0;
    opts.entry = (unsigned long)guest_main;
    opts.stack_top = 0;                 /* the window top */
    opts.guest_cr3 = 0;
    opts.on_exit = on_exit;
    opts.ctx = 0;
    rc = tinycvirt_x86_guest_run(&opts, &exits);
    if (rc != TINYCVIRT_RUN_TERMINATED) {
        dump_mailbox("run-not-terminated", rc, exits);
        return 18;
    }
    if (MAILBOX[7]) {
        dump_mailbox("guest-verdict", rc, exits);
        return (int)MAILBOX[7];         /* the guest's verdict */
    }
    if (MAILBOX[0] != 0x600D0001ul || MAILBOX[1] != 0x600D0002ul
        || MAILBOX[2] != 0x600D0003ul || MAILBOX[3] != 0x600D0004ul
        || MAILBOX[8] != 0x600D0005ul) {
        dump_mailbox("phase-markers-incomplete", rc, exits);
        return 19;
    }
    if (!(MAILBOX[4] & (1u << 5))) {
        dump_mailbox("disposition-ecx", rc, exits);
        return 20;                      /* disposition's ECX */
    }
    if (exits < 7) {
        dump_mailbox("exit-count", rc, exits);
        return 21;
    }

    tinycvirt_x86_vcpu_destroy(&vcpu);
    tinycvirt_x86_vm_destroy(&vm);
    dump_mailbox("all-phases", rc, exits);
    tinycplat_puts("VIRTX86KVM-OK exits=");
    tinycplat_print_dec((long)exits);
    tinycplat_puts("\n");
    return 0;
}
