/* opteeta.c - the OP-TEE standard-call acceptance: same
 * monitor and real OP-TEE 4.7.0 core as optee.c, and on top
 * of the fastcall surface a full standard-call session with
 * a real trusted application.  The harness stages the TA
 * image (built with the core's own TA dev kit, signed with
 * the core's key) at 0x48000000 with its size at 0x47000000.
 * The non-secure side:
 *
 *   - re-runs the five fastcalls (the 142 baseline);
 *   - programs a known FP/SIMD pattern, then opens a session
 *     to the TA through the library's standard-call client -
 *     the core suspends the call for RPC (shared-memory
 *     allocation, the TA load) and the client answers from
 *     the same carveout, per the protocol;
 *   - invokes the TA's FP command twice, checking the exact
 *     result bit patterns, and verifies its own FP pattern
 *     bit for bit after each round trip;
 *   - invokes the TA's memref command over carveout buffers;
 *   - closes the session.
 *
 * The RPC counters the client keeps are printed and checked:
 * they are the witness that the core really suspended,
 * really asked for memory and for the TA image, and was
 * really answered - a session that never suspended cannot
 * produce them.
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
#define TA_SIZE_ADDR 0x47000000u /* staged by the harness */
#define TA_BLOB 0x48000000u     /* staged by the harness */
#define TZDRAM_BASE 0x0E000000u
#define TZDRAM_SIZE 0x01000000u
#define OPTEE_INIT_SP 0x0E100000u

#define FP_WORDS 66

/* The TA's UUID, wire (octet) form and expected answers. */
static const uint8_t ta_uuid[16] = {
    0x17, 0x70, 0x17, 0x70, 0x2a, 0xbc, 0x4e, 0x5f,
    0x9a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77
};
#define EXP_FP_RESULT 0x401D400000000000ull /* 1.5^2 + 2.25^2 */
#define EXP_LANE0 0x3FC00000u /* 1.5f  */
#define EXP_LANE1 0x40200000u /* 2.5f  */
#define EXP_LANE2 0x40580000u /* 3.375f */
#define EXP_LANE3 0x40880000u /* 4.25f */
#define EXP_BYTE_SUM 32640u /* sum of bytes 0..255 */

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
        tinycplat_puts("OPTEETA-FAIL ");
        tinycplat_puts(what);
        tinycplat_puts("\n");
        failures++;
    }
}

/* The station counts component-bound calls; with the
 * continuation rule a suspended standard call is still one
 * request and one response here. */
static int icpt_requests, icpt_responses;

static enum tinycsec_decision opteeta_interceptor(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase == TINYCSEC_PHASE_REQUEST)
        icpt_requests++;
    else
        icpt_responses++;
    return TINYCSEC_FORWARD;
}

static void do_exit(int code)
{
    struct tinycvirt_a64_smc_args a;

    a.x[0] = EXIT_FID;
    a.x[1] = (uint64_t)code;
    a.x[2] = a.x[3] = a.x[4] = a.x[5] = a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
}

/* The TA lookup the client answers LOAD_TA from: the staged
 * image, and only for the expected UUID - anything else is
 * reported not found, as a real TA store would. */
static int ta_uuid_seen_bad;

static const uint8_t *ta_lookup(const uint8_t uuid_octets[16],
                                uint64_t *size, void *ctx)
{
    int i;

    (void)ctx;
    for (i = 0; i < 16; i++)
        if (uuid_octets[i] != ta_uuid[i]) {
            ta_uuid_seen_bad = 1;
            return 0;
        }
    *size = *(volatile uint64_t *)TA_SIZE_ADDR;
    return (const uint8_t *)TA_BLOB;
}

static void fill_pattern(uint64_t *buf, uint64_t tag, uint64_t fpcr)
{
    int i;

    for (i = 0; i < 64; i++)
        buf[i] = tag ^ (0x9E3779B97F4A7C15ull * (uint64_t)(i + 1));
    buf[64] = fpcr;
    buf[65] = 0;
}

