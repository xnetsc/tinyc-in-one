/*
 * tinycsec-aarch64.c - the secure-world surface on aarch64: the
 * EL3 monitor core (world switching over the EL1 register file,
 * SMC routing through the interception station, the secure memory
 * window), the OP-TEE component (version-2 image loading, the
 * boot hand-off, the OPTEE_SMC_* client surface) and the CCA/RMI
 * host surface.
 *
 * The monitor is a dispatch core: the EL3 vector glue owns the
 * vectors and the exception return, this file owns every routing
 * decision.  A world switch is expressed entirely in the frame
 * the glue is handed back - general registers, stack, entry from
 * the frame, the EL1 register file restored here before the glue
 * exception-returns - plus SCR_EL3.NS, which the glue derives
 * from frame->world.
 */
#include "tinycsec.h"

/* ----------------------------------------------------------------
 * 1. The EL1 register file, captured and restored whole
 * ---------------------------------------------------------------- */

void tinycsec_a64_el1_capture(struct tinycsec_a64_el1_regs *r)
{
    r->sctlr_el1      = tinycsec_a64_sctlr_el1_read();
    r->actlr_el1      = tinycsec_a64_actlr_el1_read();
    r->cpacr_el1      = tinycsec_a64_cpacr_el1_read();
    r->csselr_el1     = tinycsec_a64_csselr_el1_read();
    r->sp_el0         = tinycsec_a64_sp_el0_read();
    r->ttbr0_el1      = tinycsec_a64_ttbr0_el1_read();
    r->ttbr1_el1      = tinycsec_a64_ttbr1_el1_read();
    r->tcr_el1        = tinycsec_a64_tcr_el1_read();
    r->elr_el1        = tinycsec_a64_elr_el1_read();
    r->spsr_el1       = tinycsec_a64_spsr_el1_read();
    r->esr_el1        = tinycsec_a64_esr_el1_read();
    r->far_el1        = tinycsec_a64_far_el1_read();
    r->mair_el1       = tinycsec_a64_mair_el1_read();
    r->amair_el1      = tinycsec_a64_amair_el1_read();
    r->vbar_el1       = tinycsec_a64_vbar_el1_read();
    r->contextidr_el1 = tinycsec_a64_contextidr_el1_read();
    r->tpidr_el0      = tinycsec_a64_tpidr_el0_read();
    r->tpidr_el1      = tinycsec_a64_tpidr_el1_read();
    r->tpidrro_el0    = tinycsec_a64_tpidrro_el0_read();
    r->par_el1        = tinycsec_a64_par_el1_read();
    r->afsr0_el1      = tinycsec_a64_afsr0_el1_read();
    r->afsr1_el1      = tinycsec_a64_afsr1_el1_read();
    r->mdscr_el1      = tinycsec_a64_mdscr_el1_read();
    r->mdccint_el1    = tinycsec_a64_mdccint_el1_read();
}

void tinycsec_a64_el1_restore(const struct tinycsec_a64_el1_regs *r)
{
    tinycsec_a64_sctlr_el1_write(r->sctlr_el1);
    tinycsec_a64_actlr_el1_write(r->actlr_el1);
    tinycsec_a64_cpacr_el1_write(r->cpacr_el1);
    tinycsec_a64_csselr_el1_write(r->csselr_el1);
    tinycsec_a64_sp_el0_write(r->sp_el0);
    tinycsec_a64_ttbr0_el1_write(r->ttbr0_el1);
    tinycsec_a64_ttbr1_el1_write(r->ttbr1_el1);
    tinycsec_a64_tcr_el1_write(r->tcr_el1);
    tinycsec_a64_elr_el1_write(r->elr_el1);
    tinycsec_a64_spsr_el1_write(r->spsr_el1);
    tinycsec_a64_esr_el1_write(r->esr_el1);
    tinycsec_a64_far_el1_write(r->far_el1);
    tinycsec_a64_mair_el1_write(r->mair_el1);
    tinycsec_a64_amair_el1_write(r->amair_el1);
    tinycsec_a64_vbar_el1_write(r->vbar_el1);
    tinycsec_a64_contextidr_el1_write(r->contextidr_el1);
    tinycsec_a64_tpidr_el0_write(r->tpidr_el0);
    tinycsec_a64_tpidr_el1_write(r->tpidr_el1);
    /* tpidrro_el0 is read-only: captured, never restored */
    tinycsec_a64_par_el1_write(r->par_el1);
    tinycsec_a64_afsr0_el1_write(r->afsr0_el1);
    tinycsec_a64_afsr1_el1_write(r->afsr1_el1);
    tinycsec_a64_mdscr_el1_write(r->mdscr_el1);
    tinycsec_a64_mdccint_el1_write(r->mdccint_el1);
}

