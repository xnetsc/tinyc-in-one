/* tdx-relay.h - the relay between the service daemon (svcd)
 * and the TDX image component (tdxcd), both framework
 * programs of the service image.
 *
 * svcd is the channel window's only ring consumer, so the
 * TDX intents reach the component through it: svcd forwards
 * each TDX intent over a Unix socket as one fixed-size
 * request and returns the component's answer as the intent's
 * completion.  Bulk bytes never travel on the socket - the
 * component writes the params page, fetch batches and quotes
 * into the shared window's data area, which it maps from the
 * same channel device, and reads TD reports from it; the
 * relay carries only the descriptor fields, exactly as the
 * rings do.
 */
#ifndef TDX_RELAY_H
#define TDX_RELAY_H

#include <stdint.h>

#define TDX_RELAY_PATH "/tinyctdx.sock"

struct tdx_relay_req {
    uint32_t op;
    uint32_t reserved;
    uint64_t handle;
    uint64_t aux;
    char     path[80];
};

struct tdx_relay_rsp {
    int64_t  status;    /* 0 or a negative errno */
    uint64_t handle;
    uint64_t length;
    uint64_t aux;
    uint32_t flags;
    uint32_t reserved;
};

#endif /* TDX_RELAY_H */
