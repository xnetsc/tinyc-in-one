/* secfw.c - the callback framework (tinycsecfw) in front of
 * the real OP-TEE core: the monitor (this payload, EL3) loads
 * and starts OP-TEE exactly as the round-142 acceptance does,
 * installs the framework in the interception station, and
 * drops into the non-secure world.  The non-secure side then
 * drives five cases through real SMCs, registering handlers
 * between calls (registration is ordinary C, usable at any
 * point - the two layers interleave):
 *
 *   5. an unregistered class (GET_OS_UUID, nothing
 *      registered yet) gets the standard unknown return and
 *      the framework's forward counter does not move;
 *   3. the same class, now with a local handler, is answered
 *      in place with the handler's own values - the forward
 *      counter still does not move, so OP-TEE never saw
 *      either call;
 *   1. three of the round-142 fastcalls, registered with the
 *      ready-made passthrough handler, come back with
 *      OP-TEE's genuine answers (its UUID, its capability
 *      mask, its shared-memory carveout);
 *   2. a handler for CALLS_COUNT rewrites the function id in
 *      the frame to GET_OS_REVISION and forwards through
 *      tinycsecfw_forward(): the caller asked for the count
 *      and receives the revision (4.7) instead - OP-TEE
 *      answered a different question, which is the proof the
 *      edit took effect;
 *   4. a handler for GET_OS_REVISION forwards, then in the
 *      response phase records the genuine major (4) and
 *      rewrites it: the caller receives the rewritten value.
 *
 * The framework's shared state object is the witness
 * throughout: offered/dispatched/forwarded/answered/unknown/
 * responses are asserted exactly at the end.  OP-TEE's own
 * boot log on the second UART is the second witness that the
 * core really booted (the harness checks for its banner).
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

#define OPTEE_BLOB 0x44000000u  /* staged by the harness */
#define OPTEE_DTB 0x46000000u   /* staged by the harness */
#define TZDRAM_BASE 0x0E000000u /* qemu secure window */
#define TZDRAM_SIZE 0x01000000u
#define OPTEE_INIT_SP 0x0E100000u

#define SMC_UNK32 0xFFFFFFFFu
#define LOCAL_MAGIC0 0x14314301u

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
        tinycplat_puts("SECFW-FAIL ");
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

static void ns_call(uint32_t fid, uint64_t res[4])
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = fid;
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    for (i = 0; i < 4; i++)
        res[i] = a.x[i];
}

/* Case 3: answer GET_OS_UUID in place with local values. */
static int local_entries;

static enum tinycsec_decision local_uuid_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase != TINYCSEC_PHASE_REQUEST)
        return TINYCSEC_FORWARD;
    local_entries++;
    ev->frame->x[0] = LOCAL_MAGIC0;
    ev->frame->x[1] = LOCAL_MAGIC0 + 1;
    ev->frame->x[2] = LOCAL_MAGIC0 + 2;
    ev->frame->x[3] = LOCAL_MAGIC0 + 3;
    return TINYCSEC_ANSWER;
}

/* Case 2: rewrite the count call into a revision call, then
 * forward it through the callable forward. */
static enum tinycsec_decision mutate_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase != TINYCSEC_PHASE_REQUEST)
        return TINYCSEC_FORWARD;
    ev->frame->x[0] = TINYCSEC_OPTEE_SMC_GET_OS_REVISION;
    if (tinycsecfw_forward(ev) != 0) {
        ev->frame->x[0] = SMC_UNK32;
        return TINYCSEC_ANSWER;
    }
    return TINYCSEC_FORWARD;
}

/* Case 4: forward the revision call; on the way back, record
 * the genuine major and rewrite it. */
static uint32_t rewrite_seen_major;

static enum tinycsec_decision rewrite_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase == TINYCSEC_PHASE_REQUEST) {
        if (tinycsecfw_forward(ev) != 0) {
            ev->frame->x[0] = SMC_UNK32;
            return TINYCSEC_ANSWER;
        }
        return TINYCSEC_FORWARD;
    }
    rewrite_seen_major = (uint32_t)ev->frame->x[0];
    ev->frame->x[0] = 0xA5;
    return TINYCSEC_FORWARD;
}

