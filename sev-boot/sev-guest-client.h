/* sev-guest-client.h - the guest-side client for the SNP
 * guest device, shaped for the agent that runs after the
 * measured boot chain hands over to it.
 *
 * The agent asks the firmware for a derived key (SNP
 * GET_DERIVED_KEY) through /dev/sev-guest: the request names
 * a root key - VCEK (bound to this chip) or VMRK (bound to a
 * caller-injected root key) - and the guest fields the
 * derivation binds, the measurement among them when the
 * caller asks for it.  The agent then uses the key itself,
 * for example as the passphrase source for its data volume.
 * Nothing here manages volumes or stores keys: the library
 * and the boot chain provide the derivation channel, the
 * agent decides what to open with it.
 *
 * The ioctl shapes mirror the kernel's <linux/sev-guest.h>
 * exactly (structure layouts and ioctl numbers), so this
 * header stands alone in a static agent binary.
 *
 * Failure is named, never faked: when the device is absent
 * (not an SNP guest), the open fails and the caller gets
 * TINYC_SEV_E_NODEV; when the firmware refuses, the caller
 * gets TINYC_SEV_E_FW with the firmware status preserved.
 * There is no path on which a key is returned that the
 * firmware did not derive.
 */
#ifndef SEV_GUEST_CLIENT_H
#define SEV_GUEST_CLIENT_H

#include <stdint.h>

#define TINYC_SEV_OK        0
#define TINYC_SEV_E_NODEV   (-1)  /* no SNP guest device       */
#define TINYC_SEV_E_INVAL   (-2)  /* bad request               */
#define TINYC_SEV_E_IO      (-3)  /* ioctl transport failed    */
#define TINYC_SEV_E_FW      (-4)  /* firmware refused; see fw_error */

/* Root key selection (matches the firmware's numbering). */
#define TINYC_SEV_ROOT_VCEK 0
#define TINYC_SEV_ROOT_VMRK 1

/* guest_field_select bits: which guest fields the derived
 * key binds. */
#define TINYC_SEV_FIELD_GUEST_POLICY (1ull << 0)
#define TINYC_SEV_FIELD_IMAGE_ID     (1ull << 1)
#define TINYC_SEV_FIELD_FAMILY_ID    (1ull << 2)
#define TINYC_SEV_FIELD_MEASUREMENT  (1ull << 3)
#define TINYC_SEV_FIELD_GUEST_SVN    (1ull << 4)
#define TINYC_SEV_FIELD_TCB_VERSION  (1ull << 5)

struct tinyc_sev_key_request {
    uint32_t root_key_select;   /* TINYC_SEV_ROOT_*            */
    uint64_t guest_field_select; /* TINYC_SEV_FIELD_*          */
    uint32_t guest_svn;         /* used when FIELD_GUEST_SVN   */
    uint64_t tcb_version;       /* used when FIELD_TCB_VERSION */
    uint32_t vmpl;              /* VMPL to derive at, 0 = VMPL0 */
};

/* Derive a key.  On TINYC_SEV_OK, key_out holds the 32-byte
 * derived key.  On TINYC_SEV_E_FW, *fw_error (when non-NULL)
 * holds the firmware status from the ioctl result word. */
int tinyc_sev_derive_key(const struct tinyc_sev_key_request *req,
                         uint8_t key_out[32], uint32_t *fw_error);

/* Fetch the attestation report through the same device:
 * user_data (64 bytes) is bound into the report; the raw
 * report (the firmware's response payload) lands in
 * report_out, its length in *report_len.  Verification of
 * the report against the VCEK chain is the caller's side of
 * the protocol and is not done here. */
int tinyc_sev_get_report(const uint8_t user_data[64], uint32_t vmpl,
                         uint8_t *report_out, uint32_t report_cap,
                         uint32_t *report_len, uint32_t *fw_error);

#endif /* SEV_GUEST_CLIENT_H */
