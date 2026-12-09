/*
 * tinycsec-fwenv-aarch64.c - constructing the TrustZone
 * firmware environment (tinycsec-fwenv.h): the construction
 * steps over one build state, the delivery channel the
 * service side pushes the component image through, and the
 * one-call convenience construction built from the steps.
 *
 * The channel is the monitor's vendor-service station
 * (tinycsec.h): the service side's agent, entered
 * synchronously by tinycsec_fwenv_chan_run(), issues the
 * channel calls as SMCs; the station's handler below lands
 * each chunk in the build's staging area, and the COMMIT
 * call - registered as the station's completion function id -
 * completes the synchronous entry, so control returns to the
 * construction with the whole image staged.  The monitor
 * never goes and reads the service side's storage itself:
 * bytes arrive through the channel, or they do not arrive.
 */
#include "tinycsec-fwenv.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


/* The boot stub's hand-off table, when the caller does not
 * name one: the address the stubs of this library publish
 * (tests' aarch64-sec-stub.S and its siblings). */
#define FWENV_STUB_TABLE ((volatile uint64_t *)0x400FF000ull)

/* Entry scratch for callers that pass no sync context. */
static struct tinycsec_sync_ctx fwenv_sync;

/* The build the channel station currently serves (one
 * transfer at a time, as the monitor serves one component). */
static struct tinycsec_fwenv_build *fwenv_armed;

static int fwenv_fail(struct tinycsec_fwenv_build *b, int rc,
                      uint64_t expected, uint64_t actual)
{
    b->fail_rc = rc;
    b->fail_expected = expected;
    b->fail_actual = actual;
    return rc;
}

/* ----------------------------------------------------------------
 * Layer 1: the steps
 * ---------------------------------------------------------------- */

void tinycsec_fwenv_build_init(struct tinycsec_fwenv_build *b)
{
    int i;

    if (!b)
        return;
    for (i = 0; i < (int)sizeof(*b); i++)
        ((uint8_t *)b)[i] = 0;
    b->stage = TINYCSEC_FWENV_EMPTY;
}

static int fwenv_setup(struct tinycsec_fwenv_build *b,
                       uint64_t window_base, uint64_t window_size,
                       int set_window, int do_init,
                       struct tinycsec_sync_ctx *sync,
                       volatile uint64_t *handoff)
{
    if (!b)
        return TINYCSEC_E_INVAL;
    if (set_window && window_size == 0)
        return fwenv_fail(b, TINYCSEC_E_INVAL, 1, 0);
    b->sync = sync ? sync : &fwenv_sync;
    b->handoff = handoff ? handoff : FWENV_STUB_TABLE;
    if (do_init)
        tinycsec_monitor_init();
    if (set_window)
        tinycsec_secure_window_set(window_base, window_size);
    /* Publish the dispatch: from here the glue routes SMCs
     * to the library's monitor. */
    b->handoff[2] = (uint64_t)(void *)tinycsec_dispatch;
    b->stage = TINYCSEC_FWENV_SETUP;
    return 0;
}

int tinycsec_fwenv_monitor_setup(struct tinycsec_fwenv_build *b,
                                 uint64_t window_base,
                                 uint64_t window_size,
                                 struct tinycsec_sync_ctx *sync,
                                 volatile uint64_t *handoff)
{
    return fwenv_setup(b, window_base, window_size, 1, 1, sync,
                       handoff);
}

int tinycsec_fwenv_take_image(struct tinycsec_fwenv_build *b,
                              const void *data, uint64_t size)
{
    uint64_t entry;
    int rc;

    if (!b)
        return TINYCSEC_E_INVAL;
    if (b->stage < TINYCSEC_FWENV_SETUP)
        return fwenv_fail(b, TINYCSEC_FWENV_E_STATE,
                          TINYCSEC_FWENV_SETUP, (uint64_t)b->stage);
    if (!data || size == 0)
        return fwenv_fail(b, TINYCSEC_FWENV_E_SOURCE, 1,
                          data ? size : 0);
    if (size < sizeof(struct tinycsec_optee_header) + 16u)
        return fwenv_fail(b, TINYCSEC_E_INVAL,
                          sizeof(struct tinycsec_optee_header) + 16u,
                          size);
    rc = tinycsec_optee_parse(data, &entry);
    if (rc != 0)
        return fwenv_fail(b, rc, 0, 0);
    b->image = data;
    b->image_size = size;
    b->from_staging = 0;
    b->stage = TINYCSEC_FWENV_SOURCED;
    return 0;
}

/* --- the delivery channel --------------------------------------- */