static int pattern_intact(const uint64_t *pat)
{
    uint64_t back[FP_WORDS];
    int i;

    tinycsec_a64_fpregs_save((struct tinycsec_a64_fpregs *)back);
    for (i = 0; i < FP_WORDS; i++)
        if (back[i] != pat[i])
            return 0;
    return 1;
}

static void invoke_fp(struct tinycsec_optee_client *cl,
                      uint32_t session, const char *what)
{
    struct tinycsec_optee_msg_param p[4];
    uint32_t origin = 0;
    int rc;
    int i;

    for (i = 0; i < 4; i++) {
        p[i].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_NONE;
        p[i].u.value.a = 0;
        p[i].u.value.b = 0;
        p[i].u.value.c = 0;
    }
    /* x = 1.5, y = 2.25, as binary64 bit patterns. */
    p[0].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_VALUE_INOUT;
    p[0].u.value.a = 0;
    p[0].u.value.b = 0x3FF80000u;
    p[1].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_VALUE_INPUT;
    p[1].u.value.a = 0;
    p[1].u.value.b = 0x40020000u;
    p[2].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_VALUE_OUTPUT;
    p[3].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_VALUE_OUTPUT;
    rc = tinycsec_optee_invoke_command(cl, session, 0, p, 4,
                                       &origin);
    check(rc == (int)TINYCSEC_TEE_SUCCESS, what);
    check((((uint64_t)p[0].u.value.b << 32) | p[0].u.value.a) ==
              EXP_FP_RESULT,
          "TA scalar FP result bit pattern");
    check(p[2].u.value.a == EXP_LANE0 && p[2].u.value.b == EXP_LANE1 &&
              p[3].u.value.a == EXP_LANE2 && p[3].u.value.b == EXP_LANE3,
          "TA NEON result lanes");
}

