/* ccflow-client-tdx.c - the TDX implementation of the
 * unified flow's measurement-context seam: the context is
 * the MRTD field of the TD report, fetched through
 * /dev/tdx_guest (the kernel's TDX_CMD_GET_REPORT0 ioctl;
 * the shapes below reproduce <linux/tdx-guest.h> field for
 * field, the way the SEV client reproduces its uapi).
 *
 * TD report layout (Intel TDX module ABI, 1024 bytes):
 * REPORTMACSTRUCT (256 bytes: type/subtype/version,
 * cpu_svn, two SHA-384 hashes, reportdata, reserved, mac),
 * then TEE_TCB_INFO (224 bytes), then TDINFO, whose third
 * field - after attributes (8) and xfam (8) - is MRTD
 * (48 bytes).  The MRTD offset is therefore
 * 256 + 224 + 16 = 496. */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "ccflow-client.h"

struct tdx_report_req {
    uint8_t reportdata[64];
    uint8_t tdreport[1024];
};

/* _IOWR('T', 0x1, struct tdx_report_req):
 * dir=3 << 30 | size=1088 << 16 | 'T' << 8 | 0x1. */
#define TDX_CMD_GET_REPORT0 \
    ((3u << 30) | ((unsigned)sizeof(struct tdx_report_req) << 16) | \
     ((unsigned)'T' << 8) | 0x1u)

#define TDREPORT_MRTD_OFF 496u
#define TDREPORT_MRTD_LEN 48u

int tinyc_ccflow_measurement(uint8_t out[64], uint32_t *len)
{
    struct tdx_report_req req;
    int fd, rc;

    if (!out || !len)
        return TINYC_CCFLOW_E_INVAL;
    fd = open("/dev/tdx_guest", O_RDWR);
    if (fd < 0)
        return errno == ENODEV || errno == ENOENT
                   ? TINYC_CCFLOW_E_NODEV
                   : TINYC_CCFLOW_E_IO;
    memset(&req, 0, sizeof req);
    rc = ioctl(fd, TDX_CMD_GET_REPORT0, &req);
    close(fd);
    if (rc < 0)
        return TINYC_CCFLOW_E_IO;
    memcpy(out, req.tdreport + TDREPORT_MRTD_OFF, TDREPORT_MRTD_LEN);
    *len = TDREPORT_MRTD_LEN;
    return TINYC_CCFLOW_OK;
}
