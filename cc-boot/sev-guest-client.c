/* sev-guest-client.c - see sev-guest-client.h.  The kernel
 * structures below reproduce <linux/sev-guest.h> field for
 * field; the ioctl numbers are computed the way _IOWR does
 * so this file needs no kernel headers. */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "sev-guest-client.h"

/* --- kernel uapi shapes (linux/sev-guest.h) ---------------- */
struct snp_report_req {
    uint8_t user_data[64];
    uint32_t vmpl;
    uint8_t rsvd[28];
};
struct snp_report_resp {
    uint8_t data[4000];
};
struct snp_derived_key_req {
    uint32_t root_key_select;
    uint32_t rsvd;
    uint64_t guest_field_select;
    uint32_t vmpl;
    uint32_t guest_svn;
    uint64_t tcb_version;
};
struct snp_derived_key_resp {
    uint8_t data[64];
};
struct snp_guest_request_ioctl {
    uint8_t msg_version;
    uint8_t reserved_hdr[7];
    uint64_t req_data;
    uint64_t resp_data;
    union {
        uint64_t exitinfo2;
        struct {
            uint32_t fw_error;
            uint32_t vmm_error;
        };
    };
};

/* _IOWR('S', n, struct snp_guest_request_ioctl):
 * dir=3 << 30 | size=32 << 16 | 'S' << 8 | n.
 * (SNP_GET_REPORT is the well-known 0xC0205300.) */
#define SNP_IOC(n) \
    ((3u << 30) | ((unsigned)sizeof(struct snp_guest_request_ioctl) << 16) | \
     ((unsigned)'S' << 8) | (unsigned)(n))
#define SNP_GET_REPORT      SNP_IOC(0x0)
#define SNP_GET_DERIVED_KEY SNP_IOC(0x1)

static int sev_open(void)
{
    return open("/dev/sev-guest", O_RDWR);
}

int tinyc_sev_derive_key(const struct tinyc_sev_key_request *req,
                         uint8_t key_out[32], uint32_t *fw_error)
{
    struct snp_derived_key_req kreq;
    struct snp_derived_key_resp kresp;
    struct snp_guest_request_ioctl rio;
    int fd, rc;

    if (!req || !key_out)
        return TINYC_SEV_E_INVAL;
    if (req->root_key_select != TINYC_SEV_ROOT_VCEK &&
        req->root_key_select != TINYC_SEV_ROOT_VMRK)
        return TINYC_SEV_E_INVAL;

    fd = sev_open();
    if (fd < 0)
        return errno == ENODEV || errno == ENOENT ? TINYC_SEV_E_NODEV
                                                  : TINYC_SEV_E_IO;
    memset(&kreq, 0, sizeof kreq);
    kreq.root_key_select = req->root_key_select;
    kreq.guest_field_select = req->guest_field_select;
    kreq.vmpl = req->vmpl;
    kreq.guest_svn = req->guest_svn;
    kreq.tcb_version = req->tcb_version;
    memset(&kresp, 0, sizeof kresp);
    memset(&rio, 0, sizeof rio);
    rio.msg_version = 1;
    rio.req_data = (uint64_t)(unsigned long)&kreq;
    rio.resp_data = (uint64_t)(unsigned long)&kresp;

    rc = ioctl(fd, SNP_GET_DERIVED_KEY, &rio);
    close(fd);
    if (rc < 0) {
        if (fw_error)
            *fw_error = rio.fw_error;
        return rio.fw_error ? TINYC_SEV_E_FW : TINYC_SEV_E_IO;
    }
    /* Response payload (firmware ABI, key response): a
     * status word at 0, 28 reserved bytes, and the 32-byte
     * derived key at offset 32 - which is why the response
     * buffer is 64 bytes. */
    {
        uint32_t status;
        memcpy(&status, kresp.data, 4);
        if (status != 0) {
            if (fw_error)
                *fw_error = status;
            return TINYC_SEV_E_FW;
        }
        memcpy(key_out, kresp.data + 32, 32);
    }
    return TINYC_SEV_OK;
}

int tinyc_sev_get_report(const uint8_t user_data[64], uint32_t vmpl,
                         uint8_t *report_out, uint32_t report_cap,
                         uint32_t *report_len, uint32_t *fw_error)
{
    struct snp_report_req rreq;
    struct snp_report_resp rresp;
    struct snp_guest_request_ioctl rio;
    int fd, rc;

    if (!user_data || !report_out || report_cap < 4000)
        return TINYC_SEV_E_INVAL;
    fd = sev_open();
    if (fd < 0)
        return errno == ENODEV || errno == ENOENT ? TINYC_SEV_E_NODEV
                                                  : TINYC_SEV_E_IO;
    memset(&rreq, 0, sizeof rreq);
    memcpy(rreq.user_data, user_data, 64);
    rreq.vmpl = vmpl;
    memset(&rresp, 0, sizeof rresp);
    memset(&rio, 0, sizeof rio);
    rio.msg_version = 1;
    rio.req_data = (uint64_t)(unsigned long)&rreq;
    rio.resp_data = (uint64_t)(unsigned long)&rresp;
    rc = ioctl(fd, SNP_GET_REPORT, &rio);
    close(fd);
    if (rc < 0) {
        if (fw_error)
            *fw_error = rio.fw_error;
        return rio.fw_error ? TINYC_SEV_E_FW : TINYC_SEV_E_IO;
    }
    memcpy(report_out, rresp.data, 4000);
    if (report_len)
        *report_len = 4000;
    return TINYC_SEV_OK;
}
