/* ccflow-client.h - the agent-side measurement-context
 * client of the unified confidential-computing flow
 * (tinycplat-ccflow.h).
 *
 * One function, the same on every VM-shaped technology:
 * hand the agent the measurement context of the guest it is
 * running in - the launch measurement the manager computed
 * over the fixed boot item - as bytes.  What the agent does
 * with the context (bind a derived key to it, present it to
 * a key broker, log it) is the agent's business; this
 * client's whole contract is that the bytes are the
 * technology's real measurement, obtained through the
 * technology's own guest channel, and that failure is named
 * and never faked - there is no path on which bytes are
 * returned that the firmware/manager did not produce.
 *
 * The per-technology implementations are the flow's one
 * guest-side seam, and they are separate small files so the
 * agent links exactly one:
 *
 *   ccflow-client-sev.c   /dev/sev-guest attestation
 *                         report; the context is the
 *                         report's measurement field
 *                         (48 bytes).
 *   ccflow-client-dev.c   /dev/ccflow, served by the seam
 *                         module (CCA: ccflow-rsi, the RIM;
 *                         CoVE: ccflow-cove, the TVM's
 *                         attestation evidence); the read
 *                         returns the context bytes
 *                         (up to 64).
 *   ccflow-client-tdx.c   /dev/tdx_guest TD report; the
 *                         context is the report's MRTD
 *                         field (48 bytes).
 */
#ifndef CCFLOW_CLIENT_H
#define CCFLOW_CLIENT_H

#include <stdint.h>

#define TINYC_CCFLOW_OK       0
#define TINYC_CCFLOW_E_NODEV  (-1)  /* no guest channel here   */
#define TINYC_CCFLOW_E_INVAL  (-2)  /* bad arguments           */
#define TINYC_CCFLOW_E_IO     (-3)  /* the channel failed      */
#define TINYC_CCFLOW_E_FW     (-4)  /* firmware/manager refused */

/* Fetch the measurement context.  On TINYC_CCFLOW_OK, out
 * holds *len bytes (the technology's measurement size, at
 * most 64).  On failure nothing is written that could be
 * mistaken for a measurement. */
int tinyc_ccflow_measurement(uint8_t out[64], uint32_t *len);

#endif /* CCFLOW_CLIENT_H */
