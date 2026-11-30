/* sys/un.h — Unix-domain address layout for the wasm32
 * sysroot (see netinet/in.h for why this header exists). The
 * bundled libcurl build names this layout for its wakeup
 * socketpair; the transport shim's socketpair is an in-memory
 * pair and never interprets the path. */
#ifndef _TINYC_SYS_UN_H
#define _TINYC_SYS_UN_H

#include <sys/socket.h>

struct sockaddr_un {
	sa_family_t sun_family;
	char sun_path[108];
};

#endif /* _TINYC_SYS_UN_H */