/* ----------------------------------------------------------------
 * 2. The monitor
 * ---------------------------------------------------------------- */

#define SMC_UNK64 ((uint64_t)0xFFFFFFFFu)

static struct {
    struct tinycsec_world_state ns;
    struct tinycsec_world_state sec;
    struct tinycsec_a64_el1_regs reset_el1;
    struct tinycsec_component_info comp;
    uint64_t secure_base;
    uint64_t secure_size;
    tinycsec_interceptor_fn interceptor;
    void *interceptor_ctx;
    tinycsec_interceptor_fn rmi_interceptor;
    void *rmi_interceptor_ctx;
    int inflight;             /* an NS->component call is served */
    int inflight_intercepted; /* ... with a response phase owed  */
    uint32_t inflight_fid;
    int sync_outstanding;
    struct tinycsec_sync_ctx *sync_ctx;
} M;

/* Word-wise copy for the monitor's context blocks: the flat
 * runtime has no memmove for the compiler to call, and a saved
 * context is a fixed array of words in any case. */
static void copy_words(void *dst, const void *src, int words)
{
    uint64_t *d = (uint64_t *)dst;
    const uint64_t *s = (const uint64_t *)src;
    int i;

    for (i = 0; i < words; i++)
        d[i] = s[i];
}

#define FRAME_WORDS ((int)(sizeof(struct tinycvirt_a64_smc_frame) / 8))
#define EL1_WORDS ((int)(sizeof(struct tinycsec_a64_el1_regs) / 8))

void tinycsec_monitor_init(void)
{
    int i;

    for (i = 0; i < (int)sizeof(M); i++)
        ((volatile uint8_t *)&M)[i] = 0;
    tinycsec_a64_el1_capture(&M.reset_el1);
    copy_words(&M.ns.el1, &M.reset_el1, EL1_WORDS);
    copy_words(&M.sec.el1, &M.reset_el1, EL1_WORDS);
    M.ns.gp.world = TINYCVIRT_A64_WORLD_NONSECURE;
    M.sec.gp.world = TINYCVIRT_A64_WORLD_SECURE;
    M.ns.valid = 1;
    M.sec.valid = 1;
}

void tinycsec_secure_window_set(uint64_t base, uint64_t size)
{
    M.secure_base = base;
    M.secure_size = size;
}

int tinycsec_secure_range_ok(uint64_t addr, uint64_t size)
{
    if (M.secure_size == 0)
        return 0;
    if (addr < M.secure_base)
        return 0;
    if (addr - M.secure_base > M.secure_size)
        return 0;
    if (size > M.secure_size - (addr - M.secure_base))
        return 0;
    return 1;
}

const struct tinycsec_component_info *tinycsec_component(void)
{
    return &M.comp;
}

void tinycsec_interceptor_set(tinycsec_interceptor_fn fn, void *ctx)
{
    M.interceptor = fn;
    M.interceptor_ctx = ctx;
}

void tinycsec_rmi_interceptor_set(tinycsec_interceptor_fn fn,
                                  void *ctx)
{
    M.rmi_interceptor = fn;
    M.rmi_interceptor_ctx = ctx;
}

/* Set the frame up for a runtime entry into the resident
 * component: the vector table's yield slot (offset 0) or fast
 * slot (offset 4), selected by the call's fast bit; the
 * component's saved stack; its EL1 register file restored. */