static void ns_main(void)
{
    const struct tinycsecfw_state *st = tinycsecfw_state();
    uint64_t res[4];

    /* Case 5: nothing registered for GET_OS_UUID yet. */
    ns_call(TINYCSEC_OPTEE_SMC_GET_OS_UUID, res);
    check(res[0] == SMC_UNK32, "unregistered class answers UNK");
    check(st->offered == 1 && st->unknown == 1 &&
              st->forwarded == 0,
          "unregistered call never routed");

    /* Case 3: the same class, answered in place. */
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_GET_OS_UUID,
                                  local_uuid_handler, 0) >= 0,
          "register local handler");
    ns_call(TINYCSEC_OPTEE_SMC_GET_OS_UUID, res);
    check(res[0] == LOCAL_MAGIC0 && res[1] == LOCAL_MAGIC0 + 1 &&
              res[2] == LOCAL_MAGIC0 + 2 &&
              res[3] == LOCAL_MAGIC0 + 3,
          "local answer delivered");
    check(local_entries == 1, "local handler ran once");
    check(st->forwarded == 0 && st->answered == 1,
          "component never saw the locally answered call");

    /* Case 1: passthrough of three genuine fastcalls. */
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_CALLS_UID,
                                  tinycsecfw_passthrough, 0) >= 0,
          "register passthrough uid");
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_EXCHANGE_CAPS,
                                  tinycsecfw_passthrough, 0) >= 0,
          "register passthrough caps");
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_GET_SHM_CONFIG,
                                  tinycsecfw_passthrough, 0) >= 0,
          "register passthrough shm");
    ns_call(TINYCSEC_OPTEE_SMC_CALLS_UID, res);
    check(res[0] == 0x384FB3E0u && res[1] == 0xE7F811E3u &&
              res[2] == 0xAF630002u && res[3] == 0xA5D5C51Bu,
          "UID answer is OP-TEE's own");
    ns_call(TINYCSEC_OPTEE_SMC_EXCHANGE_CAPS, res);
    check(res[0] == TINYCSEC_OPTEE_RETURN_OK && res[1] == 0xF5,
          "capabilities answer is OP-TEE's own");
    ns_call(TINYCSEC_OPTEE_SMC_GET_SHM_CONFIG, res);
    check(res[0] == TINYCSEC_OPTEE_RETURN_OK &&
              res[1] == 0x42000000u && res[2] == 0x200000u,
          "shm answer is OP-TEE's own carveout");
    check(st->forwarded == 3 && st->responses == 3,
          "passthrough wrapped all three calls");

    /* Case 2: mutate the function id, then forward. */
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_CALLS_COUNT,
                                  mutate_handler, 0) >= 0,
          "register mutate handler");
    ns_call(TINYCSEC_OPTEE_SMC_CALLS_COUNT, res);
    check(res[0] == 4 && res[1] == 7,
          "OP-TEE answered the edited call (revision, not count)");
    check(st->forwarded == 4 && st->responses == 4,
          "mutated call was forwarded once");

    /* Case 4: forward, then rewrite the response. */
    check(tinycsecfw_register_fid(
              TINYCSEC_OPTEE_SMC_GET_OS_REVISION,
              rewrite_handler, 0) >= 0,
          "register rewrite handler");
    ns_call(TINYCSEC_OPTEE_SMC_GET_OS_REVISION, res);
    check(rewrite_seen_major == 4,
          "response phase saw the genuine major");
    check(res[0] == 0xA5 && res[1] == 7,
          "caller received the rewritten response");
    check(st->forwarded == 5 && st->responses == 5,
          "rewritten call was forwarded once");

    /* The whole ledger, exactly. */
    check(st->offered == 7 && st->dispatched == 6 &&
              st->answered == 1 && st->unknown == 1 &&
              st->handlers == 6,
          "framework ledger is exact");
    tinycplat_puts("SECFW-FWD ");
    putx(st->forwarded);
    tinycplat_puts("\n");

    if (!failures)
        tinycplat_puts("SECFW-OK\n");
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
        tinycplat_puts("SECFW-FAIL start rc=");
        putx((uint64_t)(int64_t)rc);
        tinycplat_puts("\n");
        do_exit(3);
    }
    comp = tinycsec_component();
    tinycplat_puts("SECFW-STARTED vectors=");
    putx(comp->vectors);
    tinycplat_puts("\n");

    /* The framework takes the station; OP-TEE is behind it. */
    check(tinycsecfw_install() == 0, "framework install");
    if (failures) {
        tinycplat_puts("SECFW-FAIL monitor-side setup\n");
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
