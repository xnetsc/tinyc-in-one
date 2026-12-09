/*
 * tinycsecfw.h - the secure-world callback framework: the
 * platform library's own secure-side offering, a component that
 * owns no secure payload of its own.  It sits in the monitor's
 * interception station (tinycsec.h) in front of the resident
 * component - OP-TEE is the reference one - or stands alone
 * with no component behind it.  Every event bound for the
 * secure side is decoded to the station's event structure
 * (struct tinycsec_smc_event, shared with the layer below, not
 * a private copy) and offered to the handler registered for
 * its function-id range; the handler decides per event:
 *
 *   - forward it to the resident component unchanged,
 *   - edit the event structure (arguments, or the function id
 *     itself) and then forward it,
 *   - answer it in place - the component never sees the call.
 *
 * Forwarding is a callable function (tinycsecfw_forward), not
 * only a return code: a handler that forwards runs again in
 * the response phase after the component answers, with the
 * results in the same event structure, and may edit them
 * before delivery - the handler wraps the component, it does
 * not filter it once.  A backend that yields and returns
 * several times re-enters the handler at every transit.
 *
 * An event class with no registered handler gets the standard
 * unknown return (SMC_UNK) - it never hangs, and it never
 * reaches the component by accident.  Forwarding with no
 * component resident fails with TINYCSEC_E_NOCOMP (and the
 * RMI class, which has no backend in this monitor, with
 * TINYCSEC_E_NO_RMM); a handler that forwards anyway sees the
 * call answered SMC_UNK, not a hang.
 *
 * The CCA management range is an event class of the same
 * shape: RMI calls are offered through the monitor's RMI
 * station (tinycsec_rmi_interceptor_set) to the same registry.
 * There is no RMM behind them in this monitor, so in the
 * monitor composition the class demonstrates interception and
 * the no-backend path; it does not claim a running realm.
 *
 * The framework also has a host-side composition, for a caller
 * that issues RMI calls itself (a hypervisor under an EL3
 * firmware that owns the RMM): the caller sets the RMI class's
 * backend to its own SMC issuance (tinycsecfw_rmi_backend_set)
 * and offers its calls on its own call path through
 * tinycsecfw_client_dispatch().  The registry, the class
 * decoder, the counters and the three-way decision are the
 * same objects in both compositions; only the station and the
 * backend differ.  With no backend set, forwarding an RMI
 * event fails TINYCSEC_E_NO_RMM - the monitor composition's
 * behaviour, unchanged.
 *
 * Layering follows the platform library rule.  Layer 1 is the
 * registry and the primitives: range registration, the class
 * decoder, the forwarding call, the shared state object.  The
 * convenience layer (install, per-fid and per-owner
 * registrars, the ready-made passthrough handler) is built
 * only from those, shares the same registry and counters, and
 * holds no state of its own.  The two layers interleave: a
 * registration made through either is visible to both, and a
 * handler may be registered or removed at any time, including
 * between two calls of the same class.
 */
#ifndef TINYCSECFW_H
#define TINYCSECFW_H

#include <stdint.h>

#include "tinycsec.h"

/* The framework wraps tinycsec's monitor station, so it is
 * aarch64 only with it and stands empty on the other cpu-only
 * targets, exactly as tinycsec.h does. */
#if defined(TINYCPLAT_ARCH_AARCH64)


/* A framework handler is the station's interceptor shape: the
 * same event structure, the same decision enum.  In the
 * request phase the frame holds the incoming call; return
 * TINYCSEC_ANSWER with the results edited into frame->x[0..3]
 * to answer in place, or TINYCSEC_FORWARD to route the call
 * on (yourself, through tinycsecfw_forward, or by the default
 * route when you return without forwarding).  In the response
 * phase (forwarded calls only) the frame's x[0..3] hold the
 * component's results, editable before delivery. */
typedef tinycsec_interceptor_fn tinycsecfw_handler_fn;

/* Event classes, decoded from the function id alone.  The
 * component classes follow the monitor's own slot rule
 * (tinycsec's forward path): a component-bound call with the
 * fast bit set enters the component's fast slot, the rest its
 * yield slot. */
enum tinycsecfw_class {
    TINYCSECFW_CLASS_OTHER = 0,     /* monitor's own, or foreign */
    TINYCSECFW_CLASS_COMPONENT_FAST,/* Trusted OS/API, fast slot */
    TINYCSECFW_CLASS_COMPONENT_YIELD,/* Trusted OS/API, yield slot */
    TINYCSECFW_CLASS_RMI            /* CCA management range      */
};

/* Pure: which class a function id belongs to. */
int tinycsecfw_class_of(uint32_t fid);

/* The framework's live state: the registry's size and the
 * event counters.  This is the object the dispatcher itself
 * updates - there is no second copy - so a reader (a test, a
 * debugger, the normal world of the same image) sees exactly
 * what the framework saw.  "forwarded" counts calls routed to
 * the component (explicitly or by the default route);
 * "answered" counts calls a registered handler answered in
 * place; "unknown" counts offered calls no handler claimed. */
