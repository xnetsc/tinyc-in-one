/* cove-relay.h - the relay between the service daemon (svcd)
 * and the CoVE image component (coved), both framework
 * programs of the service image.  The SEV relay's shape
 * (sev-relay.h), unchanged: svcd is the channel window's
 * only ring consumer, so the CoVE intents reach the
 * component through it - svcd forwards each CoVE intent over
 * a Unix socket as one fixed-size request and returns the
 * component's answer as the intent's completion.  Page
 * bytes never travel on the socket - the component writes
 * fetch batches into the shared window's data area, which
 * it maps from the same channel device, and the relay
 * carries only the descriptor fields, exactly as the rings
 * do.
 */
#ifndef COVE_RELAY_H
#define COVE_RELAY_H

#include <stdint.h>

#define COVE_RELAY_PATH "/tinyccove.sock"

struct cove_relay_req {
    uint32_t op;
    uint32_t reserved;
    uint64_t handle;
    uint64_t aux;
    char     path[80];
};

struct cove_relay_rsp {
    int64_t  status;    /* 0 or a negative errno */
    uint64_t handle;
    uint64_t length;
    uint64_t aux;
    uint32_t flags;
    uint32_t reserved;
};

#endif /* COVE_RELAY_H */