static int forward_frame(struct tinycvirt_a64_smc_frame *frame,
                         uint32_t fid)
{
    if (!M.comp.ready)
        return TINYCSEC_E_NOCOMP;
    frame->elr = M.comp.vectors + ((fid & 0x80000000u) ? 4u : 0u);
    frame->spsr = 0x3C5; /* EL1h, interrupts masked */
    frame->sp = M.sec.gp.sp;
    frame->world = TINYCVIRT_A64_WORLD_SECURE;
    tinycsec_a64_el1_restore(&M.sec.el1);
    M.inflight = 1;
    M.inflight_fid = fid;
    M.inflight_intercepted = M.interceptor != 0;
    return 0;
}

int tinycsec_event_forward(struct tinycsec_smc_event *ev)
{
    int rc = forward_frame(ev->frame, ev->fid);

    if (rc == 0)
        ev->forwarded = 1;
    return rc;
}

/* A synchronous entry completes: the world's return values go to
 * the waiting monitor caller, and the glue resumes it. */
static enum tinycsec_action complete_sync(
    struct tinycvirt_a64_smc_frame *frame)
{
    int i;

    for (i = 0; i < 8; i++)
        M.sync_ctx->result[i] = frame->x[i];
    M.sync_outstanding = 0;
    M.sync_ctx = 0;
    return TINYCSEC_ACTION_SYNC_RETURN;
}

enum tinycsec_action tinycsec_dispatch(
    struct tinycvirt_a64_smc_frame *frame)
{
    uint32_t fid = (uint32_t)frame->x[0];
    unsigned owner = tinycvirt_a64_smc_fid_owner(fid);
    unsigned number = tinycvirt_a64_smc_fid_number(fid);

    /* Whichever world was running, its EL1 register file is the
     * live one right now: capture it (and the frame) as that
     * world's saved state before anything is restored or edited. */
    if (frame->world == TINYCVIRT_A64_WORLD_SECURE) {
        copy_words(&M.sec.gp, frame, FRAME_WORDS);
        tinycsec_a64_el1_capture(&M.sec.el1);
    } else {
        copy_words(&M.ns.gp, frame, FRAME_WORDS);
        tinycsec_a64_el1_capture(&M.ns.el1);
    }

    /* The Arm architecture calls (owner 0) are the monitor's
     * own identity services, answered for both worlds before
     * any routing: a secure component asks SMCCC_VERSION
     * during its boot, before it reports anything else. */
    if (owner == 0) {
        if (fid == 0x80000000u) { /* SMCCC_VERSION */
            frame->x[0] = 0x00010002u; /* SMCCC 1.2 */
            return TINYCSEC_ACTION_RESUME;
        }
        if (fid == 0x80000001u) { /* SMCCC_ARCH_FEATURES */
            uint32_t q = (uint32_t)frame->x[1];

            frame->x[0] = (q == 0x80000000u || q == 0x80000001u ||
                           q == 0x80008000u)
                              ? 0
                              : SMC_UNK64; /* NOT_SUPPORTED */
            return TINYCSEC_ACTION_RESUME;
        }
        if (fid == 0x80008000u) { /* SMCCC_ARCH_WORKAROUND_1 */
            /* The workaround itself is a branch-predictor
             * invalidate at the monitor; under this monitor
             * there is no predictor state to flush, so the
             * call completes as TF-A's does, reporting
             * success. */
            frame->x[0] = 0;
            return TINYCSEC_ACTION_RESUME;
        }
        frame->x[0] = SMC_UNK64;
        return TINYCSEC_ACTION_RESUME;
    }

