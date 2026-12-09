/* ccflow-client-dev.c - the /dev/ccflow implementation of
 * the unified flow's measurement-context seam, shared by
 * the two technologies whose guest channel is the seam
 * device: CCA (the ccflow-rsi module serves the realm
 * initial measurement) and CoVE (the ccflow-cove module
 * serves the TVM's attestation evidence).  The device
 * contract is tinycplat-ccflow.h's: a read returns the
 * context bytes and nothing else.
 *
 * An absent device is a named refusal, never an empty
 * measurement: a deployment whose manifest does not list
 * the seam module has no context channel, and the agent
 * learns that as TINYC_CCFLOW_E_NODEV. */
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include "ccflow-client.h"

int tinyc_ccflow_measurement(uint8_t out[64], uint32_t *len)
{
    int fd;
    ssize_t n;

    if (!out || !len)
        return TINYC_CCFLOW_E_INVAL;
    fd = open("/dev/ccflow", O_RDONLY);
    if (fd < 0)
        return errno == ENODEV || errno == ENOENT
                   ? TINYC_CCFLOW_E_NODEV
                   : TINYC_CCFLOW_E_IO;
    n = read(fd, out, 64);
    close(fd);
    if (n <= 0)
        return TINYC_CCFLOW_E_IO;
    *len = (uint32_t)n;
    return TINYC_CCFLOW_OK;
}