static void ns_main(void)
{
    uint32_t major = 0, minor = 0, build = 0;
    uint32_t uid[4];
    uint32_t caps = 0, rc32;
    uint64_t shm_start = 0, shm_size = 0;
    int shm_cached = 0;
    uint32_t count;
    struct tinycsec_optee_client cl;
    uint32_t session = 0, origin = 0;
    uint64_t pat[FP_WORDS];
    int rc;

    /* The 142 baseline: the five fastcalls. */
    tinycsec_optee_get_os_revision(&major, &minor, &build);
    check(major == 4 && minor == 7, "core revision is OP-TEE 4.7");
    tinycsec_optee_calls_uid(uid);
    check(uid[0] == 0x384FB3E0u && uid[1] == 0xE7F811E3u &&
              uid[2] == 0xAF630002u && uid[3] == 0xA5D5C51Bu,
          "API UID is the OP-TEE UUID");
    count = tinycsec_optee_calls_count();
    check(count != 0, "core implements standard calls");
    rc32 = tinycsec_optee_exchange_capabilities(&caps);
    check(rc32 == TINYCSEC_OPTEE_RETURN_OK, "capabilities exchange");
    rc32 = tinycsec_optee_get_shm_config(&shm_start, &shm_size,
                                         &shm_cached);
    check(rc32 == TINYCSEC_OPTEE_RETURN_OK, "shm config call");
    check(shm_start == 0x42000000u && shm_size == 0x200000u,
          "shm is the qemu_armv8a carveout");

    /* This world's FP pattern goes in before the session and
     * must survive every world switch the session causes. */
    tinycsec_a64_cpacr_el1_write(
        tinycsec_a64_cpacr_el1_read() | (3ull << 20));
    fill_pattern(pat, 0x2468246824682468ull, 0);
    tinycsec_a64_fpregs_restore(
        (struct tinycsec_a64_fpregs *)pat);

    rc = tinycsec_optee_client_init(&cl, shm_start, shm_size,
                                    512 * 1024, ta_lookup, 0, 0);
    check(rc == 0, "client init over the carveout");

    rc = tinycsec_optee_open_session(&cl, ta_uuid, &session,
                                     &origin);
    tinycplat_puts("OPTEETA-SESSION ");
    putx(session);
    tinycplat_puts(" rc ");
    putx((uint64_t)(uint32_t)rc);
    tinycplat_puts("\n");
    check(rc == (int)TINYCSEC_TEE_SUCCESS, "open session");
    check(session != 0, "session id assigned");
    check(!ta_uuid_seen_bad, "core asked for the expected TA UUID");
    tinycplat_puts("OPTEETA-RPC alloc ");
    putu(cl.n_rpc_alloc);
    tinycplat_puts(" free ");
    putu(cl.n_rpc_free);
    tinycplat_puts(" cmd ");
    putu(cl.n_rpc_cmd);
    tinycplat_puts(" shmalloc ");
    putu(cl.n_shm_alloc);
    tinycplat_puts(" loadta ");
    putu(cl.n_load_ta);
    tinycplat_puts("\n");
    check(cl.n_rpc_alloc > 0, "core suspended for RPC allocation");
    check(cl.n_rpc_cmd > 0, "core suspended for RPC commands");
    check(cl.n_shm_alloc > 0, "core asked for payload shared memory");
    check(cl.n_load_ta > 0, "core asked for the TA image");
    check(pattern_intact(pat),
          "NS FP pattern intact after open session");

    invoke_fp(&cl, session, "invoke FP command, first");
    check(pattern_intact(pat),
          "NS FP pattern intact after first invoke");

    fill_pattern(pat, 0x1357135713571357ull, 0x01000000ull);
    tinycsec_a64_fpregs_restore(
        (struct tinycsec_a64_fpregs *)pat);
    invoke_fp(&cl, session, "invoke FP command, second");
    check(pattern_intact(pat),
          "NS FP pattern intact after second invoke");

    /* The memref command, over buffers in the client's own
     * caller-owned slice of the carveout. */
    {
        struct tinycsec_optee_msg_param p[4];
        uint8_t *in = (uint8_t *)cl.user_base;
        uint64_t *out = (uint64_t *)(cl.user_base + 0x1000);
        int i;

        for (i = 0; i < 256; i++)
            in[i] = (uint8_t)i;
        *out = 0;
        for (i = 0; i < 4; i++) {
            p[i].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_NONE;
            p[i].u.value.a = 0;
            p[i].u.value.b = 0;
            p[i].u.value.c = 0;
        }
        p[0].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_TMEM_INPUT;
        p[0].u.tmem.buf_ptr = cl.user_base;
        p[0].u.tmem.size = 256;
        p[0].u.tmem.shm_ref = 0;
        p[1].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_TMEM_OUTPUT;
        p[1].u.tmem.buf_ptr = cl.user_base + 0x1000;
        p[1].u.tmem.size = 8;
        p[1].u.tmem.shm_ref = 0;
        rc = tinycsec_optee_invoke_command(&cl, session, 1, p, 2,
                                           &origin);
        check(rc == (int)TINYCSEC_TEE_SUCCESS, "invoke memref command");
        check(*out == EXP_BYTE_SUM, "TA byte sum over the memref");
    }

    rc = tinycsec_optee_close_session(&cl, session, &origin);
    check(rc == (int)TINYCSEC_TEE_SUCCESS, "close session");
    check(pattern_intact(pat),
          "NS FP pattern intact after close session");

    /* Five fastcalls and five standard calls crossed the
     * station, each exactly once in each phase. */
    check(icpt_requests == 10 && icpt_responses == 10,
          "station wrapped every call exactly once");

    if (!failures)
        tinycplat_puts("OPTEETA-OK\n");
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
        tinycplat_puts("OPTEETA-FAIL start rc=");
        putx((uint64_t)(int64_t)rc);
        tinycplat_puts("\n");
        do_exit(3);
    }
    comp = tinycsec_component();
    tinycplat_puts("OPTEETA-STARTED vectors=");
    putx(comp->vectors);
    tinycplat_puts("\n");

    tinycsec_interceptor_set(opteeta_interceptor, 0);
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