    if (frame->world == TINYCVIRT_A64_WORLD_SECURE) {
        /* The component reports to the monitor (OPTEED owner). */
        if (owner == TINYCSEC_OPTEED_OWNER) {
            if (fid == TINYCSEC_OPTEED_RETURN_ENTRY_DONE) {
                M.comp.vectors = frame->x[1];
                M.comp.ready = 1;
                if (M.sync_outstanding)
                    return complete_sync(frame);
                return TINYCSEC_ACTION_RESUME;
            }
            if (fid == TINYCSEC_OPTEED_RETURN_CALL_DONE) {
                if (M.inflight) {
                    uint64_t res[4];
                    int i;

                    for (i = 0; i < 4; i++)
                        res[i] = frame->x[1 + i];
                    M.inflight = 0;
                    if (M.inflight_intercepted && M.interceptor) {
                        struct tinycvirt_a64_smc_frame scratch;
                        struct tinycsec_smc_event ev;

                        for (i = 0; i < 31; i++)
                            scratch.x[i] = 0;
                        for (i = 0; i < 4; i++)
                            scratch.x[i] = res[i];
                        scratch.sp = 0;
                        scratch.elr = 0;
                        scratch.spsr = 0;
                        scratch.esr = 0;
                        scratch.world = TINYCVIRT_A64_WORLD_NONSECURE;
                        ev.frame = &scratch;
                        ev.fid = M.inflight_fid;
                        ev.phase = TINYCSEC_PHASE_RESPONSE;
                        ev.forwarded = 1;
                        (void)M.interceptor(&ev, M.interceptor_ctx);
                        for (i = 0; i < 4; i++)
                            res[i] = scratch.x[i];
                    }
                    M.inflight_intercepted = 0;
                    copy_words(frame, &M.ns.gp, FRAME_WORDS);
                    for (i = 0; i < 4; i++)
                        frame->x[i] = res[i];
                    tinycsec_a64_el1_restore(&M.ns.el1);
                    return TINYCSEC_ACTION_SWITCH;
                }
                if (M.sync_outstanding)
                    return complete_sync(frame);
                return TINYCSEC_ACTION_RESUME;
            }
            /* Other OPTEED returns (cpu on/off/resume/suspend
             * completions) finish a synchronous entry when one is
             * outstanding; there is no other waiter for them. */
            if (M.sync_outstanding)
                return complete_sync(frame);
        }
        frame->x[0] = SMC_UNK64;
        return TINYCSEC_ACTION_RESUME;
    }

    /* From the normal world. */
    if (owner == 50 || owner == 63) {
        /* Trusted OS / Trusted OS API: bound for the resident
         * component, through the interception station. */
        struct tinycsec_smc_event ev;

        ev.frame = frame;
        ev.fid = fid;
        ev.phase = TINYCSEC_PHASE_REQUEST;
        ev.forwarded = 0;
        if (M.interceptor) {
            enum tinycsec_decision d =
                M.interceptor(&ev, M.interceptor_ctx);
            if (d == TINYCSEC_ANSWER)
                return TINYCSEC_ACTION_RESUME;
            if (ev.forwarded)
                return TINYCSEC_ACTION_SWITCH;
        }
        if (forward_frame(frame, fid) != 0) {
            frame->x[0] = SMC_UNK64;
            return TINYCSEC_ACTION_RESUME;
        }
        return TINYCSEC_ACTION_SWITCH;
    }

    if (owner == 4) {
        /* Standard services: PSCI at the monitor itself, the RMI
         * range behind it. */
        if (fid == 0x84000000u) { /* PSCI_VERSION */
            frame->x[0] = 0x00010001u; /* PSCI 1.1 */
            return TINYCSEC_ACTION_RESUME;
        }
        if (tinycvirt_a64_smc_fid_is_64(fid) &&
            number >= 0x150 && number < 0x210) {
            /* RMI function range: no RMM is resident in this
             * monitor, so the range answers SMC_UNK - the same
             * report a platform without CCA gives.  A
             * registered RMI interceptor is offered the call
             * first and may answer it in place; forwarding it
             * changes nothing, there is no backend. */
            if (M.rmi_interceptor) {
                struct tinycsec_smc_event ev;

                ev.frame = frame;
                ev.fid = fid;
                ev.phase = TINYCSEC_PHASE_REQUEST;
                ev.forwarded = 0;
                if (M.rmi_interceptor(&ev,
                                      M.rmi_interceptor_ctx) ==
                    TINYCSEC_ANSWER)
                    return TINYCSEC_ACTION_RESUME;
            }
            frame->x[0] = SMC_UNK64;
            return TINYCSEC_ACTION_RESUME;
        }
    }

    frame->x[0] = SMC_UNK64;
    return TINYCSEC_ACTION_RESUME;
}

