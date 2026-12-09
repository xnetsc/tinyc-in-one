/*
 * tinycsecfw-aarch64.c - the secure-world callback framework
 * (tinycsecfw.h): a registry of per-range handlers plugged
 * into the monitor's two stations - the component station
 * (tinycsec_interceptor_set) and the RMI station
 * (tinycsec_rmi_interceptor_set).  The framework owns no
 * payload and no private state: its registry and counters are
 * the one state object tinycsecfw_state() publishes, and every
 * event it moves is the station's own struct
 * tinycsec_smc_event.
 *
 * The dispatcher is the only function the monitor calls.  In
 * the request phase it looks the function id up in the
 * registry: no entry, and the call gets the standard unknown
 * return without reaching any backend; an entry, and the
 * handler decides - answer in place, or forward (itself
 * through tinycsecfw_forward, or by returning TINYCSEC_FORWARD
 * and letting the station's default route do it).  In the
 * response phase the dispatcher looks the in-flight function
 * id up again and delivers the component's results to the
 * same handler before the caller resumes.
 *
 * The same dispatcher also serves the host-side composition
 * (tinycsecfw_client_dispatch): a caller that issues RMI
 * calls itself offers them on its own call path, and the
 * RMI class's backend - its SMC issuance, set with
 * tinycsecfw_rmi_backend_set - is what forwarding routes to.
 * In the monitor composition no backend is set, and RMI
 * forwarding keeps reporting TINYCSEC_E_NO_RMM.
 */
#include "tinycsecfw.h"

#define FW_SMC_UNK ((uint64_t)0xFFFFFFFFu)
#define FW_MAX_HANDLERS 16

struct fw_entry {
    uint32_t fid_lo;
    uint32_t fid_hi;
    tinycsecfw_handler_fn fn;
    void *ctx;
    int used;
};

static struct {
    struct fw_entry entries[FW_MAX_HANDLERS];
    struct tinycsecfw_state st;
    tinycsecfw_rmi_backend_fn rmi_backend;
    void *rmi_backend_ctx;
} FW;

int tinycsecfw_class_of(uint32_t fid)
{
    unsigned owner = tinycvirt_a64_smc_fid_owner(fid);
    unsigned number = tinycvirt_a64_smc_fid_number(fid);

    if (owner == 50 || owner == 63)
        return (fid & 0x80000000u) ? TINYCSECFW_CLASS_COMPONENT_FAST
                                   : TINYCSECFW_CLASS_COMPONENT_YIELD;
    if (owner == 4 && tinycvirt_a64_smc_fid_is_64(fid) &&
        number >= 0x150 && number < 0x210)
        return TINYCSECFW_CLASS_RMI;
    return TINYCSECFW_CLASS_OTHER;
}

const struct tinycsecfw_state *tinycsecfw_state(void)
{
    return &FW.st;
}

int tinycsecfw_register(uint32_t fid_lo, uint32_t fid_hi,
                        tinycsecfw_handler_fn fn, void *ctx)
{
    int i;

    if (!fn || fid_hi < fid_lo)
        return TINYCSEC_E_INVAL;
    for (i = 0; i < FW_MAX_HANDLERS; i++) {
        if (!FW.entries[i].used) {
            FW.entries[i].fid_lo = fid_lo;
            FW.entries[i].fid_hi = fid_hi;
            FW.entries[i].fn = fn;
            FW.entries[i].ctx = ctx;
            FW.entries[i].used = 1;
            FW.st.handlers++;
            return i;
        }
    }
    return TINYCSEC_E_INVAL;
}

void tinycsecfw_unregister(int handle)
{
    if (handle < 0 || handle >= FW_MAX_HANDLERS)
        return;
    if (FW.entries[handle].used) {
        FW.entries[handle].used = 0;
        FW.entries[handle].fn = 0;
        FW.st.handlers--;
    }
}

static struct fw_entry *fw_lookup(uint32_t fid)
{
    int i;

    for (i = 0; i < FW_MAX_HANDLERS; i++) {
        if (FW.entries[i].used && fid >= FW.entries[i].fid_lo &&
            fid <= FW.entries[i].fid_hi)
            return &FW.entries[i];
    }
    return 0;
}

void tinycsecfw_rmi_backend_set(tinycsecfw_rmi_backend_fn fn,
                                void *ctx)
{
    FW.rmi_backend = fn;
    FW.rmi_backend_ctx = ctx;
}

