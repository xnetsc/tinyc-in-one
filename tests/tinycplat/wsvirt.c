/* tinycplat-ev + tinycvirt test: the hat scenario and the
 * run-budget acceptance (tinycplat-ev.h, tinycvirt.h).
 *
 * Hat phase: a guest runs on a vCPU flow.  At a defined point
 * the guest asks for a verdict (hypercall).  The exit callback
 * pauses the vCPU and sets ev_ask; the vCPU flow's run() returns
 * PAUSED and the flow waits on ev_verdict.  A management flow
 * wakes on ev_ask, does visible work (counted), writes the
 * verdict into the shared mailbox and sets ev_verdict; the
 * vCPU flow wakes, re-enters run(), and the guest observes the
 * verdict and finishes.  While the vCPU flow waited, the
 * management flow's work counter advanced - the wait blocked
 * the flow, not the CPU.
 *
 * Budget phase (the fairness acceptance): a second guest is a
 * pure spinner that never hypercalls and never exits
 * voluntarily.  The only exits are physical-timer exits, and
 * the callback never yields: run() itself returns
 * TINYCVIRT_RUN_YIELDED when the vCPU's run budget expires -
 * the library default of TINYCVIRT_BUDGET_DEFAULT_MS (20 ms)
 * for the first 30 slices, then an explicit per-vCPU override
 * to 60 ms for the next 30.  The vCPU flow records the
 * management counter and a timestamp at every yield: the
 * management counter must strictly increase between
 * consecutive slices (the management flow got the CPU every
 * time), and the slice durations are reconciled against the
 * budget in force - no slice may run ten times over its
 * budget, the two halves' average slices must sit at the
 * 20 ms and 60 ms settings' orders of magnitude.
 *
 * Per-architecture notes:
 *   aarch64: EL2 host (the EL2-retaining stub).  Physical IRQs
 *     route to EL2 as exits by HCR; the budget is measured on
 *     CNTPCT and the timer exits are its check points;
 *     yield_arm is a no-op here.
 *   riscv64: HS host (stubs/riscv64-wsvirt-stub.S).  The stub's
 *     M handler forwards the machine timer as STIP at a 10 ms
 *     period and shadows the M-mode CSRs the platform mask
 *     discipline touches (see the stub).  The budget is
 *     measured on the CLINT mtime and the STIP exits are its
 *     check points; the host consumes each forwarded tick by
 *     writing the next tick instant to stimecmp
 *     (wsvirt-rv-stimecmp.s).
 *   x86_64: the budget needs external-interrupt exiting, which
 *     tinycvirt_x86_vcpu_yield_arm() programs.  TCG has no VMX:
 *     the payload prints WSVIRT-NOVMX and returns 0 there; the
 *     real run is run_kvm_wsvirt.sh on a KVM host.
 *
 * Prints WSVIRT-OK and returns 0 when every phase holds.
 */
#include "tinycplat.h"
#include "tinycplat-ev.h"
#include "tinycvirt.h"

#define MB_VERDICT 1
#define MB_RESUMED 2
#define MB_PROG    3
#define MB_PROG2   4
#define MB_GFAIL   7

#define BUDGET_SAMPLES 60

static struct tinycplat_ev ev_ask, ev_verdict;
static struct tinycplat_sched sched;
static volatile int hat_done, phase2_done;
static volatile unsigned long mgmt_counter;
static volatile unsigned long mgmt_hat_units;
static volatile unsigned long paused_count, verdict_waits;
static volatile long run_fail;
static unsigned long samples[BUDGET_SAMPLES];
static unsigned long slice_ts[BUDGET_SAMPLES + 1];
static volatile unsigned n_samples;
static volatile unsigned long interrupt_exits;

static int stop_hat(void *ctx)
{
    (void)ctx;
    return hat_done;
}

static int stop_phase2(void *ctx)
{
    (void)ctx;
    return phase2_done;
}

/* The management flow: identical on every architecture.  It
 * answers the hat phase's ask with counted work and a verdict,
 * then does continuous countable work for the budget phase. */