/* ----------------------------------------------------------------
 * 3. The OP-TEE component
 * ---------------------------------------------------------------- */

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int tinycsec_optee_parse(const void *blob, uint64_t *entry)
{
    const uint8_t *b = (const uint8_t *)blob;
    const struct tinycsec_optee_header *h =
        (const struct tinycsec_optee_header *)blob;
    uint32_t i;
    uint64_t pager_addr = 0;
    int have_pager = 0;

    if (h->magic != TINYCSEC_OPTEE_MAGIC)
        return TINYCSEC_E_MAGIC;
    if (h->version != TINYCSEC_OPTEE_VERSION)
        return TINYCSEC_E_VERSION;
    if (h->arch != TINYCSEC_OPTEE_ARCH64)
        return TINYCSEC_E_ARCH;
    if (h->nb_images < 1 || h->nb_images > 2)
        return TINYCSEC_E_INVAL;
    for (i = 0; i < h->nb_images; i++) {
        const uint8_t *ip = b + sizeof(*h) + i * 16;
        uint64_t addr = ((uint64_t)rd32(ip) << 32) | rd32(ip + 4);
        uint32_t id = rd32(ip + 8);
        uint32_t size = rd32(ip + 12);

        if (!tinycsec_secure_range_ok(addr, size))
            return TINYCSEC_E_RANGE;
        if (id == 0) {
            pager_addr = addr;
            have_pager = 1;
        } else if (id != 1) {
            return TINYCSEC_E_INVAL;
        }
    }
    if (!have_pager)
        return TINYCSEC_E_INVAL;
    if (entry)
        *entry = pager_addr;
    return 0;
}

int tinycsec_optee_load(const void *blob)
{
    const uint8_t *b = (const uint8_t *)blob;
    const struct tinycsec_optee_header *h =
        (const struct tinycsec_optee_header *)blob;
    uint64_t entry;
    uint32_t i;
    uint64_t off;
    int rc = tinycsec_optee_parse(blob, &entry);

    if (rc != 0)
        return rc;
    off = sizeof(*h) + (uint64_t)h->nb_images * 16;
    for (i = 0; i < h->nb_images; i++) {
        const uint8_t *ip = b + sizeof(*h) + i * 16;
        uint64_t addr = ((uint64_t)rd32(ip) << 32) | rd32(ip + 4);
        uint32_t size = rd32(ip + 12);
        uint8_t *dst = (uint8_t *)addr;
        uint32_t j;

        for (j = 0; j < size; j++)
            dst[j] = b[off + j];
        off += size;
    }
    M.comp.name = "OP-TEE";
    M.comp.entry = entry;
    M.comp.vectors = 0;
    M.comp.ready = 0;
    return 0;
}

int tinycsec_optee_start(const struct tinycsec_optee_start_options *opts)
{
    struct tinycsec_start_options so;
    int rc;

    if (!opts || !opts->blob)
        return TINYCSEC_E_INVAL;
    rc = tinycsec_optee_load(opts->blob);
    if (rc != 0)
        return rc;
    so.arg0 = 0; /* parts contiguous: no separate pageable address */
    so.arg2 = opts->dtb;
    so.init_sp = opts->start.init_sp;
    so.sync = opts->start.sync;
    so.handoff = opts->start.handoff;
    return tinycsec_component_start(&so);
}

int tinycsec_component_install(const char *name, uint64_t entry)
{
    M.comp.name = name;
    M.comp.entry = entry;
    M.comp.vectors = 0;
    M.comp.ready = 0;
    return 0;
}

const struct tinycsec_world_state *tinycsec_world_state(int world)
{
    return world == TINYCVIRT_A64_WORLD_SECURE ? &M.sec : &M.ns;
}

int tinycsec_component_start(const struct tinycsec_start_options *opts)
{
    struct tinycvirt_a64_smc_frame f;
    int rc;
    int i;

    if (!opts || !opts->sync || !opts->handoff)
        return TINYCSEC_E_INVAL;
    if (M.comp.entry == 0)
        return TINYCSEC_E_NOCOMP;
    for (i = 0; i < 31; i++)
        f.x[i] = 0;
    f.x[0] = opts->arg0;
    f.x[2] = opts->arg2;
    f.sp = opts->init_sp;
    f.elr = M.comp.entry;
    f.spsr = 0x3C5; /* EL1h, interrupts masked */
    f.esr = 0;
    f.world = TINYCVIRT_A64_WORLD_SECURE;
    M.sync_outstanding = 1;
    M.sync_ctx = opts->sync;
    rc = tinycsec_sync_enter(opts->sync, &f, opts->handoff);
    if (rc != 0)
        return rc;
    if (!M.comp.ready ||
        opts->sync->result[0] != TINYCSEC_OPTEED_RETURN_ENTRY_DONE ||
        M.comp.vectors == 0)
        return TINYCSEC_E_ENTRY;
    return 0;
}

