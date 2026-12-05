/* cca.c - the CCA/RMI host surface, at the evidence level this
 * machine supports: the parameter blocks and function ids are
 * the RMI 1.0 interface's own (checked field by field against
 * the specification's offsets), the wrappers issue real SMCs,
 * and with no RMM resident - this qemu (8.2.2) has no RME, so
 * no RMM can run here - the monitor answers the RMI range
 * SMC_UNK and every wrapper reports TINYCSEC_E_NO_RMM, with
 * the realm setup sequence stopping at its first step and
 * reporting the stage it reached.  The monitor's own PSCI
 * version answer is the positive control that the routing
 * distinguishes the ranges.  Running a realm under a real RMM
 * needs an RME-capable qemu; the round's CHECK carries the
 * CI leg design for it.
 *
 * The payload is the monitor (EL3); the checks run in the
 * non-secure world it drops into, where a host's RMI calls
 * belong.  Exit is the stub's FID with the failure count.
 */
#include <stddef.h>

#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"

#define SMC_TABLE ((volatile uint64_t *)0x400FF000)
#define EXIT_FID 0x840000F2u
#define NS_STACK 0x40500000u

typedef void (*enter_world_fn)(struct tinycvirt_a64_smc_frame *);

static int failures;

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("CCA-FAIL ");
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

/* The interface's own layouts, offset by offset. */
static void check_layouts(void)
{
    check(sizeof(struct tinycsec_rmi_realm_params) == 0x1000,
          "realm params size");
    check(offsetof(struct tinycsec_rmi_realm_params, flags) == 0,
          "realm params flags");
    check(offsetof(struct tinycsec_rmi_realm_params, s2sz) == 0x8,
          "realm params s2sz");
    check(offsetof(struct tinycsec_rmi_realm_params, algorithm) ==
              0x30,
          "realm params algorithm");
    check(offsetof(struct tinycsec_rmi_realm_params, rpv) == 0x400,
          "realm params rpv");
    check(offsetof(struct tinycsec_rmi_realm_params, vmid) == 0x800,
          "realm params vmid");
    check(offsetof(struct tinycsec_rmi_realm_params, rtt_base) ==
              0x808,
          "realm params rtt_base");
    check(offsetof(struct tinycsec_rmi_realm_params,
                   rtt_level_start) == 0x810,
          "realm params rtt_level_start");
    check(offsetof(struct tinycsec_rmi_realm_params,
                   rtt_num_start) == 0x818,
          "realm params rtt_num_start");

    check(sizeof(struct tinycsec_rmi_rec_params) == 0x1000,
          "rec params size");
    check(offsetof(struct tinycsec_rmi_rec_params, mpidr) == 0x100,
          "rec params mpidr");
    check(offsetof(struct tinycsec_rmi_rec_params, pc) == 0x200,
          "rec params pc");
    check(offsetof(struct tinycsec_rmi_rec_params, gprs) == 0x300,
          "rec params gprs");
    check(offsetof(struct tinycsec_rmi_rec_params, num_aux) ==
              0x800,
          "rec params num_aux");

    check(sizeof(struct tinycsec_rmi_rec_run) == 0x1000,
          "rec run size");
    check(offsetof(struct tinycsec_rmi_rec_run, enter) == 0,
          "rec run enter");
    check(offsetof(struct tinycsec_rmi_rec_run, exit) == 0x800,
          "rec run exit");
    check(offsetof(struct tinycsec_rmi_rec_run, enter.gprs) ==
              0x200,
          "rec enter gprs");
    check(offsetof(struct tinycsec_rmi_rec_run, enter.gicv3_hcr) ==
              0x300,
          "rec enter gicv3_hcr");
    check(offsetof(struct tinycsec_rmi_rec_run, exit.esr) == 0x900,
          "rec exit esr");
    check(offsetof(struct tinycsec_rmi_rec_run, exit.gprs) == 0xA00,
          "rec exit gprs");

    check(TINYCSEC_RMI_VERSION == 0xC4000150u, "RMI_VERSION fid");
    check(TINYCSEC_RMI_GRANULE_DELEGATE == 0xC4000151u,
          "RMI_GRANULE_DELEGATE fid");
    check(TINYCSEC_RMI_REALM_CREATE == 0xC4000158u,
          "RMI_REALM_CREATE fid");
    check(TINYCSEC_RMI_REC_ENTER == 0xC400015Cu,
          "RMI_REC_ENTER fid");
    check(TINYCSEC_RMI_VERSION_MAJOR(0x00010000u) == 1 &&
              TINYCSEC_RMI_VERSION_MINOR(0x00010000u) == 0,
          "RMI version packing is 1.0");
}

static void ns_main(void)
{
    struct tinycvirt_a64_smc_args a;
    struct tinycsec_realm realm;
    struct tinycsec_realm_options opts;
    static struct tinycsec_rmi_realm_params params;
    static struct tinycsec_rmi_rec_params rec_params;
    uint32_t lower = 0, higher = 0;
    uint64_t value = 0;
    int rc;
    int i;

    check_layouts();

    /* Positive control: the monitor itself answers PSCI. */
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 0x84000000u; /* PSCI_VERSION */
    tinycvirt_a64_smc_call(&a);
    check(a.x[0] == 0x00010001u, "monitor answers PSCI_VERSION");

    /* No RMM resident: the whole RMI surface reports it. */
    rc = tinycsec_rmi_version((1u << 16) | 0u, &lower, &higher);
    check(rc == TINYCSEC_E_NO_RMM, "RMI_VERSION finds no RMM");
    rc = tinycsec_rmi_features(0, &value);
    check(rc == TINYCSEC_E_NO_RMM, "RMI_FEATURES finds no RMM");
    rc = tinycsec_rmi_granule_delegate(0x50000000u);
    check(rc == TINYCSEC_E_NO_RMM, "delegate finds no RMM");

    /* The setup sequence stops at its first step and says so. */
    opts.pool_base = 0x50000000u;
    opts.pool_count = 5; /* rd, rtt, 2 data granules, rec */
    opts.image_addr = 0x51000000u;
    opts.image_ipa = 0;
    opts.image_size = 0x2000;
    opts.entry_ipa = 0;
    opts.ipa_bits = 40;
    rc = tinycsec_realm_setup(&realm, &opts, &params, &rec_params);
    check(rc == TINYCSEC_E_NO_RMM, "realm setup finds no RMM");
    check(realm.stage == TINYCSEC_REALM_EMPTY,
          "realm setup stopped at the first step");
    check(realm.rd == 0x50000000u &&
              realm.rtt_base == 0x50001000u &&
              realm.rec == 0x50004000u,
          "realm object carries the pool layout");

    if (!failures)
        tinycplat_puts("CCA-OK\n");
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
