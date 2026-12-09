/* secfwenv.c - the round-179 acceptance (surface aligned
 * in round 187): the TrustZone firmware environment
 * constructed through the library surface
 * (tinycsec-fwenv.h), in two compositions selected at
 * compile time:
 *
 *   -DSECFW_MEMORY:  the component image (the real OP-TEE
 *     core, staged by the harness in this payload's memory
 *     map) is handed to the one-call construction as a
 *     memory image.  A first construction with a zeroed page
 *     as the "image" must fail with the loader's magic
 *     verdict and the info must say so.
 *
 *   -DSECFW_CHANNEL: the image sits in the service side's
 *     storage area; a service-side agent, entered by the
 *     construction itself, pushes it over the delivery
 *     channel into the monitor's staging area.  A first
 *     construction whose agent declares an image larger
 *     than the staging area must fail with the staging
 *     verdict and the expected/actual pair in the info.
 *
 * Both compositions first probe the parameter discipline:
 * a field set for the source that was not selected, and
 * an unknown flag bit, must be refused by name with the
 * expected/actual pair in the info.
 *
 * In both compositions this payload (EL3) does nothing but
 * fill in the options and call tinycsec_fwenv_build():
 * monitor initialisation, dispatch publication, slot
 * loading, the synchronous start and the framework station
 * all happen under that call.  The payload then drops into
 * the non-secure world, which verifies the environment:
 * the round-142 five fastcalls come back with OP-TEE's own
 * answers (through the framework's passthrough), and the
 * round-143 three-way decisions are exercised - forward,
 * edit-then-forward, answer-in-place - with the framework's
 * ledger as the witness.
 *
 * Exit is the stub's FID with the failure count as the code.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycsecfw.h"
#include "tinycsec-fwenv.h"

#define SMC_TABLE ((volatile uint64_t *)0x400FF000)
#define EXIT_FID 0x840000F2u
#define NS_STACK 0x40500000u
#define AGENT_STACK 0x40600000u

#define OPTEE_BLOB 0x44000000u  /* memory leg: staged image   */
#define ZERO_PAGE 0x47000000u   /* memory leg: the bad image  */
#define SVC_BLOB 0x48000000u    /* channel leg: service store */
#define STAGING 0x4A000000u     /* channel leg: staging area  */
#define STAGING_SZ 0x400000u
#define OPTEE_DTB 0x46000000u   /* staged by the harness      */
#define TZDRAM_BASE 0x0E000000u /* qemu secure window         */
#define TZDRAM_SIZE 0x01000000u

#define SMC_UNK32 0xFFFFFFFFu
#define LOCAL_MAGIC0 0x17917901u

typedef void (*enter_world_fn)(struct tinycvirt_a64_smc_frame *);

static int failures;

static void zmem(void *p, uint64_t n)
{
    uint64_t i;

    for (i = 0; i < n; i++)
        ((uint8_t *)p)[i] = 0;
}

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

/* The whole v2 blob's byte count, from its own header:
 * header, image list, then the image parts in order. */
static uint64_t blob_total(const void *blob)
{
    const struct tinycsec_optee_header *h =
        (const struct tinycsec_optee_header *)blob;
    const uint8_t *b = (const uint8_t *)blob;
    uint64_t total = sizeof(*h) + (uint64_t)h->nb_images * 16;
    uint32_t i;

    for (i = 0; i < h->nb_images; i++) {
        const uint8_t *ip = b + sizeof(*h) + i * 16;
        uint32_t size = (uint32_t)ip[12] | ((uint32_t)ip[13] << 8) |
                        ((uint32_t)ip[14] << 16) |
                        ((uint32_t)ip[15] << 24);

        total += size;
    }
    return total;
}

#ifdef SECFW_CHANNEL
/* --- the service side's channel agent -----------------------
 * Entered synchronously by the construction (x0 = the
 * blob's address in the service side's storage).  Pushes
 * the image in page-sized chunks through the shared window
 * (its own page buffer), then commits - the commit does
 * not return.  On any refusal it stops pushing and commits
 * at once: the completion carries the recorded verdict. */
static uint8_t svc_page[4096];

static int chan_call(uint32_t fid, uint64_t x1, uint64_t x2,
                     uint64_t x3)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = fid;
    a.x[1] = x1;
    a.x[2] = x2;
    a.x[3] = x3;
    for (i = 4; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    return (int)(int64_t)a.x[0];
}

