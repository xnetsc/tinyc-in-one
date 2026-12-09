/* ccflow-client-sev.c - the SEV implementation of the
 * unified flow's measurement-context seam: the context is
 * the measurement field of the SNP attestation report,
 * fetched through the round-159 guest client
 * (sev-guest-client.[ch], pulled into cc-boot/ unchanged).
 *
 * The report response payload the client returns is the
 * firmware's report message: a 32-byte header (status,
 * report size, reserved) followed by the attestation
 * report itself, inside which the measurement (the launch
 * digest the host computed over the fixed boot item) sits
 * at offset 0x90.  The absolute offset used below is
 * therefore 32 + 0x90, and the length is the SNP
 * measurement's 48 bytes. */
#include <string.h>

#include "ccflow-client.h"
#include "sev-guest-client.h"

/* SNP attestation report: measurement field offset within
 * the report body, and its size (AMD SNP firmware ABI). */
#define SNP_REPORT_MEASUREMENT_OFF 0x90u
#define SNP_REPORT_MEASUREMENT_LEN 48u
/* the report response payload's header before the report
 * body (firmware ABI: status + size + reserved). */
#define SNP_RESP_HDR_LEN 32u

int tinyc_ccflow_measurement(uint8_t out[64], uint32_t *len)
{
    static const uint8_t zero_user_data[64] = { 0 };
    uint8_t report[4000];
    uint32_t report_len = 0, fw = 0;
    int rc;

    if (!out || !len)
        return TINYC_CCFLOW_E_INVAL;
    rc = tinyc_sev_get_report(zero_user_data, 0, report,
                              sizeof report, &report_len, &fw);
    if (rc == TINYC_SEV_E_NODEV)
        return TINYC_CCFLOW_E_NODEV;
    if (rc == TINYC_SEV_E_FW)
        return TINYC_CCFLOW_E_FW;
    if (rc != TINYC_SEV_OK)
        return TINYC_CCFLOW_E_IO;
    if (report_len < SNP_RESP_HDR_LEN + SNP_REPORT_MEASUREMENT_OFF +
                     SNP_REPORT_MEASUREMENT_LEN)
        return TINYC_CCFLOW_E_IO;
    memcpy(out, report + SNP_RESP_HDR_LEN + SNP_REPORT_MEASUREMENT_OFF,
           SNP_REPORT_MEASUREMENT_LEN);
    *len = SNP_REPORT_MEASUREMENT_LEN;
    return TINYC_CCFLOW_OK;
}