/* --- the client surface ----------------------------------------- */

static void client_call(struct tinycvirt_a64_smc_args *a)
{
    tinycvirt_a64_smc_call(a);
}

uint32_t tinycsec_optee_calls_count(void)
{
    struct tinycvirt_a64_smc_args a;

    a.x[0] = TINYCSEC_OPTEE_SMC_CALLS_COUNT;
    a.x[1] = a.x[2] = a.x[3] = a.x[4] = a.x[5] = a.x[6] = a.x[7] = 0;
    client_call(&a);
    return (uint32_t)a.x[0];
}

void tinycsec_optee_calls_uid(uint32_t uid[4])
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = TINYCSEC_OPTEE_SMC_CALLS_UID;
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    client_call(&a);
    for (i = 0; i < 4; i++)
        uid[i] = (uint32_t)a.x[i];
}

void tinycsec_optee_get_os_revision(uint32_t *major, uint32_t *minor,
                                    uint32_t *build_id)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = TINYCSEC_OPTEE_SMC_GET_OS_REVISION;
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    client_call(&a);
    if (major)
        *major = (uint32_t)a.x[0];
    if (minor)
        *minor = (uint32_t)a.x[1];
    if (build_id)
        *build_id = (uint32_t)a.x[2];
}

uint32_t tinycsec_optee_exchange_capabilities(uint32_t *caps)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = TINYCSEC_OPTEE_SMC_EXCHANGE_CAPS;
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    client_call(&a);
    if (caps)
        *caps = (uint32_t)a.x[1];
    return (uint32_t)a.x[0];
}

uint32_t tinycsec_optee_get_shm_config(uint64_t *start, uint64_t *size,
                                       int *cached)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = TINYCSEC_OPTEE_SMC_GET_SHM_CONFIG;
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    client_call(&a);
    if (start)
        *start = a.x[1];
    if (size)
        *size = a.x[2];
    if (cached)
        *cached = a.x[3] != 0;
    return (uint32_t)a.x[0];
}

/* ----------------------------------------------------------------
 * 4. CCA: the RMI host surface
 * ---------------------------------------------------------------- */

static int rmi_status(struct tinycvirt_a64_smc_args *a)
{
    if (a->x[0] == SMC_UNK64)
        return TINYCSEC_E_NO_RMM;
    return (int)a->x[0];
}

int tinycsec_rmi_version(uint32_t requested, uint32_t *lower,
                         uint32_t *higher)
{
    struct tinycvirt_a64_smc_args a;
    int rc;

    a.x[0] = TINYCSEC_RMI_VERSION;
    a.x[1] = requested;
    a.x[2] = a.x[3] = a.x[4] = a.x[5] = a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
    rc = rmi_status(&a);
    if (rc == 0) {
        if (lower)
            *lower = (uint32_t)a.x[1];
        if (higher)
            *higher = (uint32_t)a.x[2];
    }
    return rc;
}

int tinycsec_rmi_features(uint64_t index, uint64_t *value)
{
    struct tinycvirt_a64_smc_args a;
    int rc;

    a.x[0] = TINYCSEC_RMI_FEATURES;
    a.x[1] = index;
    a.x[2] = a.x[3] = a.x[4] = a.x[5] = a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
    rc = rmi_status(&a);
    if (rc == 0 && value)
        *value = a.x[1];
    return rc;
}

static int rmi_simple(uint32_t fid, uint64_t x1, uint64_t x2,
                      uint64_t x3, uint64_t x4, uint64_t *o1,
                      uint64_t *o2)
{
    struct tinycvirt_a64_smc_args a;
    int rc;

    a.x[0] = fid;
    a.x[1] = x1;
    a.x[2] = x2;
    a.x[3] = x3;
    a.x[4] = x4;
    a.x[5] = a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
    rc = rmi_status(&a);
    if (o1)
        *o1 = a.x[1];
    if (o2)
        *o2 = a.x[2];
    return rc;
}

