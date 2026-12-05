/* optee.c - the OP-TEE component acceptance: the monitor
 * (this payload, EL3) loads the real OP-TEE core image
 * (vexpress-qemu_armv8a build, staged by the harness at
 * 0x44000000, system DTB at 0x46000000) into secure DRAM
 * through the library's OP-TEE loader, starts it with the
 * synchronous init entry, and drops into the non-secure world.
 * The non-secure side then talks to the running core through
 * the library's OPTEE_SMC_* client surface - revision, API
 * UID, call count, capabilities, shared-memory config - and
 * checks the answers are OP-TEE's own (its version is 4.7,
 * its API UID is the OP-TEE UUID, its static shared memory
 * is the qemu_armv8a carveout).  An interceptor counts the
 * component-bound calls and witnesses the revision answer in
 * its response phase, proving the station wraps real traffic.
 * OP-TEE's own boot log on the same UART is the second
 * witness that the core really booted.
 *
 * Exit is the stub's FID with the failure count as the code.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"

#define SMC_TABLE ((volatile uint64_t *)0x400FF000)
#define EXIT_FID 0x840000F2u
#define NS_STACK 0x40500000u

#define OPTEE_BLOB 0x44000000u  /* staged by the harness */
#define OPTEE_DTB 0x46000000u   /* staged by the harness */
#define TZDRAM_BASE 0x0E000000u /* qemu secure window */
#define TZDRAM_SIZE 0x01000000u
#define OPTEE_INIT_SP 0x0E100000u /* top of the reserved megabyte
                                   * below TZDRAM: the entry stack
                                   * OP-TEE uses until it sets up
                                   * its own */

typedef void (*enter_world_fn)(struct tinycvirt_a64_smc_frame *);

static int failures;

static void putx(uint64_t v)
{
    char buf[19];
    int i;

    buf[0] = '0';
    buf[1] = 'x';
    for (i = 0; i < 16; i++) {
        unsigned nib = (unsigned)(v >> (60 - 4 * i)) & 0xF;
        buf[2 + i] = (char)(nib < 10 ? '0' + nib : 'a' + nib - 10);
    }
    buf[18] = 0;
    tinycplat_puts(buf);
}

static void putu(uint32_t v)
{
    char buf[11];
    int i = 10;

    buf[i] = 0;
    if (v == 0)
        buf[--i] = '0';
    while (v) {
        buf[--i] = (char)('0' + v % 10);
        v /= 10;
    }
    tinycplat_puts(&buf[i]);
}

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("OPTEE-FAIL ");
        tinycplat_puts(what);
        tinycplat_puts("\n");
        failures++;
    }
}

/* The station: count component-bound calls, witness the
 * revision answer in the response phase.  Everything forwards
 * by the default route. */
static int icpt_requests, icpt_responses;
static uint32_t seen_major, seen_minor;

static enum tinycsec_decision optee_interceptor(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase == TINYCSEC_PHASE_REQUEST) {
        icpt_requests++;
        return TINYCSEC_FORWARD;
    }
    icpt_responses++;
    if (ev->fid == TINYCSEC_OPTEE_SMC_GET_OS_REVISION) {
        seen_major = (uint32_t)ev->frame->x[0];
        seen_minor = (uint32_t)ev->frame->x[1];
    }
    return TINYCSEC_FORWARD;
}

/* The stub intercepts the exit FID from either sync slot -
 * the non-secure world below, or this EL3 code before the
 * drop - so one helper serves both. */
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
    uint32_t major = 0, minor = 0, build = 0;
    uint32_t uid[4];
    uint32_t caps = 0, rc;
    uint64_t shm_start = 0, shm_size = 0;
    int shm_cached = 0;
    uint32_t count;

    /* The acceptance call: the resident core's own revision. */
    tinycsec_optee_get_os_revision(&major, &minor, &build);
    tinycplat_puts("OPTEE-REV ");
    putu(major);
    tinycplat_puts(".");
    putu(minor);
    tinycplat_puts(" build ");
    putx(build);
    tinycplat_puts("\n");
    check(major == 4 && minor == 7, "core revision is OP-TEE 4.7");
    check(seen_major == 4 && seen_minor == 7,
          "response phase witnessed the same revision");

    /* The Trusted OS API UID is OP-TEE's published UUID
     * 384fb3e0-e7f8-11e3-af63-0002a5d5c51b. */
    tinycsec_optee_calls_uid(uid);
    check(uid[0] == 0x384FB3E0u && uid[1] == 0xE7F811E3u &&
              uid[2] == 0xAF630002u && uid[3] == 0xA5D5C51Bu,
          "API UID is the OP-TEE UUID");

    count = tinycsec_optee_calls_count();
    tinycplat_puts("OPTEE-CALLS ");
    putu(count);
    tinycplat_puts("\n");
    check(count != 0, "core implements standard calls");

    rc = tinycsec_optee_exchange_capabilities(&caps);
    tinycplat_puts("OPTEE-CAPS ");
    putx(caps);
    tinycplat_puts("\n");
    check(rc == TINYCSEC_OPTEE_RETURN_OK, "capabilities exchange");

    rc = tinycsec_optee_get_shm_config(&shm_start, &shm_size,
                                       &shm_cached);
    tinycplat_puts("OPTEE-SHM ");
    putx(shm_start);
    tinycplat_puts(" ");
    putx(shm_size);
    tinycplat_puts("\n");
    check(rc == TINYCSEC_OPTEE_RETURN_OK, "shm config call");
    check(shm_start == 0x42000000u && shm_size == 0x200000u,
          "shm is the qemu_armv8a carveout");

    check(icpt_requests == 5 && icpt_responses == 5,
          "station wrapped every component call");

    if (!failures)
        tinycplat_puts("OPTEE-OK\n");
    do_exit(failures ? 3 : 0);
}

int main(void)
{
    static struct tinycsec_sync_ctx sync;
    struct tinycsec_optee_start_options opts;
    struct tinycvirt_a64_smc_frame nsf;
    enter_world_fn enter_world;
    const struct tinycsec_component_info *comp;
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
        tinycplat_puts("OPTEE-FAIL start rc=");
        putx((uint64_t)(int64_t)rc);
        tinycplat_puts("\n");
        do_exit(3);
    }
    comp = tinycsec_component();
    tinycplat_puts("OPTEE-STARTED vectors=");
    putx(comp->vectors);
    tinycplat_puts("\n");

    tinycsec_interceptor_set(optee_interceptor, 0);

    /* OP-TEE's init left its own values in the EL1 register
     * file; the first entry into the normal world presents
     * the reset state the monitor saved at init. */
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
