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

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; the secure-world surface
 * carries a weak definition of the same marker, as the
 * virtualization surface does in tinycvirt.c, so a program
 * that references this surface forms the same deployment
 * unit (program plus service image). */
__attribute__((weak)) const int __tinycsvc_required = 1;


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
    int comp_el1t;            /* the component's runtime entries
                               * run at EL1t, on its SP_EL0 stack:
                               * set for the OP-TEE component,
                               * whose SP_EL1 is a core-local
                               * pointer, not a stack            */
    uint64_t secure_base;
    uint64_t secure_size;
    tinycsec_interceptor_fn interceptor;
    void *interceptor_ctx;
    tinycsec_interceptor_fn rmi_interceptor;
    void *rmi_interceptor_ctx;
    tinycsec_interceptor_fn vendor_interceptor;
    void *vendor_interceptor_ctx;
    uint32_t sync_complete_fid;
    int sync_complete_fid_set;
    int inflight;             /* an NS->component call is served */
    int inflight_intercepted; /* ... with a response phase owed  */
    int inflight_yielding;    /* ... through the yield slot: it
                               * may suspend for RPC and resume   */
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
#define FP_WORDS ((int)(sizeof(struct tinycsec_a64_fpregs) / 8))

void tinycsec_monitor_init(void)
{
    int i;

    for (i = 0; i < (int)sizeof(M); i++)
        ((volatile uint8_t *)&M)[i] = 0;
    tinycsec_a64_el1_capture(&M.reset_el1);
    copy_words(&M.ns.el1, &M.reset_el1, EL1_WORDS);
    copy_words(&M.sec.el1, &M.reset_el1, EL1_WORDS);
    tinycsec_a64_fpregs_save(&M.ns.fp);
    copy_words(&M.sec.fp, &M.ns.fp, FP_WORDS);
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

void tinycsec_secure_window_get(uint64_t *base, uint64_t *size)
{
    if (base)
        *base = M.secure_base;
    if (size)
        *size = M.secure_size;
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

void tinycsec_vendor_interceptor_set(tinycsec_interceptor_fn fn,
                                     void *ctx)
{
    M.vendor_interceptor = fn;
    M.vendor_interceptor_ctx = ctx;
}

void tinycsec_sync_completion_fid_set(uint32_t fid)
{
    M.sync_complete_fid = fid;
    M.sync_complete_fid_set = fid != 0;
}

int tinycsec_sync_run(struct tinycsec_sync_ctx *ctx,
                      const struct tinycvirt_a64_smc_frame *frame,
                      volatile uint64_t *handoff_table)
{
    if (!ctx || !frame || !handoff_table)
        return TINYCSEC_E_INVAL;
    M.sync_outstanding = 1;
    M.sync_ctx = ctx;
    return tinycsec_sync_enter(ctx, frame, handoff_table);
}

/* Set the frame up for a runtime entry into the resident
 * component: the vector table's yield slot (offset 0) or fast
 * slot (offset 4), selected by the call's fast bit; the
 * component's saved stack; its EL1 register file and FP/SIMD
 * file restored.  A RETURN_FROM_RPC forward while a yielding
 * call is suspended is a continuation of that call, not a new
 * one: the in-flight bookkeeping (original fid, interception,
 * yielding kind) is kept, so the call still gets exactly one
 * response phase, at its completion. */
static int forward_frame(struct tinycvirt_a64_smc_frame *frame,
                         uint32_t fid)
{
    int resume = M.inflight && M.inflight_yielding &&
                 fid == TINYCSEC_OPTEE_SMC_CALL_RETURN_FROM_RPC;

    if (!M.comp.ready)
        return TINYCSEC_E_NOCOMP;
    frame->elr = M.comp.vectors + ((fid & 0x80000000u) ? 4u : 0u);
    /* The entry SPSR follows the component's own contract.
     * OP-TEE's SMC entries run at EL1t: the entry stack is
     * SP_EL0 (restored from the component's EL1 file below),
     * and SP_EL1 holds the component's core-local pointer.
     * A component installed by hand is entered at EL1h, on
     * the SP_EL1 stack its saved state carries.  Interrupts
     * are masked in both cases. */
    frame->spsr = M.comp_el1t ? 0x3C4   /* EL1t */
                              : 0x3C5;  /* EL1h */
    frame->sp = M.sec.gp.sp;
    frame->world = TINYCVIRT_A64_WORLD_SECURE;
    tinycsec_a64_el1_restore(&M.sec.el1);
    tinycsec_a64_fpregs_restore(&M.sec.fp);
    M.inflight = 1;
    if (!resume) {
        M.inflight_fid = fid;
        M.inflight_yielding = !(fid & 0x80000000u);
        M.inflight_intercepted = M.interceptor != 0;
    }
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

    /* Whichever world was running, its EL1 register file and
     * its FP/SIMD file are the live ones right now: capture
     * them (and the frame) as that world's saved state before
     * anything is restored or edited. */
    if (frame->world == TINYCVIRT_A64_WORLD_SECURE) {
        copy_words(&M.sec.gp, frame, FRAME_WORDS);
        tinycsec_a64_el1_capture(&M.sec.el1);
        tinycsec_a64_fpregs_save(&M.sec.fp);
    } else {
        copy_words(&M.ns.gp, frame, FRAME_WORDS);
        tinycsec_a64_el1_capture(&M.ns.el1);
        tinycsec_a64_fpregs_save(&M.ns.fp);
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
                    /* A yielding call whose first result word
                     * is an RPC code has not completed: it is
                     * suspended, waiting for the normal world
                     * to serve the RPC and resume it.  Deliver
                     * the suspension as-is - the call stays in
                     * flight and owes its response phase to its
                     * eventual completion, not to this return. */
                    int suspended = M.inflight_yielding &&
                        TINYCSEC_OPTEE_RETURN_IS_RPC(
                            (uint32_t)frame->x[1]);

                    for (i = 0; i < 4; i++)
                        res[i] = frame->x[1 + i];
                    if (!suspended)
                        M.inflight = 0;
                    if (!suspended && M.inflight_intercepted &&
                        M.interceptor) {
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
                    if (!suspended)
                        M.inflight_intercepted = 0;
                    copy_words(frame, &M.ns.gp, FRAME_WORDS);
                    for (i = 0; i < 4; i++)
                        frame->x[i] = res[i];
                    tinycsec_a64_el1_restore(&M.ns.el1);
                    tinycsec_a64_fpregs_restore(&M.ns.fp);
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
         * component, through the interception station.  A
         * RETURN_FROM_RPC that continues a suspended yielding
         * call is part of that call, not a new one: it is not
         * offered to the station, it forwards directly. */
        struct tinycsec_smc_event ev;
        int continuation = M.inflight && M.inflight_yielding &&
            fid == TINYCSEC_OPTEE_SMC_CALL_RETURN_FROM_RPC;

        ev.frame = frame;
        ev.fid = fid;
        ev.phase = TINYCSEC_PHASE_REQUEST;
        ev.forwarded = 0;
        if (M.interceptor && !continuation) {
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

    if (owner == 7) {
        /* Vendor EL3 services: the monitor's own vendor
         * station.  No station registered - the standard
         * unknown return, as this range always answered.
         * A station answers in place; there is no backend
         * behind this class to forward to.  When a
         * synchronous entry is outstanding and the answered
         * call is the registered completion function id, the
         * entry completes instead of the caller resuming. */
        if (M.vendor_interceptor) {
            struct tinycsec_smc_event ev;

            ev.frame = frame;
            ev.fid = fid;
            ev.phase = TINYCSEC_PHASE_REQUEST;
            ev.forwarded = 0;
            if (M.vendor_interceptor(&ev,
                                     M.vendor_interceptor_ctx) ==
                TINYCSEC_ANSWER) {
                if (M.sync_outstanding &&
                    M.sync_complete_fid_set &&
                    fid == M.sync_complete_fid)
                    return complete_sync(frame);
                return TINYCSEC_ACTION_RESUME;
            }
        }
        frame->x[0] = SMC_UNK64;
        return TINYCSEC_ACTION_RESUME;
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
    M.comp_el1t = 1;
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
    M.comp_el1t = 0;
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
    /* The component starts from its saved FP/SIMD state (the
     * reset state monitor_init captured), not from whatever the
     * monitor's own flow last left in the registers. */
    tinycsec_a64_fpregs_restore(&M.sec.fp);
    rc = tinycsec_sync_run(opts->sync, &f, opts->handoff);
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

/* --- the standard (yielding) call client ------------------------
 *
 * The responder's pool is a slice of the shared carveout: every
 * buffer it hands the core must live where the core can map it.
 * Allocations are tracked in the client's own table; the cookie
 * the core holds for a buffer is the buffer's address itself,
 * which is all the protocol asks a cookie to be - a value the
 * normal world chooses and later recognises. */

static uint64_t align_up64(uint64_t v, uint64_t a)
{
    return (v + a - 1) & ~(a - 1);
}

/* First-fit over the live allocation table.  Returns the base
 * address, or 0 when no slot or no room is left. */
static uint64_t rpc_pool_alloc(struct tinycsec_optee_client *cl,
                               uint64_t size, uint64_t align)
{
    uint64_t cand = cl->pool_base;
    uint64_t end = cl->pool_base + cl->pool_size;
    int slot = -1;
    int i;

    if (align < 8)
        align = 8;
    size = align_up64(size, 8);
    for (i = 0; i < (int)TINYCSEC_OPTEE_RPC_MAX_ALLOC; i++) {
        if (cl->alloc[i].size == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0)
        return 0;
    for (;;) {
        int moved = 0;

        cand = align_up64(cand, align);
        if (cand + size > end || cand + size < cand)
            return 0;
        for (i = 0; i < (int)TINYCSEC_OPTEE_RPC_MAX_ALLOC; i++) {
            uint64_t b = cl->alloc[i].base;
            uint64_t e = b + cl->alloc[i].size;

            if (cl->alloc[i].size == 0)
                continue;
            if (cand < e && b < cand + size) {
                cand = e;
                moved = 1;
            }
        }
        if (!moved)
            break;
    }
    cl->alloc[slot].base = cand;
    cl->alloc[slot].size = size;
    return cand;
}

static void rpc_pool_free(struct tinycsec_optee_client *cl,
                          uint64_t cookie)
{
    int i;

    for (i = 0; i < (int)TINYCSEC_OPTEE_RPC_MAX_ALLOC; i++) {
        if (cl->alloc[i].size != 0 && cl->alloc[i].base == cookie) {
            cl->alloc[i].base = 0;
            cl->alloc[i].size = 0;
            return;
        }
    }
}

static void rpc_fs_reset(void);

int tinycsec_optee_client_init(struct tinycsec_optee_client *cl,
                               uint64_t shm_base, uint64_t shm_size,
                               uint64_t pool_size,
                               tinycsec_optee_ta_lookup_fn ta_lookup,
                               tinycsec_optee_time_fn time_now,
                               void *ctx)
{
    int i;

    if (!cl || shm_size < 0x2000 || pool_size > shm_size - 0x1000)
        return TINYCSEC_E_INVAL;
    for (i = 0; i < (int)sizeof(*cl); i++)
        ((uint8_t *)cl)[i] = 0;
    cl->shm_base = shm_base;
    cl->shm_size = shm_size;
    cl->user_base = shm_base + 0x1000;
    cl->user_size = shm_size - 0x1000 - pool_size;
    cl->pool_base = shm_base + shm_size - pool_size;
    cl->pool_size = pool_size;
    cl->ta_lookup = ta_lookup;
    cl->time_now = time_now;
    cl->ctx = ctx;
    rpc_fs_reset();
    return 0;
}

struct tinycsec_optee_msg_arg *tinycsec_optee_client_msg(
    struct tinycsec_optee_client *cl)
{
    struct tinycsec_optee_msg_arg *arg =
        (struct tinycsec_optee_msg_arg *)cl->shm_base;
    uint64_t words = (sizeof(*arg) +
                      TINYCSEC_OPTEE_MSG_MAX_PARAMS *
                          sizeof(struct tinycsec_optee_msg_param)) /
                     8;
    uint64_t i;

    for (i = 0; i < words; i++)
        ((uint64_t *)arg)[i] = 0;
    return arg;
}

/* ----------------------------------------------------------------
 * The responder's REE filesystem (OPTEE_RPC_CMD_FS)
 *
 * A flat set of named byte files, held by the responder for the
 * client's lifetime: the filesystem the core's storage stack
 * keeps its files in - its TA database first - which a real
 * system gets from its supplicant's filesystem.  Files come and
 * go only through the FS sub-commands below, and every answer
 * reports the set's actual contents: a name that was never
 * created is not found, a read returns the bytes written.
 * One client is served at a time (the client's own contract),
 * so the set is a single instance, emptied by client_init.
 * ---------------------------------------------------------------- */

#define RPC_FS_MAX_FILES 8
#define RPC_FS_NAME_MAX  64
#define RPC_FS_FILE_MAX  32768
#define RPC_FS_MAX_FDS   8
#define RPC_FS_MAX_DIRS  4

static struct {
    int      used;
    char     name[RPC_FS_NAME_MAX];
    uint32_t size;
    uint8_t  data[RPC_FS_FILE_MAX];
} rpc_fs_files[RPC_FS_MAX_FILES];

static int rpc_fs_fds[RPC_FS_MAX_FDS];  /* file index, -1 = free */
static int rpc_fs_dirs[RPC_FS_MAX_DIRS]; /* next index to list,
                                          * -1 = free handle    */

static void rpc_fs_reset(void)
{
    int i;

    for (i = 0; i < RPC_FS_MAX_FILES; i++)
        rpc_fs_files[i].used = 0;
    for (i = 0; i < RPC_FS_MAX_FDS; i++)
        rpc_fs_fds[i] = -1;
    for (i = 0; i < RPC_FS_MAX_DIRS; i++)
        rpc_fs_dirs[i] = -1;
}

/* The name a memref parameter carries: a NUL-terminated string
 * inside the referenced buffer.  -1 if there is no terminator
 * within the buffer or the name exceeds the table's own. */
static int rpc_fs_name(const struct tinycsec_optee_msg_param *p,
                       char *out)
{
    const char *s = (const char *)p->u.tmem.buf_ptr;
    uint64_t n = p->u.tmem.size;
    uint64_t i;

    for (i = 0; i < n && i < RPC_FS_NAME_MAX; i++) {
        out[i] = s[i];
        if (s[i] == '\0')
            return 0;
    }
    return -1;
}

static int rpc_fs_find(const char *name)
{
    int i, j;

    for (i = 0; i < RPC_FS_MAX_FILES; i++) {
        if (!rpc_fs_files[i].used)
            continue;
        for (j = 0; name[j] && rpc_fs_files[i].name[j] == name[j];
             j++)
            ;
        if (name[j] == '\0' && rpc_fs_files[i].name[j] == '\0')
            return i;
    }
    return -1;
}

static int rpc_fs_fd_new(int file)
{
    int i;

    for (i = 0; i < RPC_FS_MAX_FDS; i++)
        if (rpc_fs_fds[i] < 0) {
            rpc_fs_fds[i] = file;
            return i + 1;
        }
    return -1;
}

static int rpc_fs_fd_file(uint64_t fd)
{
    int f;

    if (fd == 0 || fd > RPC_FS_MAX_FDS)
        return -1;
    f = rpc_fs_fds[fd - 1];
    if (f < 0 || !rpc_fs_files[f].used)
        return -1;
    return f;
}

static uint32_t rpc_fs_serve(struct tinycsec_optee_msg_param *p)
{
    uint32_t cmd = (uint32_t)p[0].u.value.a;
    char name[RPC_FS_NAME_MAX];
    int f, fd;

    switch (cmd) {
    case TINYCSEC_OPTEE_RPC_FS_OPEN:
    case TINYCSEC_OPTEE_RPC_FS_CREATE:
        if (rpc_fs_name(&p[1], name) != 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        f = rpc_fs_find(name);
        if (f < 0) {
            int i;

            if (cmd == TINYCSEC_OPTEE_RPC_FS_OPEN)
                return TINYCSEC_TEE_ERROR_ITEM_NOT_FOUND;
            for (i = 0; i < RPC_FS_MAX_FILES; i++)
                if (!rpc_fs_files[i].used) {
                    f = i;
                    break;
                }
            if (f < 0)
                return TINYCSEC_TEE_ERROR_OUT_OF_MEMORY;
            rpc_fs_files[f].used = 1;
            for (i = 0; name[i]; i++)
                rpc_fs_files[f].name[i] = name[i];
            rpc_fs_files[f].name[i] = '\0';
        }
        if (cmd == TINYCSEC_OPTEE_RPC_FS_CREATE)
            rpc_fs_files[f].size = 0;
        fd = rpc_fs_fd_new(f);
        if (fd < 0)
            return TINYCSEC_TEE_ERROR_OUT_OF_MEMORY;
        p[2].u.value.a = (uint64_t)fd;
        return TINYCSEC_TEE_SUCCESS;
    case TINYCSEC_OPTEE_RPC_FS_CLOSE:
        if (p[0].u.value.b == 0 || p[0].u.value.b > RPC_FS_MAX_FDS ||
            rpc_fs_fds[p[0].u.value.b - 1] < 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        rpc_fs_fds[p[0].u.value.b - 1] = -1;
        return TINYCSEC_TEE_SUCCESS;
    case TINYCSEC_OPTEE_RPC_FS_READ: {
        uint64_t off = p[0].u.value.c;
        uint64_t n = 0, i;

        f = rpc_fs_fd_file(p[0].u.value.b);
        if (f < 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        if (off < rpc_fs_files[f].size) {
            n = rpc_fs_files[f].size - off;
            if (n > p[1].u.tmem.size)
                n = p[1].u.tmem.size;
            for (i = 0; i < n; i++)
                ((uint8_t *)p[1].u.tmem.buf_ptr)[i] =
                    rpc_fs_files[f].data[off + i];
        }
        p[1].u.tmem.size = n;
        return TINYCSEC_TEE_SUCCESS;
    }
    case TINYCSEC_OPTEE_RPC_FS_WRITE: {
        uint64_t off = p[0].u.value.c;
        uint64_t n = p[1].u.tmem.size, i;

        f = rpc_fs_fd_file(p[0].u.value.b);
        if (f < 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        if (off > RPC_FS_FILE_MAX || n > RPC_FS_FILE_MAX - off)
            return TINYCSEC_TEE_ERROR_OUT_OF_MEMORY;
        for (i = rpc_fs_files[f].size; i < off; i++)
            rpc_fs_files[f].data[i] = 0;
        for (i = 0; i < n; i++)
            rpc_fs_files[f].data[off + i] =
                ((const uint8_t *)p[1].u.tmem.buf_ptr)[i];
        if (off + n > rpc_fs_files[f].size)
            rpc_fs_files[f].size = (uint32_t)(off + n);

        return TINYCSEC_TEE_SUCCESS;
    }
    case TINYCSEC_OPTEE_RPC_FS_TRUNCATE: {
        uint64_t len = p[0].u.value.c, i;

        f = rpc_fs_fd_file(p[0].u.value.b);
        if (f < 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        if (len > RPC_FS_FILE_MAX)
            return TINYCSEC_TEE_ERROR_OUT_OF_MEMORY;
        for (i = rpc_fs_files[f].size; i < len; i++)
            rpc_fs_files[f].data[i] = 0;
        rpc_fs_files[f].size = (uint32_t)len;
        return TINYCSEC_TEE_SUCCESS;
    }
    case TINYCSEC_OPTEE_RPC_FS_REMOVE:
        if (rpc_fs_name(&p[1], name) != 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        f = rpc_fs_find(name);
        if (f < 0)
            return TINYCSEC_TEE_ERROR_ITEM_NOT_FOUND;
        rpc_fs_files[f].used = 0;
        return TINYCSEC_TEE_SUCCESS;
    case TINYCSEC_OPTEE_RPC_FS_RENAME: {
        char newname[RPC_FS_NAME_MAX];
        int nf, i;

        if (rpc_fs_name(&p[1], name) != 0 ||
            rpc_fs_name(&p[2], newname) != 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        f = rpc_fs_find(name);
        if (f < 0)
            return TINYCSEC_TEE_ERROR_ITEM_NOT_FOUND;
        nf = rpc_fs_find(newname);
        if (nf >= 0 && nf != f) {
            if (!p[0].u.value.b)
                return TINYCSEC_TEE_ERROR_ACCESS_CONFLICT;
            rpc_fs_files[nf].used = 0;
        }
        for (i = 0; newname[i]; i++)
            rpc_fs_files[f].name[i] = newname[i];
        rpc_fs_files[f].name[i] = '\0';
        return TINYCSEC_TEE_SUCCESS;
    }
    case TINYCSEC_OPTEE_RPC_FS_OPENDIR: {
        int i;

        for (i = 0; i < RPC_FS_MAX_DIRS; i++)
            if (rpc_fs_dirs[i] < 0) {
                rpc_fs_dirs[i] = 0;
                p[2].u.value.a = (uint64_t)(i + 1);
                return TINYCSEC_TEE_SUCCESS;
            }
        return TINYCSEC_TEE_ERROR_OUT_OF_MEMORY;
    }
    case TINYCSEC_OPTEE_RPC_FS_READDIR: {
        uint64_t h = p[0].u.value.b;
        uint64_t len = 0, i;

        if (h == 0 || h > RPC_FS_MAX_DIRS || rpc_fs_dirs[h - 1] < 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        f = rpc_fs_dirs[h - 1];
        while (f < RPC_FS_MAX_FILES && !rpc_fs_files[f].used)
            f++;
        if (f >= RPC_FS_MAX_FILES)
            return TINYCSEC_TEE_ERROR_ITEM_NOT_FOUND;
        while (rpc_fs_files[f].name[len])
            len++;
        if (len + 1 > p[1].u.tmem.size)
            return TINYCSEC_TEE_ERROR_SHORT_BUFFER;
        for (i = 0; i <= len; i++)
            ((char *)p[1].u.tmem.buf_ptr)[i] =
                rpc_fs_files[f].name[i];
        p[1].u.tmem.size = len + 1;
        rpc_fs_dirs[h - 1] = f + 1;
        return TINYCSEC_TEE_SUCCESS;
    }
    case TINYCSEC_OPTEE_RPC_FS_CLOSEDIR:
        if (p[0].u.value.b == 0 || p[0].u.value.b > RPC_FS_MAX_DIRS ||
            rpc_fs_dirs[p[0].u.value.b - 1] < 0)
            return TINYCSEC_TEE_ERROR_BAD_PARAMETERS;
        rpc_fs_dirs[p[0].u.value.b - 1] = -1;
        return TINYCSEC_TEE_SUCCESS;
    default:
        return TINYCSEC_TEE_ERROR_NOT_SUPPORTED;
    }
}

/* Serve one RPC command message (the core's request block at
 * the address the RPC return named).  Only the request's own
 * fields are edited; the answer is the block's ret field. */
static void rpc_serve_cmd(struct tinycsec_optee_client *cl,
                          struct tinycsec_optee_msg_arg *ra)
{
    struct tinycsec_optee_msg_param *p = ra->params;

    cl->n_rpc_cmd++;
    ra->ret = TINYCSEC_TEE_ERROR_NOT_SUPPORTED;
    ra->ret_origin = 0;
    switch (ra->cmd) {
    case TINYCSEC_OPTEE_RPC_CMD_LOAD_TA: {
        /* Two phases, as the core drives them: with no buffer
         * yet (buf_ptr 0) the request is a size query - report
         * the image size; with a buffer, copy the image in and
         * report its true size. */
        const uint8_t *img = 0;
        uint64_t img_size = 0;

        cl->n_load_ta++;
        if (cl->ta_lookup)
            img = cl->ta_lookup((const uint8_t *)&p[0].u.value,
                                &img_size, cl->ctx);
        if (!img) {
            ra->ret = TINYCSEC_TEE_ERROR_ITEM_NOT_FOUND;
            break;
        }
        if (p[1].u.tmem.buf_ptr == 0) {
            p[1].u.tmem.size = img_size;
            ra->ret = TINYCSEC_TEE_SUCCESS;
            break;
        }
        if (p[1].u.tmem.size < img_size) {
            ra->ret = TINYCSEC_TEE_ERROR_SHORT_BUFFER;
            break;
        }
        {
            uint8_t *dst = (uint8_t *)p[1].u.tmem.buf_ptr;
            uint64_t i;

            for (i = 0; i < img_size; i++)
                dst[i] = img[i];
        }
        p[1].u.tmem.size = img_size;
        ra->ret = TINYCSEC_TEE_SUCCESS;
        break;
    }
    case TINYCSEC_OPTEE_RPC_CMD_FS:
        ra->ret = rpc_fs_serve(p);
        break;
    case TINYCSEC_OPTEE_RPC_CMD_SHM_ALLOC: {
        /* The request's single parameter arrives as a value
         * (type, size, alignment); the answer replaces it with
         * the allocated buffer as a temporary-memory output,
         * the protocol's own shape for this command. */
        uint64_t size = p[0].u.value.b;
        uint64_t base = rpc_pool_alloc(cl, size, p[0].u.value.c);

        cl->n_shm_alloc++;
        if (!base) {
            ra->ret = TINYCSEC_TEE_ERROR_OUT_OF_MEMORY;
            break;
        }
        p[0].attr = TINYCSEC_OPTEE_MSG_ATTR_TYPE_TMEM_OUTPUT;
        p[0].u.tmem.buf_ptr = base;
        p[0].u.tmem.size = size;
        p[0].u.tmem.shm_ref = base;
        ra->ret = TINYCSEC_TEE_SUCCESS;
        break;
    }
    case TINYCSEC_OPTEE_RPC_CMD_SHM_FREE:
        cl->n_shm_free++;
        rpc_pool_free(cl, p[0].u.value.b);
        ra->ret = TINYCSEC_TEE_SUCCESS;
        break;
    case TINYCSEC_OPTEE_RPC_CMD_GET_TIME:
        cl->n_get_time++;
        if (cl->time_now) {
            uint32_t ms = 0;

            p[0].u.value.a = cl->time_now(cl->ctx, &ms);
            p[0].u.value.b = ms;
            ra->ret = TINYCSEC_TEE_SUCCESS;
        }
        break;
    default:
        cl->n_rpc_unknown++;
        break;
    }
}

/* Turn a suspended call's return registers into the resume
 * call: the thread handle in x[3] and the untouched resume
 * registers stay exactly as delivered; the registers each RPC
 * defines as its answer are filled in. */
static void rpc_serve(struct tinycsec_optee_client *cl,
                      struct tinycvirt_a64_smc_args *a)
{
    uint32_t rpc = (uint32_t)a->x[0];
    uint64_t ans1 = 0, ans2 = 0, ans4 = 0, ans5 = 0;

    switch (rpc) {
    case TINYCSEC_OPTEE_RPC_ALLOC: {
        uint64_t base = rpc_pool_alloc(cl, a->x[1], 8);

        cl->n_rpc_alloc++;
        if (base) {
            ans1 = base >> 32;
            ans2 = base & 0xFFFFFFFFu;
            ans4 = base >> 32;   /* the cookie is the address */
            ans5 = base & 0xFFFFFFFFu;
        }
        break;
    }
    case TINYCSEC_OPTEE_RPC_FREE:
        cl->n_rpc_free++;
        rpc_pool_free(cl, (a->x[1] << 32) | (a->x[2] & 0xFFFFFFFFu));
        break;
    case TINYCSEC_OPTEE_RPC_CMD: {
        uint64_t cookie = (a->x[1] << 32) | (a->x[2] & 0xFFFFFFFFu);

        rpc_serve_cmd(cl, (struct tinycsec_optee_msg_arg *)cookie);
        break;
    }
    case TINYCSEC_OPTEE_RPC_FOREIGN_INTR:
        /* Nothing to serve: resume at once. */
        break;
    default:
        break;
    }
    a->x[0] = TINYCSEC_OPTEE_SMC_CALL_RETURN_FROM_RPC;
    a->x[1] = ans1;
    a->x[2] = ans2;
    /* a->x[3] is the thread handle: preserved as delivered. */
    a->x[4] = ans4;
    a->x[5] = ans5;
    /* a->x[6], a->x[7]: preserved as delivered. */
}

uint32_t tinycsec_optee_call_with_arg(
    struct tinycsec_optee_client *cl,
    struct tinycsec_optee_msg_arg *arg)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = TINYCSEC_OPTEE_SMC_CALL_WITH_ARG;
    a.x[1] = (uint64_t)arg >> 32;
    a.x[2] = (uint64_t)arg & 0xFFFFFFFFu;
    for (i = 3; i < 8; i++)
        a.x[i] = 0;
    for (;;) {
        uint32_t rc;

        tinycvirt_a64_smc_call(&a);
        rc = (uint32_t)a.x[0];
        if (!TINYCSEC_OPTEE_RETURN_IS_RPC(rc))
            return rc;
        rpc_serve(cl, &a);
    }
}

/* The convenience layer's outcome convention: the TEE result
 * when the call completed, the SMC return code when the core
 * refused the call itself. */
int tinycsec_optee_open_session(struct tinycsec_optee_client *cl,
                                const uint8_t uuid[16],
                                uint32_t *session, uint32_t *origin)
{
    struct tinycsec_optee_msg_arg *arg =
        tinycsec_optee_client_msg(cl);
    uint32_t rc;
    int i;

    arg->cmd = TINYCSEC_OPTEE_MSG_CMD_OPEN_SESSION;
    arg->num_params = 2;
    arg->params[0].attr = TINYCSEC_OPTEE_MSG_ATTR_META |
                          TINYCSEC_OPTEE_MSG_ATTR_TYPE_VALUE_INPUT;
    arg->params[1].attr = TINYCSEC_OPTEE_MSG_ATTR_META |
                          TINYCSEC_OPTEE_MSG_ATTR_TYPE_VALUE_INPUT;
    for (i = 0; i < 16; i++)
        ((uint8_t *)&arg->params[0].u.value)[i] = uuid[i];
    arg->params[1].u.value.c = TINYCSEC_OPTEE_MSG_LOGIN_PUBLIC;
    rc = tinycsec_optee_call_with_arg(cl, arg);
    if (rc != TINYCSEC_OPTEE_RETURN_OK)
        return (int)rc;
    if (origin)
        *origin = arg->ret_origin;
    if (arg->ret == TINYCSEC_TEE_SUCCESS && session)
        *session = arg->session;
    return (int)arg->ret;
}

/* Message parameters move word by word, like everything else
 * in this file: a struct assignment would make the compiler
 * call memmove, which the freestanding world does not have. */
static void copy_msg_param(struct tinycsec_optee_msg_param *dst,
                           const struct tinycsec_optee_msg_param *src)
{
    uint64_t *d = (uint64_t *)dst;
    const uint64_t *s = (const uint64_t *)src;
    int i;

    for (i = 0; i < 4; i++)
        d[i] = s[i];
}

int tinycsec_optee_invoke_command(struct tinycsec_optee_client *cl,
                                  uint32_t session, uint32_t func,
                                  struct tinycsec_optee_msg_param *params,
                                  uint32_t num_params,
                                  uint32_t *origin)
{
    struct tinycsec_optee_msg_arg *arg =
        tinycsec_optee_client_msg(cl);
    uint32_t rc;
    uint32_t i;

    if (num_params > TINYCSEC_OPTEE_MSG_MAX_PARAMS)
        return TINYCSEC_E_INVAL;
    arg->cmd = TINYCSEC_OPTEE_MSG_CMD_INVOKE_COMMAND;
    arg->session = session;
    arg->func = func;
    arg->num_params = num_params;
    for (i = 0; i < num_params; i++)
        copy_msg_param(&arg->params[i], &params[i]);
    rc = tinycsec_optee_call_with_arg(cl, arg);
    for (i = 0; i < num_params; i++)
        copy_msg_param(&params[i], &arg->params[i]);
    if (rc != TINYCSEC_OPTEE_RETURN_OK)
        return (int)rc;
    if (origin)
        *origin = arg->ret_origin;
    return (int)arg->ret;
}

int tinycsec_optee_close_session(struct tinycsec_optee_client *cl,
                                 uint32_t session, uint32_t *origin)
{
    struct tinycsec_optee_msg_arg *arg =
        tinycsec_optee_client_msg(cl);
    uint32_t rc;

    arg->cmd = TINYCSEC_OPTEE_MSG_CMD_CLOSE_SESSION;
    arg->session = session;
    arg->num_params = 0;
    rc = tinycsec_optee_call_with_arg(cl, arg);
    if (rc != TINYCSEC_OPTEE_RETURN_OK)
        return (int)rc;
    if (origin)
        *origin = arg->ret_origin;
    return (int)arg->ret;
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

int tinycsec_rmi_rmm_state_get(uint32_t *state)
{
    uint64_t s = 0;
    int rc = rmi_simple(TINYCSEC_RMI_RMM_STATE_GET, 0, 0, 0, 0, &s,
                        0);

    if (rc == 0 && state)
        *state = (uint32_t)s;
    return rc;
}

int tinycsec_rmi_rmm_activate(void)
{
    return rmi_simple(TINYCSEC_RMI_RMM_ACTIVATE, 0, 0, 0, 0, 0, 0);
}

/* One range-delegation protocol run: issue the command at
 * the cursor, drive any stateful operation it hands back
 * with OP_CONTINUE, then resume at the cursor the reply
 * reports until the range is covered. */
static int rmi_range_op(uint32_t fid, uint64_t addr, uint64_t end)
{
    uint64_t cursor = addr;
    int guard = 0;

    while (cursor < end) {
        struct tinycvirt_a64_smc_args a;
        int rc, i;

        a.x[0] = fid;
        a.x[1] = cursor;
        a.x[2] = end;
        for (i = 3; i < 8; i++)
            a.x[i] = 0;
        tinycvirt_a64_smc_call(&a);
        if (a.x[0] == SMC_UNK64)
            return TINYCSEC_E_NO_RMM;
        rc = (int)(a.x[0] & 0xffu);
        while (rc == TINYCSEC_RMI_INCOMPLETE ||
               rc == TINYCSEC_RMI_BUSY) {
            uint64_t handle = a.x[1];

            if (++guard > 4096)
                return TINYCSEC_E_INVAL;
            a.x[0] = TINYCSEC_RMI_OP_CONTINUE;
            a.x[1] = handle;
            for (i = 2; i < 8; i++)
                a.x[i] = 0;
            tinycvirt_a64_smc_call(&a);
            if (a.x[0] == SMC_UNK64)
                return TINYCSEC_E_NO_RMM;
            rc = (int)(a.x[0] & 0xffu);
        }
        if (rc != TINYCSEC_RMI_SUCCESS)
            return rc;
        if (a.x[1] <= cursor || a.x[1] > end)
            return TINYCSEC_E_INVAL;
        cursor = a.x[1];
    }
    return 0;
}

int tinycsec_rmi_granule_range_delegate(uint64_t addr, uint64_t end)
{
    return rmi_range_op(TINYCSEC_RMI_GRANULE_RANGE_DELEGATE, addr,
                        end);
}

int tinycsec_rmi_granule_range_undelegate(uint64_t addr, uint64_t end)
{
    return rmi_range_op(TINYCSEC_RMI_GRANULE_RANGE_UNDELEGATE, addr,
                        end);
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

int tinycsec_rmi_psci_complete(uint64_t rec, uint64_t status)
{
    return rmi_simple(TINYCSEC_RMI_PSCI_COMPLETE, rec, status,
                      0, 0, 0, 0);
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