struct tinycsecfw_state {
    uint64_t offered;    /* events offered to the framework     */
    uint64_t dispatched; /* events a registered handler took    */
    uint64_t forwarded;  /* events routed to the component      */
    uint64_t answered;   /* events a handler answered in place  */
    uint64_t unknown;    /* events answered with the standard
                          * unknown return (no handler claimed) */
    uint64_t responses;  /* response-phase deliveries           */
    int      handlers;   /* live registrations                  */
    int      installed;  /* the framework holds the stations    */
};

const struct tinycsecfw_state *tinycsecfw_state(void);

/* =================================================================
 * Layer 1: the registry and the primitives
 * ================================================================= */

/* Register a handler for every function id in [fid_lo, fid_hi]
 * (inclusive).  Lookup is first-match in registration order.
 * Returns a handle >= 0 for tinycsecfw_unregister(), or
 * TINYCSEC_E_INVAL when the table is full or the range is
 * empty. */
int tinycsecfw_register(uint32_t fid_lo, uint32_t fid_hi,
                        tinycsecfw_handler_fn fn, void *ctx);

/* Remove a registration by handle.  Removing one that an
 * in-flight call is using does not disturb that call; its
 * response phase simply finds no handler and passes through. */
void tinycsecfw_unregister(int handle);

/* Forwarding as a callable function, for handlers: route this
 * event to its class's backend now.  For component classes
 * this is the monitor's tinycsec_event_forward(), with one
 * framework courtesy: the event's recorded function id is
 * first re-read from the frame, so a handler that edited
 * frame->x[0] forwards the call it edited, to the slot the
 * edited id selects.  For the RMI class the backend is the
 * function set with tinycsecfw_rmi_backend_set() - in the
 * monitor composition none is set and forwarding returns
 * TINYCSEC_E_NO_RMM with nothing routed.  Returns 0 on a
 * routed call, TINYCSEC_E_NOCOMP with no component resident. */
int tinycsecfw_forward(struct tinycsec_smc_event *ev);

/* The RMI class's backend: the function tinycsecfw_forward()
 * routes an RMI-class event to.  A backend performs the call
 * the event's frame describes, synchronously, leaves the
 * results in ev->frame->x[], and returns 0; a nonzero return
 * leaves the call unrouted and is propagated to the caller of
 * tinycsecfw_forward().  The monitor composition sets none.
 * A host-side composition sets its SMC issuance.  Setting a
 * backend does not change the component classes' routing. */
typedef int (*tinycsecfw_rmi_backend_fn)(
    struct tinycsec_smc_event *ev, void *ctx);
void tinycsecfw_rmi_backend_set(tinycsecfw_rmi_backend_fn fn,
                                void *ctx);

/* The dispatcher, for the host-side composition: offer one
 * call, held in a caller-owned frame, to the registry.  This
 * runs the same dispatch as the monitor's stations: a
 * registered handler answers in place, or forwards (itself
 * through tinycsecfw_forward(), or by returning
 * TINYCSEC_FORWARD and taking the default route - the class's
 * backend, exactly as the monitor station routes to the
 * component); a call no handler claims is answered with the
 * standard unknown return, as at the stations.  A call that
 * was forwarded is delivered to its handler again in the
 * response phase, with the results in the frame, before this
 * returns.  Returns 0 when the call completed (answered in
 * place or routed), TINYCSEC_E_NO_RMM when an RMI-class call
 * took the default route and had no backend to go to. */
int tinycsecfw_client_dispatch(struct tinycsec_smc_event *ev);

/* =================================================================
 * Convenience layer: built only from the layer above
 * ================================================================= */

/* Take the stations: register the framework's dispatcher as
 * the monitor's component interceptor and as its RMI
 * interceptor.  Idempotent. */
int tinycsecfw_install(void);

/* The host-side composition's one call: set the RMI class's
 * backend (built from the layer-1 setter) and mark the
 * framework installed.  The caller then offers its RMI calls
 * through tinycsecfw_client_dispatch(). */
int tinycsecfw_client_install(tinycsecfw_rmi_backend_fn fn,
                              void *ctx);

/* Release both stations (registrations and counters stay). */
void tinycsecfw_uninstall(void);

/* One function id, exactly. */
int tinycsecfw_register_fid(uint32_t fid, tinycsecfw_handler_fn fn,
                            void *ctx);

/* A whole SMCCC owner range (all four 64-bit/fast
 * combinations of the owner field).  Costs up to four table
 * entries; returns the first handle, or TINYCSEC_E_INVAL. */
int tinycsecfw_register_owner(unsigned owner,
                              tinycsecfw_handler_fn fn, void *ctx);

/* The ready-made handler for classes the caller does not care
 * about: forwards every request unchanged (answering SMC_UNK
 * itself when there is no backend), and passes every response
 * through untouched.  Register it for a range to get plain
 * pass-through with the framework's counters as the witness. */
enum tinycsec_decision tinycsecfw_passthrough(
    struct tinycsec_smc_event *ev, void *ctx);

#endif /* TINYCPLAT_ARCH_AARCH64 */


#endif /* TINYCSECFW_H */
