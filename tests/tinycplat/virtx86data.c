/* x86_64 VT-x at the data level: everything in the layer
 * that does not need VMX operation, driven as real code on
 * synthetic state.  This is leg (a) of the VT-x verification
 * split - it runs unconditionally, in CI and in the suite,
 * on any machine, because none of it executes a VMX
 * instruction:
 *
 *   - the basic-exit-reason decode table, called directly
 *     (the run loop calls the same function on the value it
 *     read from the VMCS);
 *   - the injection staging: inject_irq / inject_exception
 *     are pure writes of the VM-entry information encoding
 *     into the vCPU object - vector, type, valid bit, the
 *     error-code bit - asserted field by field;
 *   - the interception chain's semantics: a recording
 *     backend observes RESUME / TERMINATE / FORWARD
 *     branching, the ctx pass-through, the once-per-exit
 *     rule, and the standard disposition for every reason
 *     whose disposition does not advance the guest RIP
 *     (INTERRUPT resumes; HLT, EXCEPTION, MMIO, SHUTDOWN
 *     and UNKNOWN stop).
 *
 * What is deliberately NOT here, because it is inseparable
 * from VMX operation and belongs to the launch-loop leg
 * (virtx86kvm.c, routes A/B of the ladder):
 *
 *   - vm_create's VMXON sequence and vcpu_create's VMCS
 *     setup (VMWRITE), and the run loop itself: the entry
 *     (VMLAUNCH / VMRESUME), its VMREAD harvest of the exit
 *     fields, and the delivery of staged injections through
 *     the VM-entry fields;
 *   - the disposition branches that advance RIP (CPUID,
 *     IO, MSR, HYPERCALL): advancing goes through VMREAD /
 *     VMWRITE of the guest RIP field, so those branches
 *     cannot execute without a current VMCS;
 *   - ept_invalidate (INVEPT).
 *
 * virtx86.c covers the rest of the data level (probe and
 * vm_create refusal, the page pool, the EPT builder, the
 * pure control adjustments, the VMCS field encodings).
 * Prints VIRTX86DATA-OK and returns 0 when all holds.
 */
#include "tinycvirt.h"

/* the decode lives on the library's internal surface
 * (tinycvirt-internal.h); the staged include set does not
 * carry that header, so the hook is declared here */
enum tinycvirt_exit_reason __tinycvirt_x86_decode_reason(
    uint32_t basic);

static struct tinycvirt_x86_vcpu vcpu;

#define FAIL(code) return (code)

static void fresh_vcpu(void)
{
    /* the -none runtime archive provides no memory
     * functions; the layer zeroes with its own loops
     * (tinycvirt-internal.h) and so does this payload */
    unsigned char *p = (unsigned char *)&vcpu;
    unsigned long i;
    for (i = 0; i < sizeof vcpu; i++)
        p[i] = 0;
}

/* ---------------- the recording backend ---------------- */

static int backend_calls;
static void *backend_ctx_seen;
static enum tinycvirt_exit_decision backend_decision;
static int backend_magic;

static enum tinycvirt_exit_decision recording_backend(
    struct tinycvirt_x86_vcpu *v, void *ctx)
{
    (void)v;
    backend_calls++;
    backend_ctx_seen = ctx;
    return backend_decision;
}

/* ---------------- main ---------------- */