int tinycsecfw_forward(struct tinycsec_smc_event *ev)
{
    if (tinycsecfw_class_of(ev->fid) == TINYCSECFW_CLASS_RMI) {
        int rc;

        if (!FW.rmi_backend)
            return TINYCSEC_E_NO_RMM;
        /* Same courtesy as the component path: forward the
         * call the frame now describes, in case the handler
         * edited the function id. */
        ev->fid = (uint32_t)ev->frame->x[0];
        rc = FW.rmi_backend(ev, FW.rmi_backend_ctx);
        if (rc != 0)
            return rc;
        ev->forwarded = 1;
        return 0;
    }
    /* The frame is the truth the component will read: if the
     * handler edited the function id in frame->x[0], forward
     * the edited call, not the one that was decoded. */
    ev->fid = (uint32_t)ev->frame->x[0];
    return tinycsec_event_forward(ev);
}

/* The one function the monitor's stations call. */
static enum tinycsec_decision fw_dispatch(
    struct tinycsec_smc_event *ev, void *ctx)
{
    struct fw_entry *e;
    enum tinycsec_decision d;

    (void)ctx;
    if (ev->phase == TINYCSEC_PHASE_RESPONSE) {
        FW.st.responses++;
        e = fw_lookup(ev->fid);
        if (!e)
            return TINYCSEC_FORWARD; /* pass through untouched */
        return e->fn(ev, e->ctx);
    }

    FW.st.offered++;
    e = fw_lookup(ev->fid);
    if (!e) {
        /* No handler claimed this class: the standard unknown
         * return, delivered in place.  The component never
         * sees the call, and the caller never hangs. */
        FW.st.unknown++;
        ev->frame->x[0] = FW_SMC_UNK;
        return TINYCSEC_ANSWER;
    }
    FW.st.dispatched++;
    d = e->fn(ev, e->ctx);
    if (d == TINYCSEC_ANSWER)
        FW.st.answered++;
    else
        FW.st.forwarded++;
    return d;
}

/* The host-side station: the caller offers its own call.
 * Mirrors the monitor stations' reading of the dispatcher's
 * decision - ANSWER completes in place; FORWARD with the
 * event already routed (the handler forwarded it itself)
 * completes as routed; FORWARD unrouted takes the default
 * route here, and a route with no backend answers the
 * standard unknown return, as the stations do.  A routed call
 * is then delivered to its handler in the response phase. */
int tinycsecfw_client_dispatch(struct tinycsec_smc_event *ev)
{
    enum tinycsec_decision d;

    ev->phase = TINYCSEC_PHASE_REQUEST;
    ev->forwarded = 0;
    d = fw_dispatch(ev, 0);
    if (d == TINYCSEC_ANSWER)
        return 0;
    if (!ev->forwarded &&
        tinycsecfw_forward(ev) != 0) {
        ev->frame->x[0] = FW_SMC_UNK;
        return TINYCSEC_E_NO_RMM;
    }
    ev->phase = TINYCSEC_PHASE_RESPONSE;
    (void)fw_dispatch(ev, 0);
    return 0;
}

/* =================================================================
 * Convenience layer
 * ================================================================= */

int tinycsecfw_install(void)
{
    tinycsec_interceptor_set(fw_dispatch, 0);
    tinycsec_rmi_interceptor_set(fw_dispatch, 0);
    FW.st.installed = 1;
    return 0;
}

void tinycsecfw_uninstall(void)
{
    tinycsec_interceptor_set(0, 0);
    tinycsec_rmi_interceptor_set(0, 0);
    FW.st.installed = 0;
}

int tinycsecfw_client_install(tinycsecfw_rmi_backend_fn fn,
                              void *ctx)
{
    tinycsecfw_rmi_backend_set(fn, ctx);
    FW.st.installed = 1;
    return 0;
}

int tinycsecfw_register_fid(uint32_t fid, tinycsecfw_handler_fn fn,
                            void *ctx)
{
    return tinycsecfw_register(fid, fid, fn, ctx);
}

int tinycsecfw_register_owner(unsigned owner,
                              tinycsecfw_handler_fn fn, void *ctx)
{
    /* The owner field is bits [29:24]; an owner's ids span the
     * four combinations of the 64-bit and fast bits above it. */
    uint32_t base = (uint32_t)(owner & 0x3Fu) << 24;
    int first = -1;
    int i;

    for (i = 0; i < 4; i++) {
        uint32_t lo = base | ((uint32_t)i << 30);
        int h = tinycsecfw_register(lo, lo | 0x3FFFFFFFu, fn, ctx);

        if (h < 0)
            return TINYCSEC_E_INVAL;
        if (first < 0)
            first = h;
    }
    return first;
}

enum tinycsec_decision tinycsecfw_passthrough(
    struct tinycsec_smc_event *ev, void *ctx)
{
    (void)ctx;
    if (ev->phase == TINYCSEC_PHASE_RESPONSE)
        return TINYCSEC_FORWARD;
    if (tinycsecfw_forward(ev) != 0) {
        /* No backend: answer the standard unknown return
         * rather than letting the caller wait on a route that
         * does not exist. */
        ev->frame->x[0] = FW_SMC_UNK;
        return TINYCSEC_ANSWER;
    }
    return TINYCSEC_FORWARD;
}