static void svc_agent(uint64_t arg)
{
    const uint8_t *blob = (const uint8_t *)arg;
    uint64_t total = blob_total(blob);
    uint64_t off = 0;
    int rc;

    rc = chan_call(TINYCSEC_FWENV_CHAN_BEGIN, total, 0, 0);
    while (rc == 0 && off < total) {
        uint64_t n = total - off > 4096 ? 4096 : total - off;
        uint64_t i;

        for (i = 0; i < n; i++)
            svc_page[i] = blob[off + i];
        rc = chan_call(TINYCSEC_FWENV_CHAN_WRITE, off,
                       (uint64_t)svc_page, n);
        off += n;
    }
    chan_call(TINYCSEC_FWENV_CHAN_COMMIT, 0, 0, 0);
    for (;;) {
    }
}

/* The probe agent: declares an image one page larger than
 * the staging area, is refused, and commits to hand the
 * verdict back. */
static void svc_agent_probe(uint64_t arg)
{
    (void)arg;
    chan_call(TINYCSEC_FWENV_CHAN_BEGIN, STAGING_SZ + 4096, 0,
              0);
    chan_call(TINYCSEC_FWENV_CHAN_COMMIT, 0, 0, 0);
    for (;;) {
    }
}
#endif /* SECFW_CHANNEL */

/* --- the non-secure client ---------------------------------- */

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

/* Three-way case 2: rewrite the count call into a revision
 * call, then forward through the callable forward. */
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

/* Three-way case 3: answer GET_OS_UUID in place. */
static enum tinycsec_decision local_uuid_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase != TINYCSEC_PHASE_REQUEST)
        return TINYCSEC_FORWARD;
    ev->frame->x[0] = LOCAL_MAGIC0;
    ev->frame->x[1] = LOCAL_MAGIC0 + 1;
    ev->frame->x[2] = LOCAL_MAGIC0 + 2;
    ev->frame->x[3] = LOCAL_MAGIC0 + 3;
    return TINYCSEC_ANSWER;
}

static void ns_main(void)
{
    const struct tinycsecfw_state *st = tinycsecfw_state();
    uint64_t res[4];
    uint32_t major = 0, minor = 0, build_id = 0;
    uint32_t uid[4];
    uint32_t caps = 0, rc32;
    uint64_t shm_start = 0, shm_size = 0;
    int shm_cached = 0;
    int h_count;

    check(st->installed == 1,
          "framework station installed by the construction");

    /* The round-142 five, through the station's passthrough:
     * the framework forwards, OP-TEE answers. */
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_GET_OS_REVISION,
                                  tinycsecfw_passthrough, 0) >= 0,
          "register passthrough revision");
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_CALLS_UID,
                                  tinycsecfw_passthrough, 0) >= 0,
          "register passthrough uid");
    h_count = tinycsecfw_register_fid(
        TINYCSEC_OPTEE_SMC_CALLS_COUNT, tinycsecfw_passthrough,
        0);
    check(h_count >= 0, "register passthrough count");
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_EXCHANGE_CAPS,
                                  tinycsecfw_passthrough, 0) >= 0,
          "register passthrough caps");
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_GET_SHM_CONFIG,
                                  tinycsecfw_passthrough, 0) >= 0,
          "register passthrough shm");

    tinycsec_optee_get_os_revision(&major, &minor, &build_id);
    tinycplat_puts("SECFW-REV ");
    putu(major);
    tinycplat_puts(".");
    putu(minor);
    tinycplat_puts("\n");
    check(major == 4 && minor == 7, "core revision is OP-TEE 4.7");

    tinycsec_optee_calls_uid(uid);
    check(uid[0] == 0x384FB3E0u && uid[1] == 0xE7F811E3u &&
              uid[2] == 0xAF630002u && uid[3] == 0xA5D5C51Bu,
          "API UID is the OP-TEE UUID");

    check(tinycsec_optee_calls_count() != 0,
          "core implements standard calls");

    rc32 = tinycsec_optee_exchange_capabilities(&caps);
    check(rc32 == TINYCSEC_OPTEE_RETURN_OK && caps == 0xF5,
          "capabilities answer is OP-TEE's own");

    rc32 = tinycsec_optee_get_shm_config(&shm_start, &shm_size,
                                         &shm_cached);
    check(rc32 == TINYCSEC_OPTEE_RETURN_OK &&
              shm_start == 0x42000000u && shm_size == 0x200000u,
          "shm config is the qemu_armv8a carveout");
    check(st->forwarded == 5 && st->responses == 5,
          "station forwarded all five fastcalls");

    /* Three-way case 2: edit the fid, then forward.  The
     * count's passthrough registration comes off first -
     * the layers interleave at any point. */
    tinycsecfw_unregister(h_count);
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_CALLS_COUNT,
                                  mutate_handler, 0) >= 0,
          "register mutate handler");
    ns_call(TINYCSEC_OPTEE_SMC_CALLS_COUNT, res);
    check(res[0] == 4 && res[1] == 7,
          "OP-TEE answered the edited call (revision)");

    /* Three-way case 3: answered in place, the component
     * never sees the call. */
    check(tinycsecfw_register_fid(TINYCSEC_OPTEE_SMC_GET_OS_UUID,
                                  local_uuid_handler, 0) >= 0,
          "register local handler");
    ns_call(TINYCSEC_OPTEE_SMC_GET_OS_UUID, res);
    check(res[0] == LOCAL_MAGIC0 && res[1] == LOCAL_MAGIC0 + 1 &&
              res[2] == LOCAL_MAGIC0 + 2 &&
              res[3] == LOCAL_MAGIC0 + 3,
          "local answer delivered");
    check(st->forwarded == 6 && st->answered == 1,
          "locally answered call was not forwarded");

    /* The whole ledger, exactly. */
    check(st->offered == 7 && st->dispatched == 7 &&
              st->responses == 6 && st->unknown == 0,
          "framework ledger is exact");