/* The station handler: runs inside the monitor's dispatch,
 * in the event shape every station shares.  Answers the
 * channel calls in place; anything else in the vendor range
 * is not this channel's and is left to the standard unknown
 * return.  The COMMIT answer carries the transfer's verdict
 * in x[0] - the first failure recorded along the way, if
 * any - and the dispatch completes the outstanding
 * synchronous entry on it, so even a failed transfer returns
 * control to the construction, with the reason. */
static enum tinycsec_decision fwenv_chan_handler(
    struct tinycsec_smc_event *ev, void *ctx)
{
    struct tinycsec_fwenv_build *b =
        (struct tinycsec_fwenv_build *)ctx;
    struct tinycvirt_a64_smc_frame *f = ev->frame;
    uint64_t x1 = f->x[1];

    switch (ev->fid) {
    case TINYCSEC_FWENV_CHAN_BEGIN: {
        uint64_t total = x1;

        if (b->image_size != 0 || b->received != 0) {
            fwenv_fail(b, TINYCSEC_FWENV_E_CHAN, b->received,
                       total);
            f->x[0] = (uint64_t)(int64_t)TINYCSEC_FWENV_E_CHAN;
            return TINYCSEC_ANSWER;
        }
        if (total == 0) {
            fwenv_fail(b, TINYCSEC_E_INVAL, 1, 0);
            f->x[0] = (uint64_t)(int64_t)TINYCSEC_E_INVAL;
            return TINYCSEC_ANSWER;
        }
        if (total > b->staging_size) {
            fwenv_fail(b, TINYCSEC_FWENV_E_STAGING,
                       b->staging_size, total);
            f->x[0] = (uint64_t)(int64_t)TINYCSEC_FWENV_E_STAGING;
            return TINYCSEC_ANSWER;
        }
        b->image_size = total;
        f->x[0] = 0;
        return TINYCSEC_ANSWER;
    }
    case TINYCSEC_FWENV_CHAN_WRITE: {
        uint64_t off = x1;
        const uint8_t *src = (const uint8_t *)f->x[2];
        uint64_t len = f->x[3];
        uint64_t i;

        if (b->image_size == 0 || off != b->received ||
            len == 0 || len > b->image_size - off) {
            fwenv_fail(b, TINYCSEC_FWENV_E_CHAN, b->received, off);
            f->x[0] = (uint64_t)(int64_t)TINYCSEC_FWENV_E_CHAN;
            return TINYCSEC_ANSWER;
        }
        for (i = 0; i < len; i++)
            ((uint8_t *)b->staging_addr)[off + i] = src[i];
        b->received += len;
        f->x[0] = 0;
        return TINYCSEC_ANSWER;
    }
    case TINYCSEC_FWENV_CHAN_COMMIT:
        if (b->fail_rc != 0) {
            /* An earlier step of this transfer already
             * failed; its verdict is the transfer's. */
            f->x[0] = (uint64_t)(int64_t)b->fail_rc;
        } else if (b->image_size == 0 ||
                   b->received != b->image_size) {
            fwenv_fail(b, TINYCSEC_FWENV_E_CHAN, b->image_size,
                       b->received);
            f->x[0] = (uint64_t)(int64_t)TINYCSEC_FWENV_E_CHAN;
        } else {
            f->x[0] = 0;
        }
        return TINYCSEC_ANSWER;
    default:
        return TINYCSEC_FORWARD; /* not the channel's: the
                                  * dispatch answers SMC_UNK */
    }
}

int tinycsec_fwenv_chan_arm(struct tinycsec_fwenv_build *b,
                            uint64_t staging_addr,
                            uint64_t staging_size)
{
    if (!b)
        return TINYCSEC_E_INVAL;
    if (b->stage < TINYCSEC_FWENV_SETUP)
        return fwenv_fail(b, TINYCSEC_FWENV_E_STATE,
                          TINYCSEC_FWENV_SETUP, (uint64_t)b->stage);
    if (staging_addr == 0 || staging_size == 0)
        return fwenv_fail(b, TINYCSEC_FWENV_E_STAGING, 1,
                          staging_size);
    if (fwenv_armed && fwenv_armed != b)
        return fwenv_fail(b, TINYCSEC_FWENV_E_STATE, 0, 1);
    b->staging_addr = staging_addr;
    b->staging_size = staging_size;
    b->image_size = 0;
    b->received = 0;
    b->from_staging = 1;
    b->chan_armed = 1;
    fwenv_armed = b;
    tinycsec_vendor_interceptor_set(fwenv_chan_handler, b);
    /* COMMIT completes the entry chan_run is waiting in. */
    tinycsec_sync_completion_fid_set(TINYCSEC_FWENV_CHAN_COMMIT);
    return 0;
}