static void fn_mgmt(void *arg)
{
    int i;
    (void)arg;
    if (tinycplat_ev_wait(&ev_ask, TINYCPLAT_EV_FOREVER) ==
        TINYCPLAT_EV_OK) {
        for (i = 0; i < 10; i++) {
            mgmt_hat_units++;
            tinycplat_flow_yield();
        }
#if defined(__aarch64__)
        ((volatile uint64_t *)0x41000000ul)[MB_VERDICT] = 0xACCE55ul;
#elif defined(__riscv) && __riscv_xlen == 64
        ((volatile uint64_t *)0x81000000ul)[MB_VERDICT] = 0xACCE55ul;
#elif defined(__x86_64__)
        ((volatile uint64_t *)0x400000ul)[MB_VERDICT] = 0xACCE55ul;
#endif
        tinycplat_ev_set(&ev_verdict);
    }
    for (;;) {
        mgmt_counter++;
        tinycplat_flow_yield();
    }
}

static unsigned char stack_mgmt[32768];

#if defined(__aarch64__)
/* ================= aarch64 (EL2 host) ================= */

#define CODE_BASE 0x40100000ul
#define CODE_SIZE 0x200000ul
#define RAM_BASE  0x41000000ul
#define RAM_SIZE  0x1000000ul
#define GUEST_STACK 0x42000000ul
#define MAILBOX ((volatile uint64_t *)RAM_BASE)

static struct tinycvirt_vm vm;
static struct tinycvirt_vcpu vcpu;
static uint8_t s2_pool[1024 * 1024] __attribute__((aligned(8192)));
static unsigned char stack_vcpu[65536];

static void guest_hvc(unsigned long fn)
{
    struct tinycvirt_a64_smc_args a;
    int i;
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = fn;
    tinycvirt_a64_hvc_call(&a);
}

static void guest_main(void)
{
    unsigned long k;
    int cp;

    for (cp = 0; cp < 3; cp++) {
        for (k = 0; k < 200000ul; k++)
            MAILBOX[MB_PROG]++;
        guest_hvc(1);                       /* progress checkpoint */
    }
    guest_hvc(2);                           /* ask for the verdict */
    while (MAILBOX[MB_VERDICT] != 0xACCE55ul)
        ;                                   /* resumed once decided */
    MAILBOX[MB_RESUMED] = 1;
    for (k = 0; k < 200000ul; k++)
        MAILBOX[MB_PROG]++;
    guest_hvc(9);                           /* done */
    for (;;)
        ;
}

static void guest2_main(void)
{
    for (;;)
        MAILBOX[MB_PROG2]++;
}

static unsigned long now_ms(void)
{
    return (unsigned long)(tinycplat_cntpct()
                           / (tinycplat_cntfrq() / 1000));
}

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_vcpu *v,
                                            void *ctx)
{
    (void)ctx;
    if (v->exit.reason == TINYCVIRT_EXIT_INTERRUPT) {
        /* counted, then forwarded: the standard disposition
         * lets the platform interrupt world consume the
         * physical line before the guest resumes */
        interrupt_exits++;
        return TINYCVIRT_EXIT_FORWARD;
    }
    if (v->exit.reason != TINYCVIRT_EXIT_HYPERCALL)
        return TINYCVIRT_EXIT_TERMINATE;
    switch (v->regs.x[0]) {
    case 1:
        return TINYCVIRT_EXIT_RESUME;
    case 2:
        tinycvirt_vcpu_pause(v);
        tinycplat_ev_set(&ev_ask);
        return TINYCVIRT_EXIT_RESUME;
    case 9:
        return TINYCVIRT_EXIT_TERMINATE;
    default:
        return TINYCVIRT_EXIT_TERMINATE;
    }
}

static void fn_vcpu(void *arg)
{
    int rc;
    (void)arg;
    tinycvirt_a64_vcpu_yield_arm(&vcpu);
    for (;;) {
        rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
        if (rc == TINYCVIRT_RUN_PAUSED) {
            paused_count++;
            if (tinycplat_ev_wait(&ev_verdict, TINYCPLAT_EV_FOREVER) !=
                TINYCPLAT_EV_OK) {
                run_fail = 61;
                break;
            }
            verdict_waits++;
            continue;
        }
        if (rc == TINYCVIRT_RUN_YIELDED) {
            tinycplat_flow_yield();
            continue;
        }
        if (rc == TINYCVIRT_RUN_TERMINATED)
            break;
        run_fail = rc;
        break;
    }
    hat_done = 1;
}

