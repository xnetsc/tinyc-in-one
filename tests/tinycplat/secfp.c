/* secfp.c - FP/SIMD context proof for the secure-world
 * monitor (tinycsec): each world's FP/SIMD register file and
 * FPCR/FPSR must survive world switches bit for bit, in both
 * directions.  Same shape as secmon.c: the payload is the
 * monitor (EL3), a homemade component runs in the secure
 * world, the normal world drives it with real SMCs.
 *
 * The component seeds its FP state with a known pattern at
 * init and snapshots the expectation.  On every fast call it
 * snapshots its live FP state on entry and compares it word
 * for word against the expectation (the monitor must have
 * restored exactly the state the component last had), then
 * does scalar and vector FP work - the results ride back in
 * the CALL_DONE words - stamps a call-count pattern into q31,
 * and re-snapshots: that post-call state is the next call's
 * expectation.  The normal world does the mirror image: it
 * programs its own FP pattern, calls, and verifies its state
 * comes back bit-identical, with two different patterns
 * across two calls, so a monitor that restored a stale or a
 * foreign file in either direction fails a word compare.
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

#define FID_FPFAST 0xB20000F1u /* the component's fast call */

#define FP_WORDS 66 /* 32 q registers x 2 words, FPCR, FPSR */

/* Expected FP results, bit patterns: 1.0/3.0 in binary64
 * round-to-nearest, that value times 3.0, and 1.5 * 4.0. */
#define EXP_DIV 0x3FD5555555555555ull
#define EXP_MUL 0x3FF0000000000000ull
#define EXP_VEC 0x4018000000000000ull

extern char fp_vectors[];
extern const uint64_t fp_consts[];
void fp_compute(const uint64_t *tab, uint64_t *out);
void fp_set_q31(const uint64_t *buf);

/* --- the component (secure world) ---------------------------- */

static uint64_t fp_expect[FP_WORDS];
static uint64_t fp_live[FP_WORDS];
static uint64_t fp_res[3];
static uint64_t fp_q31buf[2];
static uint64_t fp_mismatch;
static uint64_t fp_calls;

/* A distinctive, word-unique FP file image: every q word a
 * different value, FPCR as given, FPSR zero. */
static void fill_pattern(uint64_t *buf, uint64_t tag, uint64_t fpcr)
{
    int i;

    for (i = 0; i < 64; i++)
        buf[i] = tag ^ (0x9E3779B97F4A7C15ull * (uint64_t)(i + 1));
    buf[64] = fpcr;
    buf[65] = 0;
}

void fp_init_c(void)
{
    struct tinycvirt_a64_smc_args a;
    uint64_t seed[FP_WORDS];
    int i;

    tinycsec_a64_vbar_el1_write((uint64_t)fp_vectors);
    /* FP access in this world is this world's own enable
     * (its CPACR_EL1, which the monitor then keeps per
     * world): set it before the first FP instruction. */
    tinycsec_a64_cpacr_el1_write(
        tinycsec_a64_cpacr_el1_read() | (3ull << 20));
    /* Seed pattern P0: FZ set, round-to-nearest. */
    fill_pattern(seed, 0xA5A5A5A5A5A5A5A5ull, 0x01000000ull);
    tinycsec_a64_fpregs_restore(
        (struct tinycsec_a64_fpregs *)seed);
    tinycsec_a64_fpregs_save(
        (struct tinycsec_a64_fpregs *)fp_expect);
    a.x[0] = TINYCSEC_OPTEED_RETURN_ENTRY_DONE;
    a.x[1] = (uint64_t)fp_vectors;
    for (i = 2; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    for (;;) { }
}

void fp_fast_c(uint64_t fid, uint64_t nonce)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    (void)fid;
    (void)nonce;
    /* The live FP file on entry must be exactly the state
     * this component last had: the monitor restored it. */
    tinycsec_a64_fpregs_save((struct tinycsec_a64_fpregs *)fp_live);
    for (i = 0; i < FP_WORDS; i++)
        if (fp_live[i] != fp_expect[i])
            fp_mismatch++;
    /* FP work: scalar divide and multiply, one vector
     * multiply; the vector result is checked here against its
     * known bit pattern and folded into the mismatch count. */
    fp_compute(fp_consts, fp_res);
    if (fp_res[2] != EXP_VEC)
        fp_mismatch++;
    /* Leave a per-call mark in q31, then snapshot: this state
     * is what the next entry must see again. */
    fp_calls++;
    fp_q31buf[0] = 0xC0DE0000ull + fp_calls;
    fp_q31buf[1] = 0xC0DE1111ull + fp_calls;
    fp_set_q31(fp_q31buf);
    tinycsec_a64_fpregs_save(
        (struct tinycsec_a64_fpregs *)fp_expect);

    a.x[0] = TINYCSEC_OPTEED_RETURN_CALL_DONE;
    a.x[1] = fp_res[0];
    a.x[2] = fp_res[1];
    a.x[3] = fp_mismatch;
    a.x[4] = fp_calls;
    for (i = 5; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    for (;;) { }
}

/* --- the normal world ----------------------------------------- */

typedef void (*enter_world_fn)(struct tinycvirt_a64_smc_frame *);

static int failures;

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("SECFP-FAIL ");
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

/* Program pattern, call, verify the pattern is intact after. */
static void ns_round(uint64_t tag, uint64_t fpcr, uint64_t call_no)
{
    uint64_t pat[FP_WORDS], back[FP_WORDS], res[4];
    int i;
    int same = 1;

    fill_pattern(pat, tag, fpcr);
    tinycsec_a64_fpregs_restore(
        (struct tinycsec_a64_fpregs *)pat);
    ns_call(FID_FPFAST, res);
    check(res[0] == EXP_DIV, "secure-side fdiv result");
    check(res[1] == EXP_MUL, "secure-side fmul result");
    check(res[2] == 0, "component FP state polluted or FP work wrong");
    check(res[3] == call_no, "component call count");
    tinycsec_a64_fpregs_save((struct tinycsec_a64_fpregs *)back);
    for (i = 0; i < FP_WORDS; i++)
        if (back[i] != pat[i])
            same = 0;
    check(same, "normal-world FP state polluted by the switch");
}

static void ns_main(void)
{
    /* FP access at EL1 is this world's own enable to set. */
    tinycsec_a64_cpacr_el1_write(
        tinycsec_a64_cpacr_el1_read() | (3ull << 20));

    ns_round(0x1111111111111111ull, 0, 1);
    ns_round(0x5A5A5A5A5A5A5A5Aull, 0x01000000ull, 2);

    if (!failures)
        tinycplat_puts("SECFP-OK\n");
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

    rc = tinycsec_component_install("fakefp", (uint64_t)fp_init_c);
    check(rc == 0, "component install");
    so.arg0 = 0;
    so.arg2 = 0;
    so.init_sp = FAKE_STACK;
    so.sync = &sync;
    so.handoff = SMC_TABLE;
    rc = tinycsec_component_start(&so);
    check(rc == 0, "component start");
    comp = tinycsec_component();
    check(comp->ready && comp->vectors == (uint64_t)fp_vectors,
          "component reported its vector table");
    if (failures) {
        tinycplat_puts("SECFP-FAIL monitor-side setup\n");
        for (;;) { }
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
