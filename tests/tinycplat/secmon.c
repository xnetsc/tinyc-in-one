/* secmon.c - mechanism pre-proof for the secure-world monitor
 * (tinycsec), against a homemade minimal component (handlers
 * below; its vector table is secmon-fake.s) which speaks the
 * same monitor contract as OP-TEE.  The payload is the monitor (EL3): it installs the
 * component, starts it with a synchronous entry, registers an
 * interceptor, and drops into the non-secure world at EL1.
 * The non-secure side then checks, through real SMCs:
 *
 *   - an interceptor-answered call comes back with the
 *     interceptor's own result (the component never ran);
 *   - a forwarded call reaches the component's fast entry and
 *     its CALL_DONE results come back, with the interceptor's
 *     response phase stamping result slot 3 on the way;
 *   - EL1 register isolation both ways: the normal world
 *     programs a VBAR_EL1 canary, the component reports its
 *     own VBAR_EL1 (set at its init) in every fast call, and
 *     the canary is still in place after each round trip.
 *
 * Exit is the stub's FID with the failure count as the code.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"

#define SMC_TABLE ((volatile uint64_t *)0x400FF000)
#define EXIT_FID 0x840000F2u
#define NS_STACK 0x40500000u
#define FAKE_STACK 0x40200000u
#define NS_VBAR_CANARY 0x40600000u

#define FID_ECHO 0xB20000E0u /* answered by the interceptor */
#define FID_FAKE 0xB20000AAu /* the fake component's fast call */

extern char fake_vectors[];

/* The homemade component's handlers (the component itself is
 * the vector table in secmon-fake.s).  The init entry is a
 * plain C function: the monitor exception-returns into it at
 * S-EL1 with the entry stack, it programs its own VBAR_EL1
 * and reports ENTRY_DONE with the table's address.  The fast
 * handler is branched to from the table's fast slot with the
 * call's registers as its arguments; it answers with
 * CALL_DONE - result 0 is the caller's nonce + 0x1000,
 * result 1 is the component's own VBAR_EL1. */
void fake_init_c(void)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    tinycsec_a64_vbar_el1_write((uint64_t)fake_vectors);
    a.x[0] = TINYCSEC_OPTEED_RETURN_ENTRY_DONE;
    a.x[1] = (uint64_t)fake_vectors;
    for (i = 2; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    for (;;) { }
}

void fake_fast_handler(uint64_t fid, uint64_t nonce)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    (void)fid;
    a.x[0] = TINYCSEC_OPTEED_RETURN_CALL_DONE;
    a.x[1] = nonce + 0x1000;
    a.x[2] = tinycsec_a64_vbar_el1_read();
    a.x[3] = 0;
    a.x[4] = 0;
    for (i = 5; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    for (;;) { }
}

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

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("SECMON-FAIL ");
        tinycplat_puts(what);
        tinycplat_puts("\n");
        failures++;
    }
}

/* The interception station, exercised in all three shapes:
 * ECHO is answered in place; FAKE is forwarded by an explicit
 * tinycsec_event_forward() call; every response is stamped. */
static int icpt_requests, icpt_responses;

static enum tinycsec_decision sec_interceptor(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase == TINYCSEC_PHASE_REQUEST) {
        icpt_requests++;
        if (ev->fid == FID_ECHO) {
            ev->frame->x[0] = ev->frame->x[1] + 0x77;
            return TINYCSEC_ANSWER;
        }
        if (ev->fid == FID_FAKE) {
            if (tinycsec_event_forward(ev) != 0) {
                ev->frame->x[0] = 0xFFFFFFFFu;
                return TINYCSEC_ANSWER;
            }
            return TINYCSEC_FORWARD;
        }
        return TINYCSEC_FORWARD;
    }
    icpt_responses++;
    ev->frame->x[3] = 0x57A3; /* the response-phase stamp */
    return TINYCSEC_FORWARD;
}

static void ns_exit(int code)
{
    struct tinycvirt_a64_smc_args a;

    a.x[0] = EXIT_FID;
    a.x[1] = (uint64_t)code;
    a.x[2] = a.x[3] = a.x[4] = a.x[5] = a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
}

static uint64_t ns_call(uint32_t fid, uint64_t arg1,
                        uint64_t res[4])
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = fid;
    a.x[1] = arg1;
    for (i = 2; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    for (i = 0; i < 4; i++)
        res[i] = a.x[i];
    return a.x[0];
}

static void ns_main(void)
{
    uint64_t res[4];

    tinycsec_a64_vbar_el1_write(NS_VBAR_CANARY);

    /* Interceptor-answered: 5 + 0x77, component never involved. */
    ns_call(FID_ECHO, 5, res);
    check(res[0] == 5 + 0x77, "echo answer");
    check(icpt_requests == 1 && icpt_responses == 0,
          "echo stayed at the station");

    /* Forwarded to the component's fast entry. */
    ns_call(FID_FAKE, 0x1234, res);
    check(res[0] == 0x1234 + 0x1000, "component result");
    check(res[1] == (uint64_t)fake_vectors,
          "component VBAR survived the switch");
    check(res[3] == 0x57A3, "response-phase stamp");
    check(tinycsec_a64_vbar_el1_read() == NS_VBAR_CANARY,
          "NS VBAR canary restored");
    check(icpt_requests == 2 && icpt_responses == 1,
          "station saw request and response");

    /* Once more: the component's register file must have been
     * restored again after the normal world ran in between. */
    ns_call(FID_FAKE, 1, res);
    check(res[0] == 1 + 0x1000, "component result, second call");
    check(res[1] == (uint64_t)fake_vectors,
          "component VBAR restored again");
    check(tinycsec_a64_vbar_el1_read() == NS_VBAR_CANARY,
          "NS VBAR canary restored again");

    if (!failures)
        tinycplat_puts("SECMON-OK\n");
    ns_exit(failures ? 3 : 0);
}

int main(void)
{
    struct tinycsec_sync_ctx sync;
    struct tinycsec_start_options so;
    struct tinycvirt_a64_smc_frame nsf;
    enter_world_fn enter_world;
    const struct tinycsec_component_info *comp;
    int rc;
    int i;

    tinycplat_console_bringup(0);
    SMC_TABLE[2] = (uint64_t)(void *)tinycsec_dispatch;
    tinycsec_monitor_init();
    tinycsec_secure_window_set(0x0E000000, 0x01000000);

    rc = tinycsec_component_install("fake", (uint64_t)fake_init_c);
    check(rc == 0, "component install");
    so.arg0 = 0;
    so.arg2 = 0;
    so.init_sp = FAKE_STACK;
    so.sync = &sync;
    so.handoff = SMC_TABLE;
    rc = tinycsec_component_start(&so);
    check(rc == 0, "component start");
    comp = tinycsec_component();
    check(comp->ready && comp->vectors == (uint64_t)fake_vectors,
          "component reported its vector table");
    if (failures) {
        tinycplat_puts("SECMON-FAIL monitor-side setup\n");
        for (;;) { }
    }

    tinycsec_interceptor_set(sec_interceptor, 0);

    /* The fake's init left its own values in the EL1 register
     * file; the first entry into the normal world presents the
     * reset state the monitor saved at init, not the
     * component's leftovers. */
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
