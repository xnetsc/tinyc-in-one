/* secfwsa.c - the callback framework standing alone: no
 * component is installed behind it.  The monitor (this
 * payload, EL3) installs the framework and drops into the
 * non-secure world, which checks through real SMCs:
 *
 *   - a locally answered class comes back with the handler's
 *     own result (case 3 of the framework contract, with no
 *     backend anywhere);
 *   - a class whose handler forwards gets the standard
 *     unknown return - forwarding with no component resident
 *     fails inside the handler, which answers SMC_UNK
 *     itself; nothing hangs;
 *   - an unregistered class gets the standard unknown return
 *     (case 5), again with the framework's ledger as witness:
 *     two dispatched, two answered, one unknown, none
 *     forwarded, no responses.
 *
 * Exit is the stub's FID with the failure count as the code.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycsecfw.h"

#define SMC_TABLE ((volatile uint64_t *)0x400FF000)
#define EXIT_FID 0x840000F2u
#define NS_STACK 0x40500000u

#define SMC_UNK32 0xFFFFFFFFu
#define FID_LOCAL 0xB20000E0u /* answered by the local handler */
#define FID_FWD   0xB20000AAu /* its handler forwards          */
#define FID_FREE  0xB20000BBu /* nothing registered            */

typedef void (*enter_world_fn)(struct tinycvirt_a64_smc_frame *);

static int failures;

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("SECFWSA-FAIL ");
        tinycplat_puts(what);
        tinycplat_puts("\n");
        failures++;
    }
}

static enum tinycsec_decision local_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase != TINYCSEC_PHASE_REQUEST)
        return TINYCSEC_FORWARD;
    ev->frame->x[0] = ev->frame->x[1] + 0x77;
    return TINYCSEC_ANSWER;
}

static void ns_exit(int code)
{
    struct tinycvirt_a64_smc_args a;

    a.x[0] = EXIT_FID;
    a.x[1] = (uint64_t)code;
    a.x[2] = a.x[3] = a.x[4] = a.x[5] = a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
}

static uint64_t ns_call(uint32_t fid, uint64_t arg1)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = fid;
    a.x[1] = arg1;
    for (i = 2; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    return a.x[0];
}

static void ns_main(void)
{
    const struct tinycsecfw_state *st = tinycsecfw_state();

    check(tinycsecfw_register_fid(FID_LOCAL, local_handler, 0) >= 0,
          "register local handler");
    check(tinycsecfw_register_fid(FID_FWD, tinycsecfw_passthrough,
                                  0) >= 0,
          "register passthrough handler");

    /* Self-handled, no backend anywhere: 5 + 0x77. */
    check(ns_call(FID_LOCAL, 5) == 5 + 0x77, "local answer");
    /* Forwarding with no component resident: standard unknown. */
    check(ns_call(FID_FWD, 0) == SMC_UNK32,
          "forward with no backend answers UNK");
    /* Unregistered: standard unknown. */
    check(ns_call(FID_FREE, 0) == SMC_UNK32,
          "unregistered class answers UNK");

    check(st->offered == 3 && st->dispatched == 2 &&
              st->answered == 2 && st->unknown == 1 &&
              st->forwarded == 0 && st->responses == 0,
          "framework ledger is exact");

    if (!failures)
        tinycplat_puts("SECFWSA-OK\n");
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

    /* No component install, no component start: the
     * framework is the whole secure-side offering here. */
    check(tinycsecfw_install() == 0, "framework install");
    if (failures) {
        tinycplat_puts("SECFWSA-FAIL monitor-side setup\n");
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