int tinycsec_rmi_granule_delegate(uint64_t addr)
{
    return rmi_simple(TINYCSEC_RMI_GRANULE_DELEGATE, addr, 0, 0, 0,
                      0, 0);
}

int tinycsec_rmi_granule_undelegate(uint64_t addr)
{
    return rmi_simple(TINYCSEC_RMI_GRANULE_UNDELEGATE, addr, 0, 0, 0,
                      0, 0);
}

int tinycsec_rmi_realm_create(uint64_t rd, uint64_t params_addr)
{
    return rmi_simple(TINYCSEC_RMI_REALM_CREATE, rd, params_addr, 0,
                      0, 0, 0);
}

int tinycsec_rmi_realm_activate(uint64_t rd)
{
    return rmi_simple(TINYCSEC_RMI_REALM_ACTIVATE, rd, 0, 0, 0, 0, 0);
}

int tinycsec_rmi_realm_destroy(uint64_t rd)
{
    return rmi_simple(TINYCSEC_RMI_REALM_DESTROY, rd, 0, 0, 0, 0, 0);
}

int tinycsec_rmi_rtt_create(uint64_t rd, uint64_t rtt, uint64_t ipa,
                            int64_t level)
{
    return rmi_simple(TINYCSEC_RMI_RTT_CREATE, rd, rtt, ipa,
                      (uint64_t)level, 0, 0);
}

int tinycsec_rmi_rtt_destroy(uint64_t rd, uint64_t ipa, int64_t level,
                             uint64_t *rtt_out, int64_t *level_out)
{
    uint64_t o1 = 0, o2 = 0;
    int rc = rmi_simple(TINYCSEC_RMI_RTT_DESTROY, rd, ipa,
                        (uint64_t)level, 0, &o1, &o2);

    if (rtt_out)
        *rtt_out = o1;
    if (level_out)
        *level_out = (int64_t)o2;
    return rc;
}

int tinycsec_rmi_data_create(uint64_t rd, uint64_t data, uint64_t ipa,
                             uint64_t src, uint64_t flags)
{
    struct tinycvirt_a64_smc_args a;

    a.x[0] = TINYCSEC_RMI_DATA_CREATE;
    a.x[1] = rd;
    a.x[2] = data;
    a.x[3] = ipa;
    a.x[4] = src;
    a.x[5] = flags;
    a.x[6] = a.x[7] = 0;
    tinycvirt_a64_smc_call(&a);
    return rmi_status(&a);
}

int tinycsec_rmi_data_create_unknown(uint64_t rd, uint64_t data,
                                     uint64_t ipa)
{
    return rmi_simple(TINYCSEC_RMI_DATA_CREATE_UNKNOWN, rd, data, ipa,
                      0, 0, 0);
}

int tinycsec_rmi_data_destroy(uint64_t rd, uint64_t ipa,
                              uint64_t *data_out, uint64_t *ipa_out)
{
    return rmi_simple(TINYCSEC_RMI_DATA_DESTROY, rd, ipa, 0, 0,
                      data_out, ipa_out);
}

int tinycsec_rmi_rec_create(uint64_t rd, uint64_t rec,
                            uint64_t params_addr)
{
    return rmi_simple(TINYCSEC_RMI_REC_CREATE, rd, rec, params_addr,
                      0, 0, 0);
}

int tinycsec_rmi_rec_destroy(uint64_t rec)
{
    return rmi_simple(TINYCSEC_RMI_REC_DESTROY, rec, 0, 0, 0, 0, 0);
}

int tinycsec_rmi_rec_enter(uint64_t rec,
                           struct tinycsec_rmi_rec_run *run)
{
    return rmi_simple(TINYCSEC_RMI_REC_ENTER, rec, (uint64_t)run, 0,
                      0, 0, 0);
}

int tinycsec_rmi_rtt_init_ripas(uint64_t rd, uint64_t base,
                                uint64_t top)
{
    return rmi_simple(TINYCSEC_RMI_RTT_INIT_RIPAS, rd, base, top, 0,
                      0, 0);
}

