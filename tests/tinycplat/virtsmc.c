/* aarch64 SMC two-sided test: the payload runs at EL3
 * (the secure=on stub is its firmware) as the monitor under
 * test.  The stub installs its own EL3 vector table and
 * publishes its enter-world entry in a fixed pointer table
 * at 0x400FF000; the payload publishes the library's SMC
 * dispatch entry in the same table before the first SMC can
 * occur, registers an SMC handler with the library,
 * prepares a non-secure world and a secure world as library
 * frames, and drops into the non-secure world through the
 * stub's enter-world entry.  From there:
 *
 *   1. the NS world calls the library's psci_version() - an
 *      SMC out to the monitor - and the handler answers it
 *      (the call surface running against this library's own
 *      dispatch core, the monitor side of the same surface);
 *   2. the NS world asks for a world switch: the handler
 *      saves the NS frame with world_save, refills the
 *      dispatch frame from the secure world's saved frame
 *      with world_restore, and answers SWITCH; the stub glue
 *      flips SCR_EL3.NS and exception-returns into the
 *      secure world;
 *   3. the secure world leaves its mark in the mailbox and
 *      asks to switch back the same way;
 *   4. the NS world verifies the mark and exits.
 *
 * Prints VIRTSMC-OK (from the NS world) and returns 0.
 */
#include "tinycvirt.h"

/* The stub/payload hand-off table (see the stub's header):
 * [1] __smc_enter_world is filled by the stub; [2] the SMC
 * dispatch entry is filled by main below before the first
 * SMC.  Exiting goes through the stub instead: FID
 * 0x840000F2 is intercepted by the stub's SMC entry (the
 * code travels in x1) because a semihosting trap from the
 * non-secure world does not reach qemu. */
#define SMC_TABLE ((void *volatile *)0x400FF000ul)
#define FID_STUB_EXIT 0x840000F2u

static void test_exit(int code)
{
    struct tinycvirt_a64_smc_args a;
    int i;
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = FID_STUB_EXIT;
    a.x[1] = (uint64_t)(long)code;
    tinycvirt_a64_smc_call(&a);
    for (;;)
        ;
}

static void enter_world(struct tinycvirt_a64_smc_frame *frame)
{
    ((void (*)(struct tinycvirt_a64_smc_frame *))SMC_TABLE[1])(frame);
    for (;;)
        ;
}

#define MAILBOX ((volatile uint64_t *)0x41000000ul)
#define FID_SWITCH_TO_SECURE 0x840000F0u
#define FID_SWITCH_BACK      0x840000F1u

static struct tinycvirt_a64_world_ctx ns_saved;
static struct tinycvirt_a64_world_ctx s_saved;
static int handler_errors;

static enum tinycvirt_a64_smc_action on_smc(
    struct tinycvirt_a64_smc_frame *frame, void *ctx)
{
    uint32_t fid = tinycvirt_a64_smc_fid(frame);
    (void)ctx;
    if (fid == TINYCVIRT_A64_PSCI_VERSION) {
        /* PSCI is a 32-bit standard-service call (OEN 4):
         * the FID decode helpers must agree */
        if (tinycvirt_a64_smc_fid_owner(fid) != 4
            || tinycvirt_a64_smc_fid_is_64(fid)
            || tinycvirt_a64_smc_fid_number(fid) != 0)
            handler_errors++;
        if (frame->world != TINYCVIRT_A64_WORLD_NONSECURE)
            handler_errors++;
        frame->x[0] = 0x10001;      /* PSCI v1.1 */
        return TINYCVIRT_A64_SMC_RESUME;
    }
    if (fid == FID_SWITCH_TO_SECURE) {
        if (frame->world != TINYCVIRT_A64_WORLD_NONSECURE)
            handler_errors++;
        tinycvirt_a64_world_save(&ns_saved, frame);
        if (!s_saved.valid)
            handler_errors++;
        tinycvirt_a64_world_restore(&s_saved, frame);
        return TINYCVIRT_A64_SMC_SWITCH;
    }
    if (fid == FID_SWITCH_BACK) {
        if (frame->world != TINYCVIRT_A64_WORLD_SECURE)
            handler_errors++;
        tinycvirt_a64_world_save(&s_saved, frame);
        tinycvirt_a64_world_restore(&ns_saved, frame);
        frame->x[0] = 0;            /* the switch's result */
        return TINYCVIRT_A64_SMC_SWITCH;
    }
    frame->x[0] = TINYCVIRT_A64_SMC_UNK;
    return TINYCVIRT_A64_SMC_RESUME;
}

static void secure_main(void)
{
    struct tinycvirt_a64_smc_args a;
    int i;
    MAILBOX[2] = 0x5EC0DEul;
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = FID_SWITCH_BACK;
    tinycvirt_a64_smc_call(&a);
    /* a switch back never returns here */
    MAILBOX[7] = 51;
    for (;;)
        ;
}

static void ns_main(void)
{
    struct tinycvirt_a64_smc_args a;
    uint64_t v;
    int i;

    v = tinycvirt_a64_psci_version();
    if (v != 0x10001)
        test_exit(41);
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = FID_SWITCH_TO_SECURE;
    tinycvirt_a64_smc_call(&a);
    /* resumed here after the secure world's switch back */
    if (a.x[0] != 0)
        test_exit(42);
    if (MAILBOX[2] != 0x5EC0DEul)
        test_exit(43);
    if (handler_errors)
        test_exit(44);
    tinycplat_puts("VIRTSMC-OK\n");
    test_exit(0);
    for (;;)
        ;
}

static void fill_frame(struct tinycvirt_a64_smc_frame *f,
                       unsigned long entry, unsigned long stack,
                       int world)
{
    int i;
    for (i = 0; i < 31; i++)
        f->x[i] = 0;
    f->sp = stack;
    f->elr = entry;
    f->spsr = 0x3C5;                /* EL1h, DAIF masked */
    f->esr = 0;
    f->world = world;
}

int main(void)
{
    struct tinycvirt_a64_smc_frame ns_frame;
    int i;

    tinycplat_console_bringup(0);
    for (i = 0; i < 16; i++)
        MAILBOX[i] = 0;
    handler_errors = 0;

    SMC_TABLE[2] = (void *)tinycvirt_a64_smc_dispatch;
    tinycvirt_a64_smc_handler_register(on_smc, 0);

    /* the secure world, prepared and parked as a saved frame */
    fill_frame(&s_saved.frame, (unsigned long)secure_main, 0x40400000ul,
               TINYCVIRT_A64_WORLD_SECURE);
    s_saved.valid = 1;

    /* the non-secure world: entered once, one-way */
    fill_frame(&ns_frame, (unsigned long)ns_main, 0x40500000ul,
               TINYCVIRT_A64_WORLD_NONSECURE);
    enter_world(&ns_frame);
    for (;;)
        ;
    return 0;
}
