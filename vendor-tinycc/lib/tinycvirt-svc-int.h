/* tinycvirt-svc-int.h - the internal contract between the
 * portable service-channel client (tinycvirt-svc.c) and the
 * per-architecture seat machine (tinycvirt-svc-peer-<arch>.c,
 * and on aarch64 tinycvirt-svc-peer1-aarch64.c).
 *
 * The machine owns this side's seat machinery: it claims
 * the seat the boot handoff describes, arms the channel's
 * interrupts, watches the peer's liveness and drives this
 * side for a slice when the client pumps.  The service
 * Linux itself is started by the entry stub, beside this
 * program, and its life is its own.  The client owns the
 * channel protocol, the framework state machine and the
 * surfaces of tinycvirt-svc.h.  Neither side reaches into
 * the other's half: the machine knows nothing about
 * intents, the client knows nothing about interrupts.

 */
#ifndef TINYCVIRT_SVC_INT_H
#define TINYCVIRT_SVC_INT_H

#include "tinycvirt-svc.h"

/* Validate the image header, claim the seat the boot
 * handoff describes and arm this side's channel machinery;
 * the client's handshake then opens the session with the
 * already-running service.  Returns 0 or a
 * TINYCVIRT_SVC_E_* / TINYCVIRT_E_* code. */
int  tinycvirt_svc_machine_start(const void *image,
                                 unsigned long image_size);

/* Stand this side's seat machinery down.  The service
 * Linux itself is not stopped: its life is its own. */
void tinycvirt_svc_machine_stop(void);

/* 1 while the service on the other side of the seat is
 * alive (its heartbeat is current). */
int  tinycvirt_svc_machine_alive(void);

/* Drive this side's machinery for one slice (at most
 * budget_exits events).  Returns 0 when the service is
 * still alive afterwards, -1 when the service is gone. */
int  tinycvirt_svc_machine_pump(unsigned long budget_exits);

/* Ring the channel doorbell toward the service: pend the
 * doorbell interrupt at the peer's CPUs. */

void tinycvirt_svc_machine_doorbell(void);

/* The shared channel window (TINYCSVC_WINDOW_SIZE bytes),
 * mapped in the flat program's own memory. */
volatile uint8_t *tinycvirt_svc_machine_window(void);

/* Counters the machine keeps (doorbell and resource
 * interrupts taken from the service, doorbell interrupts
 * rung toward it). */
void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells);

/* ---------------------------------------------------------- */
/* The client's half, for the framework's other faces          */
/* ---------------------------------------------------------- */

/* One serialized intent round trip under the client's
 * readiness gate, for framework units that ride the channel
 * beside the file and socket surfaces (tinycvirt-sevsvc.c).
 * Returns 0 with *cmp filled, -ENOTCONN when the service is
 * not READY, -ECONNRESET when the session was lost under the
 * request, or the completion's negative-errno status. */
int  tinycvirt_svc_call_raw(struct tinycsvc_desc *req,
                            struct tinycsvc_desc *cmp);

/* Move bytes between a local buffer and the shared window's
 * data area (offsets are data-area offsets). */
void tinycvirt_svc_data_write(uint32_t off, const uint8_t *src,
                              uint32_t n);
void tinycvirt_svc_data_read(uint8_t *dst, uint32_t off,
                             uint32_t n);


#endif /* TINYCVIRT_SVC_INT_H */