int main(void)
{
    int rc;

    tinycplat_console_bringup(0);

    /* ---- the decode table, against the SDM basic reasons */
    if (__tinycvirt_x86_decode_reason(0) != TINYCVIRT_EXIT_EXCEPTION)
        FAIL(11);
    if (__tinycvirt_x86_decode_reason(1) != TINYCVIRT_EXIT_INTERRUPT)
        FAIL(12);
    if (__tinycvirt_x86_decode_reason(2) != TINYCVIRT_EXIT_SHUTDOWN)
        FAIL(13);
    if (__tinycvirt_x86_decode_reason(10) != TINYCVIRT_EXIT_CPUID)
        FAIL(14);
    if (__tinycvirt_x86_decode_reason(12) != TINYCVIRT_EXIT_HLT)
        FAIL(15);
    if (__tinycvirt_x86_decode_reason(18) != TINYCVIRT_EXIT_HYPERCALL)
        FAIL(16);
    if (__tinycvirt_x86_decode_reason(30) != TINYCVIRT_EXIT_IO)
        FAIL(17);
    if (__tinycvirt_x86_decode_reason(31) != TINYCVIRT_EXIT_MSR)
        FAIL(18);
    if (__tinycvirt_x86_decode_reason(32) != TINYCVIRT_EXIT_MSR)
        FAIL(19);
    if (__tinycvirt_x86_decode_reason(48) != TINYCVIRT_EXIT_MMIO)
        FAIL(20);
    if (__tinycvirt_x86_decode_reason(49) != TINYCVIRT_EXIT_MMIO)
        FAIL(21);
    /* reasons the layer names but does not decode, and
     * values outside the table, land on UNKNOWN */
    if (__tinycvirt_x86_decode_reason(28) != TINYCVIRT_EXIT_UNKNOWN)
        FAIL(22);                   /* CR access */
    if (__tinycvirt_x86_decode_reason(7) != TINYCVIRT_EXIT_UNKNOWN)
        FAIL(23);                   /* interrupt window */
    if (__tinycvirt_x86_decode_reason(999) != TINYCVIRT_EXIT_UNKNOWN)
        FAIL(24);

    /* ---- injection staging: the entry-info encoding ---- */
    fresh_vcpu();
    tinycvirt_x86_vcpu_inject_irq(&vcpu, 48);
    if (vcpu.inject_info != (48u | (1u << 31)))
        FAIL(25);
    if (vcpu.inject_has_error || !vcpu.inject_pending)
        FAIL(26);
    fresh_vcpu();
    tinycvirt_x86_vcpu_inject_irq(&vcpu, 0x1F0);
    if (vcpu.inject_info != (0xF0u | (1u << 31)))
        FAIL(27);                   /* the vector is 8 bits */
    fresh_vcpu();
    tinycvirt_x86_vcpu_inject_exception(&vcpu, 6, 0, 0);
    if (vcpu.inject_info != (6u | (3u << 8) | (1u << 31)))
        FAIL(28);                   /* type 3: hardware exc. */
    if (vcpu.inject_has_error || !vcpu.inject_pending)
        FAIL(29);
    fresh_vcpu();
    tinycvirt_x86_vcpu_inject_exception(&vcpu, 14, 1, 0x1234);
    if (vcpu.inject_info
        != (14u | (3u << 8) | (1u << 31) | (1u << 11)))
        FAIL(30);                   /* bit 11: pushes error */
    if (!vcpu.inject_has_error || vcpu.inject_error != 0x1234)
        FAIL(31);
    if (!vcpu.inject_pending)
        FAIL(32);

    /* ---- the run loop's control flags ---- */
    fresh_vcpu();
    tinycvirt_x86_vcpu_terminate(&vcpu);
    if (!vcpu.terminate || vcpu.pause)
        FAIL(33);
    fresh_vcpu();
    tinycvirt_x86_vcpu_pause(&vcpu);
    if (!vcpu.pause || vcpu.terminate)
        FAIL(34);

    /* ---- the interception chain ---- */

    /* backend RESUME: forward returns "resume" and the
     * disposition never runs - a HYPERCALL exit's rax would
     * have become ~0 under the disposition */
    fresh_vcpu();
    backend_calls = 0;
    backend_ctx_seen = 0;
    backend_decision = TINYCVIRT_EXIT_RESUME;
    tinycvirt_x86_exit_backend_register(recording_backend,
                                        &backend_magic);
    vcpu.exit.reason = TINYCVIRT_EXIT_HYPERCALL;
    vcpu.regs.rax = 0x1111;
    rc = tinycvirt_x86_exit_forward(&vcpu);
    if (rc != 0)
        FAIL(35);
    if (backend_calls != 1 || backend_ctx_seen != &backend_magic)
        FAIL(36);
    if (vcpu.regs.rax != 0x1111)
        FAIL(37);                   /* disposition bypassed */
    if (!vcpu.exit.forwarded)
        FAIL(38);

    /* backend TERMINATE: forward reports the stop */
    fresh_vcpu();
    backend_calls = 0;
    backend_decision = TINYCVIRT_EXIT_TERMINATE;
    vcpu.exit.reason = TINYCVIRT_EXIT_HYPERCALL;
    vcpu.regs.rax = 0x2222;
    rc = tinycvirt_x86_exit_forward(&vcpu);
    if (rc == 0)
        FAIL(39);
    if (backend_calls != 1 || vcpu.regs.rax != 0x2222)
        FAIL(40);

    /* backend FORWARD onto the INTERRUPT disposition, which
     * resumes; and the chain runs at most once per exit: a
     * second forward on the same exit answers at once,
     * without the backend */
    fresh_vcpu();
    backend_calls = 0;
    backend_decision = TINYCVIRT_EXIT_FORWARD;
    vcpu.exit.reason = TINYCVIRT_EXIT_INTERRUPT;
    rc = tinycvirt_x86_exit_forward(&vcpu);
    if (rc != 0)
        FAIL(41);
    if (backend_calls != 1)
        FAIL(42);
    rc = tinycvirt_x86_exit_forward(&vcpu);
    if (rc != 0)
        FAIL(43);
    if (backend_calls != 1)
        FAIL(44);                   /* not re-entered */

    /* backend FORWARD onto stop dispositions */
    fresh_vcpu();
    backend_calls = 0;
    backend_decision = TINYCVIRT_EXIT_FORWARD;
    vcpu.exit.reason = TINYCVIRT_EXIT_HLT;
    if (tinycvirt_x86_exit_forward(&vcpu) == 0)
        FAIL(45);
    if (backend_calls != 1)
        FAIL(46);
    fresh_vcpu();
    backend_calls = 0;
    vcpu.exit.reason = TINYCVIRT_EXIT_MMIO;
    if (tinycvirt_x86_exit_forward(&vcpu) == 0)
        FAIL(47);
    if (backend_calls != 1)
        FAIL(48);

    /* no backend at all: the disposition answers directly */
    tinycvirt_x86_exit_backend_register(0, 0);
    fresh_vcpu();
    vcpu.exit.reason = TINYCVIRT_EXIT_INTERRUPT;
    if (tinycvirt_x86_exit_forward(&vcpu) != 0)
        FAIL(49);
    fresh_vcpu();
    vcpu.exit.reason = TINYCVIRT_EXIT_EXCEPTION;
    if (tinycvirt_x86_exit_forward(&vcpu) == 0)
        FAIL(50);
    fresh_vcpu();
    vcpu.exit.reason = TINYCVIRT_EXIT_UNKNOWN;
    if (tinycvirt_x86_exit_forward(&vcpu) == 0)
        FAIL(51);
    fresh_vcpu();
    vcpu.exit.reason = TINYCVIRT_EXIT_SHUTDOWN;
    if (tinycvirt_x86_exit_forward(&vcpu) == 0)
        FAIL(52);

    tinycplat_puts("VIRTX86DATA-OK\n");
    return 0;
}