int tinycsec_rmi_rtt_set_ripas(uint64_t rd, uint64_t rec,
                               uint64_t base, uint64_t top)
{
    uint64_t o1 = 0;
    int rc = rmi_simple(TINYCSEC_RMI_RTT_SET_RIPAS, rd, rec, base,
                        top, &o1, 0);

    (void)o1;
    return rc;
}

/* --- convenience: realm setup ------------------------------------ */

#define RMI_GRANULE 4096ull
#define RMI_MEASURE_CONTENT 1ull
#define RMI_REC_RUNNABLE 1ull

int tinycsec_realm_setup(struct tinycsec_realm *realm,
                         const struct tinycsec_realm_options *opts,
                         struct tinycsec_rmi_realm_params *params,
                         struct tinycsec_rmi_rec_params *rec_params)
{
    uint64_t ndata, i;
    uint64_t rd, rtt, rec;
    int rc;

    if (!realm || !opts || !params || !rec_params)
        return TINYCSEC_E_INVAL;
    if (opts->image_size == 0 ||
        (opts->image_size & (RMI_GRANULE - 1)) != 0 ||
        (opts->image_ipa & (RMI_GRANULE - 1)) != 0)
        return TINYCSEC_E_INVAL;
    ndata = opts->image_size / RMI_GRANULE;
    if (opts->pool_count < ndata + 3)
        return TINYCSEC_E_INVAL;
    rd = opts->pool_base;
    rtt = opts->pool_base + RMI_GRANULE;
    rec = opts->pool_base + (ndata + 2) * RMI_GRANULE;
    realm->rd = rd;
    realm->rtt_base = rtt;
    realm->rec = rec;
    realm->stage = TINYCSEC_REALM_EMPTY;

    for (i = 0; i < opts->pool_count; i++) {
        rc = tinycsec_rmi_granule_delegate(opts->pool_base +
                                           i * RMI_GRANULE);
        if (rc != 0)
            return rc;
    }
    realm->stage = TINYCSEC_REALM_DELEGATED;

    for (i = 0; i < (int)sizeof(*params); i++)
        ((uint8_t *)params)[i] = 0;
    params->s2sz = opts->ipa_bits;
    params->algorithm = 0; /* RMI hash algorithm: SHA-256 */
    params->rtt_base = rtt;
    params->rtt_level_start = 2;
    params->rtt_num_start = 1;
    params->vmid = 0;
    rc = tinycsec_rmi_realm_create(rd, (uint64_t)params);
    if (rc != 0)
        return rc;
    realm->stage = TINYCSEC_REALM_CREATED;

    rc = tinycsec_rmi_rtt_init_ripas(rd, opts->image_ipa,
                                     opts->image_ipa +
                                         opts->image_size);
    if (rc != 0)
        return rc;
    for (i = 0; i < ndata; i++) {
        uint64_t data = opts->pool_base + (2 + i) * RMI_GRANULE;

        rc = tinycsec_rmi_data_create(
            rd, data, opts->image_ipa + i * RMI_GRANULE,
            opts->image_addr + i * RMI_GRANULE, RMI_MEASURE_CONTENT);
        if (rc != 0)
            return rc;
    }
    realm->stage = TINYCSEC_REALM_POPULATED;

    for (i = 0; i < (int)sizeof(*rec_params); i++)
        ((uint8_t *)rec_params)[i] = 0;
    rec_params->flags = RMI_REC_RUNNABLE;
    rec_params->mpidr = 0;
    rec_params->pc = opts->entry_ipa;
    rc = tinycsec_rmi_rec_create(rd, rec, (uint64_t)rec_params);
    if (rc != 0)
        return rc;
    realm->stage = TINYCSEC_REALM_REC_READY;

    rc = tinycsec_rmi_realm_activate(rd);
    if (rc != 0)
        return rc;
    realm->stage = TINYCSEC_REALM_ACTIVE;
    return 0;
}

int tinycsec_realm_enter(struct tinycsec_realm *realm,
                         struct tinycsec_rmi_rec_run *run)
{
    if (!realm || !run)
        return TINYCSEC_E_INVAL;
    return tinycsec_rmi_rec_enter(realm->rec, run);
}