int tinycsec_fwenv_chan_run(struct tinycsec_fwenv_build *b,
                            uint64_t agent_entry, uint64_t agent_sp,
                            uint64_t agent_arg)
{
    struct tinycvirt_a64_smc_frame f;
    int rc;
    int i;

    if (!b)
        return TINYCSEC_E_INVAL;
    if (!b->chan_armed)
        return fwenv_fail(b, TINYCSEC_FWENV_E_STATE, 1, 0);
    if (agent_entry == 0 || agent_sp == 0)
        return fwenv_fail(b, TINYCSEC_FWENV_E_SOURCE, 1, 0);
    for (i = 0; i < 31; i++)
        f.x[i] = 0;
    f.x[0] = agent_arg;
    f.sp = agent_sp;
    f.elr = agent_entry;
    f.spsr = 0x3C5; /* EL1h, interrupts masked */
    f.esr = 0;
    f.world = TINYCVIRT_A64_WORLD_NONSECURE;
    rc = tinycsec_sync_run(b->sync, &f, b->handoff);
    if (rc != 0)
        return fwenv_fail(b, rc, 0, 0);
    /* The entry's results are the completing call's words:
     * x[0] is the transfer's verdict. */
    rc = (int)(int64_t)b->sync->result[0];
    if (rc != 0)
        return rc; /* the handler already recorded the pair */
    b->stage = TINYCSEC_FWENV_SOURCED;
    return 0;
}

void tinycsec_fwenv_chan_disarm(struct tinycsec_fwenv_build *b)
{
    if (!b || fwenv_armed != b)
        return;
    tinycsec_vendor_interceptor_set(0, 0);
    tinycsec_sync_completion_fid_set(0);
    fwenv_armed = 0;
    b->chan_armed = 0;
}

int tinycsec_fwenv_load(struct tinycsec_fwenv_build *b)
{
    const void *blob;
    int rc;

    if (!b)
        return TINYCSEC_E_INVAL;
    if (b->stage < TINYCSEC_FWENV_SOURCED)
        return fwenv_fail(b, TINYCSEC_FWENV_E_STATE,
                          TINYCSEC_FWENV_SOURCED,
                          (uint64_t)b->stage);
    blob = b->from_staging ? (const void *)b->staging_addr
                           : b->image;
    rc = tinycsec_optee_load(blob);
    if (rc != 0)
        return fwenv_fail(b, rc, 0, 0);
    b->stage = TINYCSEC_FWENV_LOADED;
    return 0;
}

int tinycsec_fwenv_start(struct tinycsec_fwenv_build *b)
{
    struct tinycsec_start_options so;
    uint64_t init_sp = b ? b->init_sp : 0;
    int rc;

    if (!b)
        return TINYCSEC_E_INVAL;
    if (b->stage < TINYCSEC_FWENV_LOADED)
        return fwenv_fail(b, TINYCSEC_FWENV_E_STATE,
                          TINYCSEC_FWENV_LOADED, (uint64_t)b->stage);
    if (init_sp == 0) {
        uint64_t base = 0;

        tinycsec_secure_window_get(&base, 0);
        if (base == 0)
            return fwenv_fail(b, TINYCSEC_FWENV_E_STATE, 1, 0);
        init_sp = base + 0x100000ull; /* top of the window's
                                       * first megabyte       */
    }
    so.arg0 = 0; /* parts contiguous, as the loader leaves them */
    so.arg2 = b->dtb;
    so.init_sp = init_sp;
    so.sync = b->sync;
    so.handoff = b->handoff;
    rc = tinycsec_component_start(&so);
    if (rc != 0)
        return fwenv_fail(b, rc, 0, 0);
    b->stage = TINYCSEC_FWENV_STARTED;
    return 0;
}

int tinycsec_fwenv_station_install(struct tinycsec_fwenv_build *b)
{
    int rc;

    if (!b)
        return TINYCSEC_E_INVAL;
    if (b->stage < TINYCSEC_FWENV_STARTED)
        return fwenv_fail(b, TINYCSEC_FWENV_E_STATE,
                          TINYCSEC_FWENV_STARTED,
                          (uint64_t)b->stage);
    rc = tinycsecfw_install();
    if (rc != 0)
        return fwenv_fail(b, rc, 0, 0);
    b->stage = TINYCSEC_FWENV_READY;
    return 0;
}

void tinycsec_fwenv_info_get(const struct tinycsec_fwenv_build *b,
                             struct tinycsec_fwenv_info *info)
{
    const struct tinycsec_component_info *comp;
    int i;

