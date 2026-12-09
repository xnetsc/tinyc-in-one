/* cctz.c - the round-170 TrustZone leg: the round-142/143
 * monitor composition (this payload is the EL3 monitor; it
 * loads the real OP-TEE core through the library's loader,
 * starts it, and drops into the non-secure world), with the
 * non-secure side asking the convenience face
 * (tinycplat-cc.h) for its conclusion instead of the raw
 * client calls.
 *
 * The expected conclusion is the honest TrustZone one: a
 * component answers and can be adopted (can_run), this
 * library's monitor holds the boundary (boundary_intercept,
 * stack OWN), and there is no image measurement on this
 * face (can_measure false, reason NO_MEASURE) - the
 * convenience layer reports the partial answer as partial.
 * cc_load then adopts the resident component into a handle.
 *
 * Exit is the stub's FID with the failure count as the code.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycplat-cc.h"

#define SMC_TABLE ((volatile uint64_t *)0x400FF000)
#define EXIT_FID 0x840000F2u
#define NS_STACK 0x40500000u

#define OPTEE_BLOB 0x44000000u
#define OPTEE_DTB 0x46000000u
#define TZDRAM_BASE 0x0E000000u
#define TZDRAM_SIZE 0x01000000u
#define OPTEE_INIT_SP 0x0E100000u

typedef void (*enter_world_fn)(struct tinycvirt_a64_smc_frame *);

static int failures;

static void putx(const char *label, uint64_t v)
{
    char buf[19];
    int i;

    tinycplat_puts(label);
    buf[0] = '0';
    buf[1] = 'x';
    for (i = 0; i < 16; i++) {
        unsigned nib = (unsigned)(v >> (60 - 4 * i)) & 0xF;
        buf[2 + i] = (char)(nib < 10 ? '0' + nib : 'a' + nib - 10);
    }
    buf[18] = 0;
    tinycplat_puts(buf);
    tinycplat_puts("\n");
}

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("CCTZ-FAIL ");
        tinycplat_puts(what);
        tinycplat_puts("\n");
        failures++;
    }
}

static void do_exit(int code)
{
    struct tinycvirt_a64_smc_args a;

    a.x[0] = EXIT_FID;
    a.x[1] = (uint64_t)code;
    a.x[2] = a.x[3] = a.x[4] = a.x[5] = a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
}

static void ns_main(void)
{
    struct tinycplat_cc_status st;
    struct tinycplat_cc_image img;
    static struct tinycplat_cc cc;
    static const uint8_t dummy[4096];
    int rc;

    rc = tinycplat_cc_detect(&st);
    check(rc == 0, "detect returns a conclusion");
    putx("CCTZ detect tech=", st.tech);
    putx("CCTZ detect evidence=", st.evidence);
    check(st.tech == TINYCPLAT_CC_TZ, "detect selects TrustZone");
    check(st.can_run == 1, "a component can be adopted");
    check(st.can_measure == 0, "no image measurement here");
    check(st.host_events == 0, "no host-event face here");
    check(st.boundary_intercept == 1,
          "this library's monitor holds the boundary");
    check(st.stack == TINYCPLAT_CC_STACK_OWN, "stack is own");
    check(st.reason == TINYCPLAT_CC_REASON_NO_MEASURE,
          "the limitation is named: no measurement");
    check(st.reason_text != 0, "a plain-words reason is present");

    img.primary = dummy;
    img.primary_len = sizeof dummy;
    img.secondary = 0;
    img.secondary_len = 0;
    img.mem_size = 0;
    img.entry = 0;
    img.cmdline = 0;
    rc = tinycplat_cc_load(&img, 0, &cc);
    check(rc == 0, "load adopts the resident component");
    check(cc.loaded == 1, "handle holds the component");
    check(cc.status.tech == TINYCPLAT_CC_TZ,
          "handle status is the TrustZone conclusion");
    rc = tinycplat_cc_destroy(&cc);
    check(rc == 0 && cc.loaded == 0, "destroy releases the handle");

    if (!failures)
        tinycplat_puts("CCTZ-OK\n");
    do_exit(failures ? 3 : 0);
}

int main(void)
{
    static struct tinycsec_sync_ctx sync;
    struct tinycsec_optee_start_options opts;
    struct tinycvirt_a64_smc_frame nsf;
    enter_world_fn enter_world;
    int rc;
    int i;

    tinycplat_console_bringup(0);
    SMC_TABLE[2] = (uint64_t)(void *)tinycsec_dispatch;
    tinycsec_monitor_init();
    tinycsec_secure_window_set(TZDRAM_BASE, TZDRAM_SIZE);

    opts.blob = (const void *)OPTEE_BLOB;
    opts.dtb = OPTEE_DTB;
    opts.start.arg0 = 0;
    opts.start.arg2 = 0;
    opts.start.init_sp = OPTEE_INIT_SP;
    opts.start.sync = &sync;
    opts.start.handoff = SMC_TABLE;
    rc = tinycsec_optee_start(&opts);
    if (rc != 0) {
        tinycplat_puts("CCTZ-FAIL optee start\n");
        do_exit(3);
    }

    tinycsec_a64_el1_restore(
        &tinycsec_world_state(TINYCVIRT_A64_WORLD_NONSECURE)->el1);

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