static void fn_vcpu2(void *arg)
{
    int rc;
    (void)arg;
    tinycvirt_a64_vcpu_yield_arm(&vcpu);
    for (;;) {
        rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
        if (rc == TINYCVIRT_RUN_YIELDED) {
            if (n_samples < BUDGET_SAMPLES) {
                samples[n_samples] = mgmt_counter;
                slice_ts[n_samples + 1] = now_ms();
            }
            n_samples++;
            if (n_samples == 30)
                tinycvirt_a64_vcpu_set_budget(&vcpu, 60);
            if (n_samples >= BUDGET_SAMPLES) {
                tinycvirt_vcpu_terminate(&vcpu);
                rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
                if (rc != TINYCVIRT_RUN_TERMINATED)
                    run_fail = 62;
                break;
            }
            tinycplat_flow_yield();
            continue;
        }
        if (rc == TINYCVIRT_RUN_TERMINATED)
            break;
        run_fail = rc;
        break;
    }
    phase2_done = 1;
}

int main(void)
{
    struct tinycplat_irq_options opts;
    struct tinycplat_flow f_mgmt, f_vcpu, f_vcpu2;
    unsigned long off;
    unsigned i;
    int rc;

    tinycplat_console_bringup(0);
    for (i = 0; i < 16; i++)
        MAILBOX[i] = 0;
    tinycplat_ev_init(&ev_ask, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_verdict, TINYCPLAT_EV_MANUAL);

    opts.timer_hz = 100;
    opts.controller = 0;
    opts.enable_on_finish = 1;
    opts.tick_fn = 0;
    opts.tick_ctx = 0;
    if (tinycplat_irq_bringup(&opts))
        return 11;
    tinycplat_sched_init(&sched);

    if (!tinycvirt_supported())
        return 12;
    rc = tinycvirt_vm_create(&vm, s2_pool, sizeof s2_pool, 1);
    if (rc != TINYCVIRT_OK)
        return 13;
    for (off = 0; off < CODE_SIZE; off += 4096) {
        rc = tinycvirt_vm_map(&vm, CODE_BASE + off, CODE_BASE + off,
                                  TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return 14;
    }
    for (off = 0; off < RAM_SIZE; off += 4096) {
        rc = tinycvirt_vm_map(&vm, RAM_BASE + off, RAM_BASE + off,
                                  TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return 15;
    }
    rc = tinycvirt_vcpu_create(&vm, &vcpu);
    if (rc != TINYCVIRT_OK)
        return 16;

    if (tinycplat_flow_init(&f_mgmt, &sched, fn_mgmt, 0,
                            stack_mgmt, sizeof stack_mgmt))
        return 17;
    if (tinycplat_flow_init(&f_vcpu, &sched, fn_vcpu, 0,
                            stack_vcpu, sizeof stack_vcpu))
        return 18;
    tinycvirt_vcpu_reset(&vcpu, (unsigned long)guest_main,
                             GUEST_STACK);
    tinycplat_sched_run(&sched, stop_hat, 0);
    if (run_fail)
        return 19;
    if (MAILBOX[MB_RESUMED] != 1 || MAILBOX[MB_VERDICT] != 0xACCE55ul)
        return 20;
    if (paused_count < 1 || verdict_waits != 1 || mgmt_hat_units != 10)
        return 21;
    if (MAILBOX[MB_PROG] < 600000ul)
        return 22;
    tinycplat_puts("WSVIRT-HAT-OK prog=");
    tinycplat_print_dec((long)MAILBOX[MB_PROG]);
    tinycplat_puts(" mgmt-hat=");
    tinycplat_print_dec((long)mgmt_hat_units);
    tinycplat_puts("\n");

    /* budget phase */
    n_samples = 0;
    slice_ts[0] = now_ms();
    if (tinycplat_flow_init(&f_vcpu2, &sched, fn_vcpu2, 0,
                            stack_vcpu, sizeof stack_vcpu))
        return 23;
    tinycvirt_vcpu_reset(&vcpu, (unsigned long)guest2_main,
                             GUEST_STACK);
    tinycplat_sched_run(&sched, stop_phase2, 0);
    if (run_fail)
        return 24;
    if (n_samples < BUDGET_SAMPLES)
        return 25;
    for (i = 1; i < BUDGET_SAMPLES; i++)
        if (samples[i] <= samples[i - 1])
            return 26;      /* the management flow starved */
    {
        unsigned long sum1 = slice_ts[30] - slice_ts[0];
        unsigned long sum2 = slice_ts[BUDGET_SAMPLES] - slice_ts[30];
        unsigned j;
        for (j = 1; j <= BUDGET_SAMPLES; j++) {
            unsigned long lim = j <= 30 ? 200 : 600;
            if (slice_ts[j] - slice_ts[j - 1] > lim)
                return 27;  /* a slice ran 10x over its budget */
        }
        if (sum1 < 240 || sum1 > 6000)
            return 28;      /* not the 20 ms default's order */
        if (sum2 < sum1 + 600)
            return 29;      /* the 60 ms override had no effect */
        if (MAILBOX[MB_PROG2] < 100000ul)
            return 30;
        tinycplat_puts("WSVIRT-BUDGET-OK samples=");
        tinycplat_print_dec((long)n_samples);
        tinycplat_puts(" mgmt=");
        tinycplat_print_dec((long)mgmt_counter);
        tinycplat_puts(" guest=");
        tinycplat_print_dec((long)MAILBOX[MB_PROG2]);
        tinycplat_puts(" avg1=");
        tinycplat_print_dec((long)(sum1 / 30));
        tinycplat_puts(" avg2=");
        tinycplat_print_dec((long)(sum2 / 30));
        tinycplat_puts("\n");
    }
    tinycplat_puts("WSVIRT-OK\n");
    return 0;
}
#endif /* __aarch64__ */

#if defined(__riscv) && __riscv_xlen == 64
/* ================= riscv64 (HS host) ================= */

#define CODE_BASE 0x80200000ul
#define CODE_SIZE 0x200000ul
#define RAM_BASE  0x81000000ul
#define RAM_SIZE  0x1000000ul
#define GUEST_STACK 0x82000000ul
#define MAILBOX ((volatile uint64_t *)RAM_BASE)
#define STIP_MAILBOX ((volatile unsigned long *)0x803FF000ul)
#define CLINT_MTIMECMP ((volatile unsigned long *)0x2004000ul)
#define CLINT_MTIME ((volatile unsigned long *)0x200BFF8ul)
#define STIP_PERIOD 100000ul    /* 10 ms at the CLINT's 10 MHz */

void ws_rv_stimecmp_write(unsigned long v);

static struct tinycvirt_vm vm;
static struct tinycvirt_vcpu vcpu;
static uint8_t g_pool[512 * 1024] __attribute__((aligned(16384)));
static unsigned char stack_vcpu[65536];

static void guest_ecall(unsigned long fn)
{
    struct tinycvirt_rv_ecall_args a;
    int i;
    for (i = 0; i < 8; i++)
        a.a[i] = 0;
    a.a[0] = fn;
    tinycvirt_rv_ecall(&a);
}

static void guest_main(void)
{
    unsigned long k;
    int cp;

    for (cp = 0; cp < 3; cp++) {
        for (k = 0; k < 200000ul; k++)
            MAILBOX[MB_PROG]++;
        guest_ecall(1);
    }
    guest_ecall(2);
    while (MAILBOX[MB_VERDICT] != 0xACCE55ul)
        ;
    MAILBOX[MB_RESUMED] = 1;
    for (k = 0; k < 200000ul; k++)
        MAILBOX[MB_PROG]++;
    guest_ecall(9);
    for (;;)
        ;
}

static void guest2_main(void)
{
    for (;;)
        MAILBOX[MB_PROG2]++;
}

static unsigned long now_ms(void)
{
    return (unsigned long)(tinycplat_clint_mtime() / 10000ul);
}

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_vcpu *v,
                                            void *ctx)
{
    (void)ctx;
    if (v->exit.reason == TINYCVIRT_EXIT_INTERRUPT) {
        /* the forwarded machine timer (STIP): consume the
         * tick by pointing stimecmp at the next tick instant
         * (the mtimecmp the stub's forwarder just advanced)
         * and resume - the run budget, not the callback, is
         * what ends the slice */
        ws_rv_stimecmp_write(*CLINT_MTIMECMP);
        interrupt_exits++;
        return TINYCVIRT_EXIT_RESUME;
    }
    if (v->exit.reason != TINYCVIRT_EXIT_HYPERCALL)
        return TINYCVIRT_EXIT_TERMINATE;
    switch (v->regs.a0) {
    case 1:
        v->regs.pc += 4;
        return TINYCVIRT_EXIT_RESUME;
    case 2:
        tinycvirt_vcpu_pause(v);
        tinycplat_ev_set(&ev_ask);
        v->regs.pc += 4;
        return TINYCVIRT_EXIT_RESUME;
    case 9:
        return TINYCVIRT_EXIT_TERMINATE;
    default:
        return TINYCVIRT_EXIT_TERMINATE;
    }
}

static void fn_vcpu(void *arg)
{
    int rc;
    (void)arg;
    tinycvirt_rv_vcpu_yield_arm(&vcpu);
    for (;;) {
        rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
        if (rc == TINYCVIRT_RUN_PAUSED) {
            paused_count++;
            if (tinycplat_ev_wait(&ev_verdict, TINYCPLAT_EV_FOREVER) !=
                TINYCPLAT_EV_OK) {
                run_fail = 61;
                break;
            }
            verdict_waits++;
            continue;
        }
        if (rc == TINYCVIRT_RUN_YIELDED) {
            tinycplat_flow_yield();
            continue;
        }
        if (rc == TINYCVIRT_RUN_TERMINATED)
            break;
        run_fail = rc;
        break;
    }
    hat_done = 1;
}

static void fn_vcpu2(void *arg)
{
    int rc;
    (void)arg;
    tinycvirt_rv_vcpu_yield_arm(&vcpu);
    for (;;) {
        rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
        if (rc == TINYCVIRT_RUN_YIELDED) {
            if (n_samples < BUDGET_SAMPLES) {
                samples[n_samples] = mgmt_counter;
                slice_ts[n_samples + 1] = now_ms();
            }
            n_samples++;
            if (n_samples == 30)
                tinycvirt_rv_vcpu_set_budget(&vcpu, 60);
            if (n_samples >= BUDGET_SAMPLES) {
                tinycvirt_vcpu_terminate(&vcpu);
                rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
                if (rc != TINYCVIRT_RUN_TERMINATED)
                    run_fail = 62;
                break;
            }
            tinycplat_flow_yield();
            continue;
        }
        if (rc == TINYCVIRT_RUN_TERMINATED)
            break;
        run_fail = rc;
        break;
    }
    phase2_done = 1;
}

int main(void)
{
    struct tinycplat_flow f_mgmt, f_vcpu, f_vcpu2;
    unsigned long off;
    unsigned i;
    int rc;

    tinycplat_console_bringup(0);
    /* The platform mask discipline runs against the boot
     * stub's shadow CSRs on this host (see the stub): enabling
     * interrupts sets the shadow's MIE bit, which is what the
     * ev layer's context check reads. */
    tinycplat_irq_enable();
    for (i = 0; i < 16; i++)
        MAILBOX[i] = 0;
    tinycplat_ev_init(&ev_ask, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_verdict, TINYCPLAT_EV_MANUAL);
    tinycplat_sched_init(&sched);

    /* arm the stub's timer forwarder (10 ms STIP ticks);
     * stimecmp starts parked at the first tick - its reset
     * value would pend STIP from the start */
    STIP_MAILBOX[0] = STIP_PERIOD;
    *CLINT_MTIMECMP = *CLINT_MTIME + STIP_PERIOD;
    ws_rv_stimecmp_write(*CLINT_MTIMECMP);

    rc = tinycvirt_vm_create(&vm, g_pool, sizeof g_pool);
    if (rc != TINYCVIRT_OK)
        return 11;
    for (off = 0; off < CODE_SIZE; off += 4096) {
        rc = tinycvirt_vm_map(&vm, CODE_BASE + off, CODE_BASE + off,
                                 TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return 12;
    }
    for (off = 0; off < RAM_SIZE; off += 4096) {
        rc = tinycvirt_vm_map(&vm, RAM_BASE + off, RAM_BASE + off,
                                 TINYCVIRT_S2_RWX);
        if (rc != TINYCVIRT_OK)
            return 13;
    }
    rc = tinycvirt_vcpu_create(&vm, &vcpu);
    if (rc != TINYCVIRT_OK)
        return 14;

    if (tinycplat_flow_init(&f_mgmt, &sched, fn_mgmt, 0,
                            stack_mgmt, sizeof stack_mgmt))
        return 15;
    if (tinycplat_flow_init(&f_vcpu, &sched, fn_vcpu, 0,
                            stack_vcpu, sizeof stack_vcpu))
        return 16;
    tinycvirt_vcpu_reset(&vcpu, (unsigned long)guest_main,
                            GUEST_STACK);
    tinycplat_sched_run(&sched, stop_hat, 0);
    if (run_fail)
        return 17;
    if (MAILBOX[MB_RESUMED] != 1 || MAILBOX[MB_VERDICT] != 0xACCE55ul)
        return 18;
    if (paused_count < 1 || verdict_waits != 1 || mgmt_hat_units != 10)
        return 19;
    if (MAILBOX[MB_PROG] < 600000ul)
        return 20;
    tinycplat_puts("WSVIRT-HAT-OK prog=");
    tinycplat_print_dec((long)MAILBOX[MB_PROG]);
    tinycplat_puts(" mgmt-hat=");
    tinycplat_print_dec((long)mgmt_hat_units);
    tinycplat_puts("\n");

    n_samples = 0;
    slice_ts[0] = now_ms();
    if (tinycplat_flow_init(&f_vcpu2, &sched, fn_vcpu2, 0,
                            stack_vcpu, sizeof stack_vcpu))
        return 21;
    tinycvirt_vcpu_reset(&vcpu, (unsigned long)guest2_main,
                            GUEST_STACK);
    tinycplat_sched_run(&sched, stop_phase2, 0);
    if (run_fail)
        return 22;
    if (n_samples < BUDGET_SAMPLES)
        return 23;
    for (i = 1; i < BUDGET_SAMPLES; i++)
        if (samples[i] <= samples[i - 1])
            return 24;      /* the management flow starved */
    {
        unsigned long sum1 = slice_ts[30] - slice_ts[0];
        unsigned long sum2 = slice_ts[BUDGET_SAMPLES] - slice_ts[30];
        unsigned j;
        for (j = 1; j <= BUDGET_SAMPLES; j++) {
            unsigned long lim = j <= 30 ? 200 : 600;
            if (slice_ts[j] - slice_ts[j - 1] > lim)
                return 25;  /* a slice ran 10x over its budget */
        }
        if (sum1 < 240 || sum1 > 6000)
            return 26;      /* not the 20 ms default's order */
        if (sum2 < sum1 + 600)
            return 27;      /* the 60 ms override had no effect */
        if (MAILBOX[MB_PROG2] < 100000ul)
            return 28;
        tinycplat_puts("WSVIRT-BUDGET-OK samples=");
        tinycplat_print_dec((long)n_samples);
        tinycplat_puts(" mgmt=");
        tinycplat_print_dec((long)mgmt_counter);
        tinycplat_puts(" guest=");
        tinycplat_print_dec((long)MAILBOX[MB_PROG2]);
        tinycplat_puts(" avg1=");
        tinycplat_print_dec((long)(sum1 / 30));
        tinycplat_puts(" avg2=");
        tinycplat_print_dec((long)(sum2 / 30));
        tinycplat_puts("\n");
    }
    tinycplat_puts("WSVIRT-OK\n");
    return 0;
}
#endif /* __riscv */

#if defined(__x86_64__)
/* ================= x86_64 (KVM host; TCG refuses) ================= */

#define MAP_TOP   0x800000ul
#define RAM_BASE  0x400000ul
#define RAM_SIZE  0x100000ul
#define MAILBOX ((volatile uint64_t *)RAM_BASE)

static struct tinycvirt_vm vm;
static struct tinycvirt_vcpu vcpu;
static uint8_t vmxon_page[4096] __attribute__((aligned(4096)));
static uint8_t vmcs_page[4096] __attribute__((aligned(4096)));
static uint8_t ept_pool[256 * 1024] __attribute__((aligned(4096)));
static unsigned char stack_vcpu[65536];

static void guest_cpuid(unsigned long leaf)
{
    uint32_t a, b, c, d;
    tinycplat_cpuid((uint32_t)leaf, 0, &a, &b, &c, &d);
}

static void guest_main(void)
{
    unsigned long k;
    int cp;

    for (cp = 0; cp < 3; cp++) {
        for (k = 0; k < 200000ul; k++)
            MAILBOX[MB_PROG]++;
        guest_cpuid(0x40000001ul);
    }
    guest_cpuid(0x40000002ul);
    while (MAILBOX[MB_VERDICT] != 0xACCE55ul)
        ;
    MAILBOX[MB_RESUMED] = 1;
    for (k = 0; k < 200000ul; k++)
        MAILBOX[MB_PROG]++;
    guest_cpuid(0x40000009ul);
    for (;;)
        ;
}

static void guest2_main(void)
{
    for (;;)
        MAILBOX[MB_PROG2]++;
}

static uint64_t tsc_hz_host;

static unsigned long now_ms(void)
{
    return (unsigned long)(tinycplat_rdtsc() / (tsc_hz_host / 1000));
}

static enum tinycvirt_exit_decision on_exit(struct tinycvirt_vcpu *v,
                                            void *ctx)
{
    (void)ctx;
    if (v->exit.reason == TINYCVIRT_EXIT_INTERRUPT) {
        /* a physical interrupt surfaced as an exit because
         * yield_arm turned external-interrupt exiting on;
         * counted only - the run budget, not the callback,
         * is what ends the slice */
        interrupt_exits++;
        return TINYCVIRT_EXIT_RESUME;
    }
    if (v->exit.reason != TINYCVIRT_EXIT_CPUID)
        return TINYCVIRT_EXIT_TERMINATE;
    switch (v->regs.rax) {
    case 0x40000001:
        tinycvirt_x86_vcpu_advance_rip(v);
        return TINYCVIRT_EXIT_RESUME;
    case 0x40000002:
        tinycvirt_vcpu_pause(v);
        tinycplat_ev_set(&ev_ask);
        tinycvirt_x86_vcpu_advance_rip(v);
        return TINYCVIRT_EXIT_RESUME;
    case 0x40000009:
        return TINYCVIRT_EXIT_TERMINATE;
    default:
        return TINYCVIRT_EXIT_TERMINATE;
    }
}

static void fn_vcpu(void *arg)
{
    int rc;
    (void)arg;
    tinycvirt_x86_vcpu_yield_arm(&vcpu);
    for (;;) {
        rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
        if (rc == TINYCVIRT_RUN_PAUSED) {
            paused_count++;
            if (tinycplat_ev_wait(&ev_verdict, TINYCPLAT_EV_FOREVER) !=
                TINYCPLAT_EV_OK) {
                run_fail = 61;
                break;
            }
            verdict_waits++;
            continue;
        }
        if (rc == TINYCVIRT_RUN_YIELDED) {
            tinycplat_flow_yield();
            continue;
        }
        if (rc == TINYCVIRT_RUN_TERMINATED)
            break;
        run_fail = rc;
        break;
    }
    hat_done = 1;
}

static void fn_vcpu2(void *arg)
{
    int rc;
    (void)arg;
    tinycvirt_x86_vcpu_yield_arm(&vcpu);
    for (;;) {
        rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
        if (rc == TINYCVIRT_RUN_YIELDED) {
            if (n_samples < BUDGET_SAMPLES) {
                samples[n_samples] = mgmt_counter;
                slice_ts[n_samples + 1] = now_ms();
            }
            n_samples++;
            if (n_samples == 30)
                tinycvirt_x86_vcpu_set_budget(&vcpu, 60);
            if (n_samples >= BUDGET_SAMPLES) {
                tinycvirt_vcpu_terminate(&vcpu);
                rc = tinycvirt_vcpu_run(&vcpu, on_exit, 0);
                if (rc != TINYCVIRT_RUN_TERMINATED)
                    run_fail = 62;
                break;
            }
            tinycplat_flow_yield();
            continue;
        }
        if (rc == TINYCVIRT_RUN_TERMINATED)
            break;
        run_fail = rc;
        break;
    }
    phase2_done = 1;
}

int main(void)
{
    struct tinycvirt_x86_vmx_caps caps;
    struct tinycplat_irq_options opts;
    struct tinycplat_flow f_mgmt, f_vcpu, f_vcpu2;
    unsigned long off;
    unsigned i;
    int rc;

    tinycplat_console_bringup(0);
    {
        /* the hypervisor vendor this payload itself runs
         * under: run_kvm_wsvirt.sh greps it so a TCG run
         * cannot pass for a KVM run */
        uint32_t a, b, c, d;
        int j, k;
        tinycplat_cpuid(0x40000000u, 0, &a, &b, &c, &d);
        (void)a;
        tinycplat_puts("hv=");
        for (j = 0; j < 3; j++) {
            uint32_t r = j == 0 ? b : j == 1 ? c : d;
            for (k = 0; k < 4; k++)
                tinycplat_serial_putc((char)(r >> (8 * k)));
        }
        tinycplat_puts("\n");
    }
    rc = tinycvirt_x86_vmx_probe(&caps);
    if (rc == TINYCVIRT_E_NODEV || !caps.supported) {
        /* TCG (and any VMX-less CPU): the named refusal.  The
         * full run happens under run_kvm_wsvirt.sh. */
        tinycplat_puts("WSVIRT-NOVMX\n");
        return 0;
    }
    for (i = 0; i < 16; i++)
        MAILBOX[i] = 0;
    tinycplat_ev_init(&ev_ask, TINYCPLAT_EV_MANUAL);
    tinycplat_ev_init(&ev_verdict, TINYCPLAT_EV_MANUAL);

    opts.timer_hz = 100;
    opts.controller = 0;
    opts.enable_on_finish = 1;
    opts.tick_fn = 0;
    opts.tick_ctx = 0;
    if (tinycplat_irq_bringup(&opts))
        return 11;
    tinycplat_sched_init(&sched);

    rc = tinycvirt_vm_create(&vm, vmxon_page, ept_pool,
                                 sizeof ept_pool);
    if (rc != TINYCVIRT_OK)
        return 12;
    for (off = 0; off < MAP_TOP; off += 4096) {
        rc = tinycvirt_vm_map(&vm, off, off,
                                  TINYCVIRT_S2_RWX
                                  | TINYCVIRT_S2_MT_WB);
        if (rc != TINYCVIRT_OK)
            return 13;
    }
    rc = tinycvirt_vcpu_create(&vm, &vcpu, vmcs_page, 0);
    if (rc != TINYCVIRT_OK)
        return 14;

    if (tinycplat_flow_init(&f_mgmt, &sched, fn_mgmt, 0,
                            stack_mgmt, sizeof stack_mgmt))
        return 15;
    if (tinycplat_flow_init(&f_vcpu, &sched, fn_vcpu, 0,
                            stack_vcpu, sizeof stack_vcpu))
        return 16;
    tinycvirt_vcpu_reset(&vcpu, (unsigned long)guest_main, 0);
    tinycplat_sched_run(&sched, stop_hat, 0);
    if (run_fail)
        return 17;
    if (MAILBOX[MB_RESUMED] != 1 || MAILBOX[MB_VERDICT] != 0xACCE55ul)
        return 18;
    if (paused_count < 1 || verdict_waits != 1 || mgmt_hat_units != 10)
        return 19;
    if (MAILBOX[MB_PROG] < 600000ul)
        return 20;
    tinycplat_puts("WSVIRT-HAT-OK prog=");
    tinycplat_print_dec((long)MAILBOX[MB_PROG]);
    tinycplat_puts(" mgmt-hat=");
    tinycplat_print_dec((long)mgmt_hat_units);
    tinycplat_puts("\n");

    {
        uint32_t a, b, c, d;
        tinycplat_cpuid(0x15, 0, &a, &b, &c, &d);
        if (a && b && c)
            tsc_hz_host = (uint64_t)c * b / a;
        else {
            tinycplat_cpuid(0x16, 0, &a, &b, &c, &d);
            if (a)
                tsc_hz_host = (uint64_t)a * 1000000ull;
        }
    }
    if (!tsc_hz_host)
        return 71;          /* no TSC rate: cannot reconcile */
    n_samples = 0;
    slice_ts[0] = now_ms();
    if (tinycplat_flow_init(&f_vcpu2, &sched, fn_vcpu2, 0,
                            stack_vcpu, sizeof stack_vcpu))
        return 21;
    tinycvirt_vcpu_reset(&vcpu, (unsigned long)guest2_main, 0);
    tinycplat_sched_run(&sched, stop_phase2, 0);
    if (run_fail)
        return 22;
    if (n_samples < BUDGET_SAMPLES)
        return 23;
    for (i = 1; i < BUDGET_SAMPLES; i++)
        if (samples[i] <= samples[i - 1])
            return 24;      /* the management flow starved */
    {
        unsigned long sum1 = slice_ts[30] - slice_ts[0];
        unsigned long sum2 = slice_ts[BUDGET_SAMPLES] - slice_ts[30];
        unsigned j;
        for (j = 1; j <= BUDGET_SAMPLES; j++) {
            unsigned long lim = j <= 30 ? 200 : 600;
            if (slice_ts[j] - slice_ts[j - 1] > lim)
                return 25;  /* a slice ran 10x over its budget */
        }
        if (sum1 < 240 || sum1 > 6000)
            return 26;      /* not the 20 ms default's order */
        if (sum2 < sum1 + 600)
            return 27;      /* the 60 ms override had no effect */
        if (MAILBOX[MB_PROG2] < 100000ul)
            return 28;
        tinycplat_puts("WSVIRT-BUDGET-OK samples=");
        tinycplat_print_dec((long)n_samples);
        tinycplat_puts(" mgmt=");
        tinycplat_print_dec((long)mgmt_counter);
        tinycplat_puts(" guest=");
        tinycplat_print_dec((long)MAILBOX[MB_PROG2]);
        tinycplat_puts(" avg1=");
        tinycplat_print_dec((long)(sum1 / 30));
        tinycplat_puts(" avg2=");
        tinycplat_print_dec((long)(sum2 / 30));
        tinycplat_puts("\n");
    }
    tinycplat_puts("WSVIRT-OK\n");
    return 0;
}
#endif /* __x86_64__ */