    if (!info)
        return;
    for (i = 0; i < (int)sizeof(*info); i++)
        ((uint8_t *)info)[i] = 0;
    if (!b)
        return;
    comp = tinycsec_component();
    info->stage = b->stage;
    info->component_ready = comp->ready;
    info->component_entry = comp->entry;
    info->component_vectors = comp->vectors;
    info->image_size = b->image_size;
    info->transferred = b->received;
    info->station_installed = tinycsecfw_state()->installed;
    info->fail_rc = b->fail_rc;
    info->fail_expected = b->fail_expected;
    info->fail_actual = b->fail_actual;
}

/* ----------------------------------------------------------------
 * Convenience: one call
 * ---------------------------------------------------------------- */

int tinycsec_fwenv_build(const struct tinycsec_fwenv_options *opts,
                         struct tinycsec_fwenv_info *info)
{
    struct tinycsec_fwenv_build b;
    int set_window;
    int rc;

    tinycsec_fwenv_build_init(&b);
    if (!opts) {
        if (info)
            tinycsec_fwenv_info_get(&b, info);
        return TINYCSEC_E_INVAL;
    }
    /* The parameter discipline, checked before anything is
     * set up: an unknown flag bit, and a field set for a
     * source that was not selected, are refused by name -
     * never silently ignored.  A refusal here leaves the
     * stage at EMPTY. */
    if (opts->flags & ~TINYCSEC_FWENV_F_ALL) {
        rc = fwenv_fail(&b, TINYCSEC_E_INVAL, TINYCSEC_FWENV_F_ALL,
                        opts->flags);
        goto out;
    }
    if (opts->source == TINYCSEC_FWENV_SOURCE_MEMORY) {
        uint64_t stray = opts->staging_addr ? opts->staging_addr :
                         opts->staging_size ? opts->staging_size :
                         opts->agent_entry  ? opts->agent_entry  :
                         opts->agent_sp     ? opts->agent_sp     :
                                              opts->agent_arg;
        if (stray) {
            rc = fwenv_fail(&b, TINYCSEC_FWENV_E_FIELD, 0, stray);
            goto out;
        }
    } else if (opts->source == TINYCSEC_FWENV_SOURCE_CHANNEL) {
        if (opts->image || opts->image_size) {
            rc = fwenv_fail(&b, TINYCSEC_FWENV_E_FIELD, 0,
                            opts->image_size ? opts->image_size
                                             : (uint64_t)opts->image);
            goto out;
        }
    }
    b.dtb = opts->dtb;
    b.init_sp = opts->init_sp;
    set_window = (opts->window_base != 0 || opts->window_size != 0);
    if (set_window &&
        (opts->window_base == 0 || opts->window_size == 0)) {
        rc = fwenv_fail(&b, TINYCSEC_E_INVAL, 1, 0);
        goto out;
    }
    rc = fwenv_setup(&b, opts->window_base, opts->window_size,
                     set_window,
                     !(opts->flags & TINYCSEC_FWENV_F_KEEP_MONITOR),
                     opts->sync, opts->handoff);
    if (rc != 0)
        goto out;

    if (opts->source == TINYCSEC_FWENV_SOURCE_MEMORY) {
        if (!opts->image || opts->image_size == 0) {
            rc = fwenv_fail(&b, TINYCSEC_FWENV_E_SOURCE, 1,
                            opts->image ? opts->image_size : 0);
            goto out;
        }
        rc = tinycsec_fwenv_take_image(&b, opts->image,
                                       opts->image_size);
    } else if (opts->source == TINYCSEC_FWENV_SOURCE_CHANNEL) {
        rc = tinycsec_fwenv_chan_arm(&b, opts->staging_addr,
                                     opts->staging_size);
        if (rc == 0)
            rc = tinycsec_fwenv_chan_run(&b, opts->agent_entry,
                                         opts->agent_sp,
                                         opts->agent_arg);
        tinycsec_fwenv_chan_disarm(&b);
    } else {
        rc = fwenv_fail(&b, TINYCSEC_FWENV_E_SOURCE, 0,
                        (uint64_t)opts->source);
    }
    if (rc != 0)
        goto out;
    rc = tinycsec_fwenv_load(&b);
    if (rc != 0)
        goto out;
    rc = tinycsec_fwenv_start(&b);
    if (rc != 0)
        goto out;
    if (!(opts->flags & TINYCSEC_FWENV_F_NO_STATION)) {
        rc = tinycsec_fwenv_station_install(&b);
        if (rc != 0)
            goto out;
    }
out:
    if (info)
        tinycsec_fwenv_info_get(&b, info);
    return rc;
}
