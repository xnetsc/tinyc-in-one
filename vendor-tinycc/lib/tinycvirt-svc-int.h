/* tinycvirt-svc-int.h - the internal contract between the
 * portable service-channel client (tinycvirt-svc.c) and the
 * per-architecture service machine (tinycvirt-svc-<arch>.c).
 *
 * The machine owns the service VM: it builds it, loads the
 * image, assigns the devices, services its exits with the
 * framework's internal handler and runs it in slices when
 * the client pumps.  The client owns the channel protocol,
 * the framework state machine and the surfaces of
 * tinycvirt-svc.h.  Neither side reaches into the other's
 * half: the machine knows nothing about intents, the client
 * knows nothing about exits.

 */
#ifndef TINYCVIRT_SVC_INT_H
#define TINYCVIRT_SVC_INT_H

#include "tinycvirt-svc.h"

/* Build the service VM around the image (a combined image
 * whose header the client has already validated) and leave
 * it reset at the kernel entry, not yet run.  Returns 0 or a

 * TINYCVIRT_SVC_E_* / TINYCVIRT_E_* code. */
int  tinycvirt_svc_machine_start(const void *image,
                                 unsigned long image_size);

/* Stop the service VM and release its devices. */
void tinycvirt_svc_machine_stop(void);

/* 1 while the guest is alive (has not powered off or reset
 * itself out from under the framework). */
int  tinycvirt_svc_machine_alive(void);

/* Run the guest for at most budget_exits exits, then pause
 * it again.  Returns 0 when the guest is still alive
 * afterwards (it paused on the budget, on a doorbell trap,
 * or on an idle window), -1 when the guest terminated. */
int  tinycvirt_svc_machine_pump(unsigned long budget_exits);

/* Ask the machine to present the channel doorbell interrupt
 * to the guest (immediately when the guest can take it, at
 * the next exit boundary otherwise). */

void tinycvirt_svc_machine_doorbell(void);

/* The shared channel window (TINYCSVC_WINDOW_SIZE bytes),
 * mapped in the flat program's own memory. */
volatile uint8_t *tinycvirt_svc_machine_window(void);

/* Counters the machine keeps (exits serviced by the
 * internal handler, doorbell interrupts injected). */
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
