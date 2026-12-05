/* secfwcca.c - the framework's CCA class, at the evidence
 * level this machine supports (the round-142 level: encoding
 * plus negative path - this qemu has no RME, so no RMM can be
 * resident, and nothing here claims one ran).  What is proven
 * by running is the framework's own dispatch over the RMI
 * class, through the monitor's RMI station:
 *
 *   - the class decoder puts the RMI function ids in the RMI
 *     class, the OP-TEE ids in the component classes, and the
 *     monitor's own ids outside every framework class
 *     (encoding-level assertions, in the payload);
 *   - a handler registered for RMI_VERSION answers it in
 *     place with its own fabricated version block - the host
 *     wrapper, which reports TINYCSEC_E_NO_RMM whenever the
 *     range answers SMC_UNK, instead returns success with
 *     the fabricated version, which is the proof the
 *     framework (not any RMM) took the call;
 *   - a passthrough handler for RMI_FEATURES forwards, finds
 *     no backend (tinycsecfw_forward reports
 *     TINYCSEC_E_NO_RMM inside the handler), and the call
 *     still completes as TINYCSEC_E_NO_RMM at the wrapper -
 *     the negative path, through the framework;
 *   - an unregistered RMI id gets the standard unknown
 *     return and the same wrapper report.
 *
 * The payload is the monitor (EL3) with the framework
 * installed; the checks run in the non-secure world it drops
 * into, where a host's RMI calls belong.  Exit is the stub's
 * FID with the failure count.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycsecfw.h"

#define SMC_TABLE ((volatile uint64_t *)0x400FF000)
#define EXIT_FID 0x840000F2u
#define NS_STACK 0x40500000u

#define FAKE_RMI_VERSION ((1u << 16) | 0u) /* RMI 1.0 packing */

typedef void (*enter_world_fn)(struct tinycvirt_a64_smc_frame *);

static int failures;

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("SECFWCCA-FAIL ");
        tinycplat_puts(what);
        tinycplat_puts("\n");
        failures++;
    }
}

static void ns_exit(int code)
{
    struct tinycvirt_a64_smc_args a;

    a.x[0] = EXIT_FID;
    a.x[1] = (uint64_t)code;
    a.x[2] = a.x[3] = a.x[4] = a.x[5] = a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
}

/* The framework's own answer for RMI_VERSION: a fabricated
 * version block, plainly the handler's, not an RMM's. */
static int rmi_local_entries;

static enum tinycsec_decision rmi_local_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase != TINYCSEC_PHASE_REQUEST)
        return TINYCSEC_FORWARD;
    rmi_local_entries++;
    ev->frame->x[0] = TINYCSEC_RMI_SUCCESS;
    ev->frame->x[1] = FAKE_RMI_VERSION;
    ev->frame->x[2] = FAKE_RMI_VERSION;
    return TINYCSEC_ANSWER;
}

static void check_classes(void)
{
    check(tinycsecfw_class_of(TINYCSEC_RMI_VERSION) ==
              TINYCSECFW_CLASS_RMI,
          "RMI_VERSION is the RMI class");
    check(tinycsecfw_class_of(TINYCSEC_RMI_REC_ENTER) ==
              TINYCSECFW_CLASS_RMI,
          "RMI_REC_ENTER is the RMI class");
    check(tinycsecfw_class_of(0xC4000300u) ==
              TINYCSECFW_CLASS_OTHER,
          "outside the RMI number range is not the RMI class");
    check(tinycsecfw_class_of(TINYCSEC_OPTEE_SMC_GET_OS_REVISION) ==
              TINYCSECFW_CLASS_COMPONENT_FAST,
          "OP-TEE fastcall is the fast component class");
    check(tinycsecfw_class_of(0x32000004u) ==
              TINYCSECFW_CLASS_COMPONENT_YIELD,
          "SMC32 Trusted OS call is the yield component class");
    check(tinycsecfw_class_of(0x84000000u) ==
              TINYCSECFW_CLASS_OTHER,
          "PSCI_VERSION is the monitor's own, no framework class");
}

static void ns_main(void)
{
    const struct tinycsecfw_state *st = tinycsecfw_state();
    struct tinycvirt_a64_smc_args a;
    uint32_t lower = 0, higher = 0;
    uint64_t value = 0;
    int rc;
    int i;

    check_classes();

    /* Positive control: the monitor itself answers PSCI, and
     * the framework is not offered it (different range). */
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 0x84000000u; /* PSCI_VERSION */
    tinycvirt_a64_smc_call(&a);
    check(a.x[0] == 0x00010001u, "monitor answers PSCI_VERSION");
    check(st->offered == 0, "PSCI was not offered to the framework");

    /* The framework takes RMI_VERSION itself. */
    check(tinycsecfw_register_fid(TINYCSEC_RMI_VERSION,
                                  rmi_local_handler, 0) >= 0,
          "register RMI_VERSION handler");
    rc = tinycsec_rmi_version(FAKE_RMI_VERSION, &lower, &higher);
    check(rc == 0 && lower == FAKE_RMI_VERSION &&
              higher == FAKE_RMI_VERSION,
          "framework answered RMI_VERSION with its own block");
    check(rmi_local_entries == 1, "RMI handler ran once");

    /* The negative path, through the framework. */
    check(tinycsecfw_register_fid(TINYCSEC_RMI_FEATURES,
                                  tinycsecfw_passthrough, 0) >= 0,
          "register RMI_FEATURES passthrough");
    rc = tinycsec_rmi_features(0, &value);
    check(rc == TINYCSEC_E_NO_RMM,
          "forwarded RMI call finds no backend");

    /* Unregistered RMI id: standard unknown, same report. */
    rc = tinycsec_rmi_granule_delegate(0x50000000u);
    check(rc == TINYCSEC_E_NO_RMM,
          "unregistered RMI call answers unknown");

    check(st->offered == 3 && st->dispatched == 2 &&
              st->answered == 2 && st->unknown == 1 &&
              st->forwarded == 0 && st->responses == 0,
          "framework ledger is exact");

    if (!failures)
        tinycplat_puts("SECFWCCA-OK\n");
    ns_exit(failures ? 3 : 0);
}

int main(void)
{
    struct tinycvirt_a64_smc_frame nsf;
    enter_world_fn enter_world;
    int i;

    tinycplat_console_bringup(0);
    SMC_TABLE[2] = (uint64_t)(void *)tinycsec_dispatch;
    tinycsec_monitor_init();
    tinycsec_secure_window_set(0x0E000000, 0x01000000);

    check(tinycsecfw_install() == 0, "framework install");
    if (failures) {
        tinycplat_puts("SECFWCCA-FAIL monitor-side setup\n");
        for (;;) { }
    }

    for (i = 0; i < 31; i++)
        nsf.x[i] = 0;
    nsf.sp = NS_STACK;
    nsf.elr = (uint64_t)ns_main;
    nsf.spsr = 0x3C5;
    nsf.esr = 0;
    nsf.world = TINYCVIRT_A64_WORLD_NONSECURE;
    enter_world = (enter_world_fn)(void *)SMC_TABLE[1];
    enter_world(&nsf);
    return 0;
}
