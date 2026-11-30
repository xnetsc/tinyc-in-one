/* netinet/tcp.h — TCP socket option names for the wasm32
 * sysroot (see netinet/in.h for why this header exists). */
#ifndef _TINYC_NETINET_TCP_H
#define _TINYC_NETINET_TCP_H

#include <netinet/in.h>

#define TCP_NODELAY 1
#define TCP_KEEPIDLE 4
#define TCP_KEEPINTVL 5
#define TCP_KEEPCNT 6
#define TCP_FASTOPEN_CONNECT 30

#endif /* _TINYC_NETINET_TCP_H */