#ifdef SECFW_CHANNEL
    if (!failures)
        tinycplat_puts("SECFW-CHAN-OK\n");
#else
    if (!failures)
        tinycplat_puts("SECFW-MEM-OK\n");
#endif
    do_exit(failures ? 3 : 0);
}

int main(void)
{
    struct tinycsec_fwenv_options opts;
    struct tinycsec_fwenv_info info;
    struct tinycvirt_a64_smc_frame nsf;
    enter_world_fn enter_world;
    uint64_t total;
    int rc;
    int i;

    tinycplat_console_bringup(0);
    zmem(&opts, sizeof opts);
    zmem(&info, sizeof info);

#ifdef SECFW_CHANNEL
    total = blob_total((const void *)SVC_BLOB);
#else
    total = blob_total((const void *)OPTEE_BLOB);
#endif

    /* The parameter discipline first: a field set for the
     * source that was not selected, and an unknown flag
     * bit, must be refused by name - before anything is
     * set up, so the info stage stays EMPTY. */
    opts.window_base = TZDRAM_BASE;
    opts.window_size = TZDRAM_SIZE;
    opts.dtb = OPTEE_DTB;
#ifdef SECFW_CHANNEL
    opts.source = TINYCSEC_FWENV_SOURCE_MEMORY;
    opts.image = (const void *)SVC_BLOB;
    opts.image_size = total;
    opts.staging_addr = STAGING;   /* a channel field, set
                                    * under the memory source */
    rc = tinycsec_fwenv_build(&opts, &info);
    check(rc == TINYCSEC_FWENV_E_FIELD,
          "channel field under memory source refused by name");
    check(info.fail_rc == TINYCSEC_FWENV_E_FIELD &&
              info.fail_expected == 0 &&
              info.fail_actual == STAGING &&
              info.stage == TINYCSEC_FWENV_EMPTY,
          "info carries the field refusal pair at EMPTY");
#else
    opts.source = TINYCSEC_FWENV_SOURCE_CHANNEL;
    opts.staging_addr = STAGING;
    opts.staging_size = STAGING_SZ;
    opts.agent_entry = 0x40100000u;
    opts.agent_sp = AGENT_STACK;
    opts.image_size = total;       /* a memory field, set
                                    * under the channel source */
    rc = tinycsec_fwenv_build(&opts, &info);
    check(rc == TINYCSEC_FWENV_E_FIELD,
          "memory field under channel source refused by name");
    check(info.fail_rc == TINYCSEC_FWENV_E_FIELD &&
              info.fail_expected == 0 &&
              info.fail_actual == total &&
              info.stage == TINYCSEC_FWENV_EMPTY,
          "info carries the field refusal pair at EMPTY");
#endif
    zmem(&opts, sizeof opts);
    opts.window_base = TZDRAM_BASE;
    opts.window_size = TZDRAM_SIZE;
    opts.dtb = OPTEE_DTB;
#ifdef SECFW_CHANNEL
    opts.source = TINYCSEC_FWENV_SOURCE_CHANNEL;
    opts.staging_addr = STAGING;
    opts.staging_size = STAGING_SZ;
    opts.agent_entry = (uint64_t)svc_agent_probe;
    opts.agent_sp = AGENT_STACK;
#else
    opts.source = TINYCSEC_FWENV_SOURCE_MEMORY;
    opts.image = (const void *)OPTEE_BLOB;
    opts.image_size = total;
#endif
    opts.flags = 0x80000000u;      /* a bit no flag defines */
    rc = tinycsec_fwenv_build(&opts, &info);
    check(rc == TINYCSEC_E_INVAL,
          "unknown flag bit refused by name");
    check(info.fail_rc == TINYCSEC_E_INVAL &&
              info.fail_expected == TINYCSEC_FWENV_F_ALL &&
              info.fail_actual == 0x80000000u &&
              info.stage == TINYCSEC_FWENV_EMPTY,
          "info carries the flag refusal pair at EMPTY");
    if (failures)
        do_exit(3);
    tinycplat_puts("SECFW-DISC-OK\n");
    zmem(&opts, sizeof opts);
    zmem(&info, sizeof info);

    /* The negative construction next: its failure must be
     * reported in the caller's terms, with the stage showing
     * where it stopped. */
    opts.window_base = TZDRAM_BASE;
    opts.window_size = TZDRAM_SIZE;
    opts.dtb = OPTEE_DTB;
#ifdef SECFW_CHANNEL
    opts.source = TINYCSEC_FWENV_SOURCE_CHANNEL;
    opts.staging_addr = STAGING;
    opts.staging_size = STAGING_SZ;
    opts.agent_entry = (uint64_t)svc_agent_probe;
    opts.agent_sp = AGENT_STACK;
    opts.agent_arg = 0;
    rc = tinycsec_fwenv_build(&opts, &info);
    check(rc == TINYCSEC_FWENV_E_STAGING,
          "oversize channel image refused with staging verdict");
    check(info.fail_rc == TINYCSEC_FWENV_E_STAGING &&
              info.fail_expected == STAGING_SZ &&
              info.fail_actual == STAGING_SZ + 4096,
          "info carries the staging expected/actual pair");
    check(info.stage == TINYCSEC_FWENV_SETUP &&
              info.component_ready == 0,
          "failed construction stopped at setup, nothing resident");
#else
    opts.source = TINYCSEC_FWENV_SOURCE_MEMORY;
    opts.image = (const void *)ZERO_PAGE;
    opts.image_size = total;
    rc = tinycsec_fwenv_build(&opts, &info);
    check(rc == TINYCSEC_E_MAGIC,
          "zeroed image refused with the loader's magic verdict");
    check(info.fail_rc == TINYCSEC_E_MAGIC &&
              info.stage == TINYCSEC_FWENV_SETUP &&
              info.component_ready == 0,
          "info reports the magic failure at setup stage");
#endif
    if (failures)
        do_exit(3);
    tinycplat_puts("SECFW-NEG-OK\n");

    /* The real construction: one call, everything else is
     * the options. */
    zmem(&opts, sizeof opts);
    opts.window_base = TZDRAM_BASE;
    opts.window_size = TZDRAM_SIZE;
    opts.dtb = OPTEE_DTB;
#ifdef SECFW_CHANNEL
    opts.source = TINYCSEC_FWENV_SOURCE_CHANNEL;
    opts.staging_addr = STAGING;
    opts.staging_size = STAGING_SZ;
    opts.agent_entry = (uint64_t)svc_agent;
    opts.agent_sp = AGENT_STACK;
    opts.agent_arg = SVC_BLOB;
#else
    opts.source = TINYCSEC_FWENV_SOURCE_MEMORY;
    opts.image = (const void *)OPTEE_BLOB;
    opts.image_size = total;
#endif
    rc = tinycsec_fwenv_build(&opts, &info);
    if (rc != 0) {
        tinycplat_puts("SECFW-FAIL build rc=");
        putx((uint64_t)(int64_t)rc);
        tinycplat_puts("\n");
        do_exit(3);
    }
    check(info.stage == TINYCSEC_FWENV_READY,
          "construction reached READY");
    check(info.component_ready == 1 && info.component_vectors != 0,
          "component live with a vector table");
    check(info.image_size == total, "whole image accepted");
    check(info.station_installed == 1, "station in place");
#ifdef SECFW_CHANNEL
    check(info.transferred == total,
          "every image byte arrived over the channel");
#else
    check(info.transferred == 0, "memory source used no channel");
#endif
    tinycplat_puts("SECFW-STARTED vectors=");
    putx(info.component_vectors);
    tinycplat_puts("\n");
    if (failures)
        do_exit(3);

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
